/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "Ai/Dungeon/DungeonClear/Util/DcStatueBreath.h"

#include "CreatureData.h"
#include "CreatureSpawnEntry.h"
#include "GameTime.h"
#include "Group.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Map.h"
#include "Player.h"
#include "Ai/Dungeon/DungeonClear/Util/NavmeshSnap.h"

#include <cmath>
#include <mutex>
#include <unordered_map>

#include "Timer.h"

namespace DcStatueBreath
{
    std::vector<Mouth> const& Mouths()
    {
        // Function-local static: built once, thread-safe, after the world has loaded
        // its spawns (the first caller is a bot already in the instance). The script
        // measures from the trap's HOME position, which is its spawn row.
        static std::vector<Mouth> const mouths = []
        {
            std::vector<Mouth> out;
            for (auto const& kv : sObjectMgr->GetAllCreatureData())
            {
                CreatureData const& data = kv.second;
                if (data.mapid == kMapRoad && DungeonClear::SpawnEntry(data) == kTrapEntry)
                    out.push_back({data.posX, data.posY, data.posZ, data.orientation});
            }
            LOG_INFO("playerbots.dungeonclear",
                     "[dungeon-clear] Road snake statues: {} Venom Trap mouths loaded", out.size());
            return out;
        }();
        return mouths;
    }

    std::vector<Rank> const& Ranks()
    {
        static std::vector<Rank> const ranks = []
        {
            std::vector<Mouth> const& m = Mouths();
            std::vector<Rank> out;
            for (std::size_t i = 0; i < m.size(); ++i)
                out.push_back(RankOf(m.data(), m.size(), i));
            return out;
        }();
        return ranks;
    }

    uint64_t GameMs() { return static_cast<uint64_t>(GameTime::GetGameTimeMS().count()); }

    bool AnyBurningOver(float x, float y, float z, uint32_t slackMs)
    {
        std::vector<Mouth> const& m = Mouths();
        std::vector<Rank> const& r = Ranks();
        uint64_t const now = GameMs();
        for (std::size_t i = 0; i < m.size(); ++i)
            if (InBreath(m[i].x, m[i].y, m[i].z, m[i].o, x, y, z, 0.5f) && BurningAt(r[i], now, slackMs))
                return true;
        return false;
    }

    bool HoldForBreath(Player* bot, std::vector<Band> const& bands, float fileLen, bool gathered, char const* who,
                       bool follower)
    {
        struct Gate
        {
            uint32 since = 0;          // getMSTime() the wait began, 0 = not waiting
            uint32 freeFrom = 0;       // no new wait before...
            uint32 freeForMs = 0;      // ...this long after freeFrom
            uint32 lastPoll = 0;       // getMSTime() of the last call
        };
        static std::mutex lock;
        static std::unordered_map<ObjectGuid, Gate> gates;
        uint32 const now = getMSTime();
        std::lock_guard<std::mutex> guard(lock);
        Gate& g = gates[bot->GetGUID()];
        if (g.since && g.lastPoll)
            g.since = WaitStartAfterGap(g.since, getMSTimeDiff(g.lastPoll, now));
        g.lastPoll = now;
        if (bands.empty())
        {
            g.since = 0;
            return false;
        }
        if (g.freeForMs && getMSTimeDiff(g.freeFrom, now) < g.freeForMs)
            return false;
        g.freeForMs = 0;

        float const speed = bot->GetSpeed(MOVE_RUN) * (follower ? kFollowerSpeedShare : 1.0f);
        uint32 const margin = follower ? kFollowerMarginMs : 500;
        std::vector<Rank> const& ranks = Ranks();
        uint64_t const gameNow = GameMs();
        std::vector<Band> const gate =
            GateBands(bands, Mouths().data(), ranks.data(), gameNow, fileLen, speed, margin);
        bool const clear = ClearToGo(gate, ranks.data(), gameNow, fileLen, speed, margin);
        uint32 const waited = g.since ? getMSTimeDiff(g.since, now) : 0;
        CrossGate const verdict = CrossingGate(clear, gathered, waited);
        if (verdict == CrossGate::Wait)
        {
            if (!g.since)
            {
                g.since = now ? now : 1;
                LOG_INFO("playerbots.dungeonclear",
                         "[DC:{}] {}: waiting for the snake statues' breath before crossing ({} box(es) "
                         "ahead, {:.0f}yd file, {}) t={}", bot->GetName(), who, gate.size(), fileLen,
                         !clear ? "a statue would breathe on the file" : "the party is not together yet",
                         WallMs());
            }
            return true;
        }
        float lastExit = 0.0f;
        for (Band const& b : gate)
            lastExit = std::max(lastExit, b.exit);
        if (g.since || verdict == CrossGate::GiveUp)
            LOG_INFO("playerbots.dungeonclear", "[DC:{}] {}: {} after {:.1f}s{} t={}", bot->GetName(), who,
                     verdict == CrossGate::Go ? "crossing the snake statues now" : "crossing the snake statues ANYWAY",
                     waited / 1000.0f,
                     verdict == CrossGate::Go ? "" : (clear ? " (party never gathered)" : " (no clear window)"),
                     WallMs());
        g.since = 0;
        // Set off: no new wait until the whole file is through the last band (2s
        // slack); after a give-up, not for 30s either.
        g.freeFrom = now;
        g.freeForMs = static_cast<uint32>((lastExit + fileLen) / std::max(speed, 1.0f) * 1000.0f) + 2000;
        if (verdict == CrossGate::GiveUp)
            g.freeForMs = std::max<uint32>(g.freeForMs, 30000);
        return false;
    }

    bool PartyInCombat(Player* bot)
    {
        if (bot->IsInCombat())
            return true;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* m = ref->GetSource())
                    if (m != bot && m->IsInMap(bot) && m->IsAlive() && m->IsInCombat())
                        return true;
        return false;
    }

    void FileBehind(Player* tank, float gatherYd, float& fileLen, bool& gathered)
    {
        fileLen = 0.0f;
        gathered = true;
        Group* group = tank->GetGroup();
        if (!group)
            return;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* m = ref->GetSource();
            if (!m || m == tank || !m->IsInMap(tank) || !m->IsAlive())
                continue;
            float const d = m->GetExactDist(tank);
            fileLen = std::max(fileLen, d);
            if (d > gatherYd || IsInBreath(m, 0.0f))
                gathered = false;
        }
    }

    namespace
    {
        // The walkable floor near (x, y) at about zHint, from the navmesh. A snap that
        // slid more than a yard sideways is another bit of floor: no floor here.
        bool NavFloor(Map const* map, float x, float y, float zHint, float& zOut)
        {
            NavmeshSnap::Result const r = NavmeshSnap::Snap(map, x, y, zHint, 1.5f);
            if (!r.ok || std::fabs(r.x - x) > 1.0f || std::fabs(r.y - y) > 1.0f)
                return false;
            zOut = r.z;
            return true;
        }
    }

    bool IsInBreath(Player* bot, float x, float y, float z, float margin)
    {
        if (!bot || bot->GetMapId() != kMapRoad)
            return false;
        std::vector<Mouth> const& m = Mouths();
        return InAnyBreath(m.data(), m.size(), x, y, z, margin);
    }

    bool IsInBreath(Player* bot, float margin)
    {
        return bot && IsInBreath(bot, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), margin);
    }

    namespace
    {
        // Short-lived caches. The statues never move and neither does the navmesh, so
        // an answer for a spot stays good; the TTL only bounds memory and covers an
        // instance reset. thread_local: each map updates on one thread, so no lock.
        constexpr uint32 kCacheTtlMs = 2000;
        constexpr std::size_t kCacheMax = 256;

        struct PointsEntry
        {
            uint32 at;
            std::vector<SafePoint> points;
        };

        uint64 SpotKey(uint32 instanceId, float x, float y, float z)
        {
            // Half-yard cells: a bot standing still, or creeping, reuses its answer.
            auto q = [](float v) { return static_cast<uint64>(static_cast<int64>(std::floor(v * 2.0f)) & 0xFFFF); };
            return (static_cast<uint64>(instanceId & 0xFFFF) << 48) | (q(x) << 32) | (q(y) << 16) | q(z);
        }

        struct CastEntry
        {
            uint32 at;
            bool found;
            SafePoint point;
        };
    }

    HoldPoint SafeHold(Player* bot, Position& p)
    {
        if (!IsInBreath(bot, p.GetPositionX(), p.GetPositionY(), p.GetPositionZ(), 0.0f))
            return HoldPoint::Keep;
        std::vector<SafePoint> const safe = SafePoints(bot, p.GetPositionX(), p.GetPositionY(), p.GetPositionZ());
        if (safe.empty())
            return HoldPoint::NoHold;
        p.Relocate(safe.front().x, safe.front().y, safe.front().z);
        return HoldPoint::Moved;
    }

    std::vector<SafePoint> SafePoints(Player* bot, float x, float y, float z)
    {
        if (!bot || bot->GetMapId() != kMapRoad)
            return {};
        thread_local std::unordered_map<uint64, PointsEntry> cache;
        uint32 const now = getMSTime();
        uint64 const key = SpotKey(bot->GetInstanceId(), x, y, z);
        if (auto it = cache.find(key); it != cache.end() && getMSTimeDiff(it->second.at, now) < kCacheTtlMs)
            return it->second.points;
        std::vector<Mouth> const& m = Mouths();
        Map const* map = bot->GetMap();
        std::vector<SafePoint> pts = SafePointsFrom(m.data(), m.size(), x, y, z,
                                                    [map](float px, float py, float zHint, float& zOut)
                                                    { return NavFloor(map, px, py, zHint, zOut); });
        if (cache.size() >= kCacheMax)
            cache.clear();
        cache[key] = {now, pts};
        return pts;
    }

    std::vector<SafePoint> SafePoints(Player* bot)
    {
        if (!bot)
            return {};
        return SafePoints(bot, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    }

    bool NearTheStatues(Player* bot, float cx, float cy, float cz, float range)
    {
        if (!bot || bot->GetMapId() != kMapRoad)
            return false;
        std::vector<Mouth> const& m = Mouths();
        // The body is in, or within `range` of, some statue's breath.
        return InAnyBreath(m.data(), m.size(), cx, cy, cz, kStopMargin + range);
    }

    bool SafeCastPoint(Player* bot, Unit* target, float range, SafePoint& out)
    {
        if (!bot || !target || bot->GetMapId() != kMapRoad)
            return false;
        // One search per rezzer and body every couple of seconds, found or not: the
        // search is up to ~600 candidates, each a navmesh query and a sight ray.
        thread_local std::unordered_map<uint64, CastEntry> cache;
        uint32 const now = getMSTime();
        uint64 const key = (static_cast<uint64>(bot->GetGUID().GetCounter()) << 32) ^ target->GetGUID().GetRawValue();
        if (auto it = cache.find(key); it != cache.end() && getMSTimeDiff(it->second.at, now) < kCacheTtlMs)
        {
            out = it->second.point;
            return it->second.found;
        }
        std::vector<Mouth> const& m = Mouths();
        Map const* map = bot->GetMap();
        float const cx = target->GetPositionX(), cy = target->GetPositionY(), cz = target->GetPositionZ();
        SafePoint found{};
        bool const ok = SafeCastPoint(
            m.data(), m.size(), bot->GetPositionX(), bot->GetPositionY(), cx, cy, cz, range,
            [map](float px, float py, float zHint, float& zOut) { return NavFloor(map, px, py, zHint, zOut); },
            [map, bot, cx, cy, cz](float px, float py, float pz)
            {
                return map->isInLineOfSight(px, py, pz + 2.0f, cx, cy, cz + 2.0f, bot->GetPhaseMask(),
                                            LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing);
            },
            found);
        if (cache.size() >= kCacheMax)
            cache.clear();
        cache[key] = {now, ok, found};
        out = found;
        return ok;
    }
}
