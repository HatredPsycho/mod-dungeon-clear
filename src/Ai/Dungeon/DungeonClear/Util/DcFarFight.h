/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _DC_FAR_FIGHT_H
#define _DC_FAR_FIGHT_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "G3D/Vector3.h"

#include "DungeonClearMath.h"

// The decisions behind "a bot is attacked far behind the tank": who may call it, and
// whether it can get there without waking anything. No game object in here, so the
// tests run the same code as the server. The callers are DcLeaderSignal::FarFightTarget
// and DcTargeting::FightWay.
namespace DcFarFight
{
    // The tank answers in a five-man dungeon only. In a raid a second tank may be
    // holding an enemy away on purpose, and the raid would follow the first one there.
    // It never leaves a fight of its own, and a fight near it is the ordinary assist's.
    inline bool TankMayAnswer(bool raid, bool tankHasFight, bool fightNearTank)
    {
        return !raid && !tankHasFight && !fightNearTank;
    }

    struct Member
    {
        bool bot = false;
        bool inCombat = false;
        float fromTank = 0.0f;
    };

    struct Foe
    {
        bool alive = false;
        bool creature = false;
        bool targetsMember = false;
        bool goingHome = false;
        bool attackable = false;
        float fromMember = 0.0f;
    };

    // An enemy really is on this member. A combat flag alone is often a leftover.
    inline bool IsOn(Member const& m, Foe const& f, float holderRadius)
    {
        return m.bot && m.inCombat && f.alive && f.creature && f.targetsMember && !f.goingHome &&
               f.attackable && f.fromMember <= holderRadius;
    }

    inline bool Calls(Member const& m, Foe const& f, float holderRadius, float spread, float farRange)
    {
        return IsOn(m, f, holderRadius) && m.fromTank > spread && m.fromTank <= farRange;
    }

    // A fight out of the ordinary range calls the tank once it has gone on for `callMs`.
    // Asked only while such a fight is on; a gap shorter than `forgetMs` does not start
    // the clock again.
    class LongCall
    {
    public:
        bool Due(std::uint32_t now, std::uint32_t callMs, std::uint32_t forgetMs)
        {
            if (!_active || now - _last >= forgetMs)
                _since = now;
            _active = true;
            _last = now;
            return now - _since >= callMs;
        }

    private:
        bool _active = false;
        std::uint32_t _since = 0;
        std::uint32_t _last = 0;
    };

    // The walk to a far fight, from one tick to the next. The order given to the mover
    // outlives the tick that gave it, so handing the tick back is not enough when the
    // way closes: the tank must be told to stop, once, and on that very tick.
    class Walk
    {
    public:
        void Going() { _going = true; }

        // Asked every tick, before any other move. True = stop the tank now.
        bool MustStop(bool wayFree)
        {
            bool const stop = _going && !wayFree;
            if (stop)
                _going = false;
            return stop;
        }

    private:
        bool _going = false;
    };

    // An idle hostile near the way, with the distance at which it is taken to notice
    // the tank. The caller chooses which ones count.
    struct Sleeper
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        float reach = 0.0f;
    };

    enum class Way
    {
        Clear,
        NoRoute,
        Partial,
        TooLong,
        Door,
        Wakes
    };

    // A fight near the tank but out of its sight: may the tank walk there? Near in a
    // straight line can be a wing of stairs away on foot, right past a sleeping boss.
    // Without a mesh the mover decides, as it always did. A route cut short is not
    // that: it is the longest way of all, and nobody knows where the rest goes.
    inline bool NearFightMayBeWalkedTo(Way way)
    {
        return way == Way::Clear || way == Way::NoRoute;
    }

    // The box around a door's model, in the door's own axes, and where the door stands.
    struct DoorBox
    {
        G3D::Vector3 at;
        G3D::Vector3 axis;      // x, y, z of the rotation quaternion
        float w = 1.0f;         // and its w
        G3D::Vector3 low, high;

        bool Known() const { return low.x < high.x && low.y < high.y && low.z < high.z; }
    };

    // Does the leg a->b go through the door? `slack` widens the box up and down only: a
    // route runs along the floor, a little over or under the threshold. Not sideways: a
    // shut door fills its doorway, and one beside the way must not count.
    inline bool GoesThrough(DoorBox const& door, G3D::Vector3 const& a, G3D::Vector3 const& b, float slack)
    {
        // Into the door's axes: the inverse rotation, v + 2q x (q x v + wv).
        auto const local = [&door](G3D::Vector3 const& p)
        {
            G3D::Vector3 const v = p - door.at;
            G3D::Vector3 const q = -door.axis;
            return v + q.cross(q.cross(v) + v * door.w) * 2.0f;
        };
        G3D::Vector3 const from = local(a);
        G3D::Vector3 const step = local(b) - from;
        float enter = 0.0f, leave = 1.0f;
        for (int i = 0; i < 3; ++i)
        {
            float const pad = i == 2 ? slack : 0.0f;
            float const low = door.low[i] - pad, high = door.high[i] + pad;
            if (std::fabs(step[i]) < 1e-6f)
            {
                if (from[i] < low || from[i] > high)
                    return false;
                continue;
            }
            float const t1 = (low - from[i]) / step[i], t2 = (high - from[i]) / step[i];
            enter = std::max(enter, std::min(t1, t2));
            leave = std::min(leave, std::max(t1, t2));
        }
        return enter <= leave;
    }

    // What the path engine made of the way to a near fight.
    struct Found
    {
        bool whole = false;     // reaches the enemy
        bool cut = false;       // stops at the engine's length limit: no route to look at
        bool stopsShort = false;  // follows the mesh, but only part of the way
        float gap = 0.0f;       // from its last point to the enemy
    };

    // Clear = there is a route to check. An enemy standing a little off the mesh
    // leaves the route short of it, and that route is as good as whole.
    inline Way RouteToCheck(Found const& f, float gapAllowed)
    {
        if (f.whole)
            return Way::Clear;
        if (f.cut)
            return Way::Partial;
        if (f.stopsShort)
            return f.gap <= gapAllowed ? Way::Clear : Way::Partial;
        return Way::NoRoute;
    }

    inline float RouteLength(std::vector<G3D::Vector3> const& route)
    {
        float walk = 0.0f;
        for (std::size_t i = 0; i + 1 < route.size(); ++i)
            walk += (route[i + 1] - route[i]).length();
        return walk;
    }

    // Round the corner a pack asleep does not hold the tank back: walking past it to
    // help is the everyday case. Over a longer walk any sleeper does, as for a far fight.
    inline bool OnlyBossesCount(bool nearFight, float walk, float shortWalk)
    {
        return nearFight && walk < shortWalk;
    }

    enum class NearStep
    {
        Walk,
        Stand,
        Yield
    };

    // The tank may not go to a near fight. Handing the tick back would let the clear
    // walk on to the next pack and leave the bot to its fight, so the tank stands while
    // an enemy really is on it, but not for ever: the enemy may never come.
    class Refusal
    {
    public:
        // Asked again within `forgetMs`, the clock of the same refusal runs on.
        NearStep Next(bool wayOpen, bool enemyOnBot, std::uint32_t now, std::uint32_t maxMs,
                      std::uint32_t forgetMs)
        {
            if (wayOpen)
            {
                _active = false;
                return NearStep::Walk;
            }
            if (!_active || now - _last >= forgetMs)
                _since = now;
            _active = true;
            _last = now;
            return enemyOnBot && now - _since < maxMs ? NearStep::Stand : NearStep::Yield;
        }

    private:
        bool _active = false;
        std::uint32_t _since = 0;
        std::uint32_t _last = 0;
    };

    // The next pull waits while an enemy is on a bot and the tank has none of its own.
    // Bounded: an enemy nobody can reach must not hold the clear for ever. A gap in the
    // fight shorter than `forgetMs` does not start the clock again.
    class PullWait
    {
    public:
        bool Holds(bool enemyOnBot, std::uint32_t now, std::uint32_t maxMs, std::uint32_t forgetMs)
        {
            bool const holds = enemyOnBot && _wait.Next(/*wayOpen*/ false, true, now, maxMs, forgetMs) == NearStep::Stand;
            _gaveUp = _held && enemyOnBot && !holds;
            _held = holds;
            return holds;
        }

        // The last call ran out of patience with the enemy still on the bot: once per wait.
        bool GaveUp() const { return _gaveUp; }

    private:
        Refusal _wait;
        bool _held = false;
        bool _gaveUp = false;
    };

    // Walks `route` leg by leg. `doorOnLeg(a, b)` says whether a closed door stands on
    // a leg, `sees(i, point)` whether sleeper i has a line of sight to a point; it is
    // asked last, as it costs a ray. Each leg is measured on its own floor.
    template <typename DoorFn, typename SeesFn>
    Way Check(std::vector<G3D::Vector3> const& route, std::vector<Sleeper> const& sleepers,
              float maxWalk, float floorBand, DoorFn&& doorOnLeg, SeesFn&& sees,
              std::size_t* who = nullptr)
    {
        if (route.size() < 2)
            return Way::NoRoute;

        float walk = 0.0f;
        for (std::size_t i = 0; i + 1 < route.size(); ++i)
        {
            walk += (route[i + 1] - route[i]).length();
            if (walk > maxWalk)
                return Way::TooLong;
            if (doorOnLeg(route[i], route[i + 1]))
                return Way::Door;
        }

        for (std::size_t s = 0; s < sleepers.size(); ++s)
        {
            Sleeper const& mob = sleepers[s];
            float const start = std::hypot(route.front().x - mob.x, route.front().y - mob.y);
            for (std::size_t i = 0; i + 1 < route.size(); ++i)
            {
                std::vector<G3D::Vector3> const leg{route[i], route[i + 1]};
                G3D::Vector3 nearest;
                if (!DungeonClearMath::NearestPointOnPolyline2D(leg, mob.x, mob.y, nearest) ||
                    std::fabs(nearest.z - mob.z) > floorBand)
                    continue;
                float const closest = std::hypot(nearest.x - mob.x, nearest.y - mob.y);
                if (!DungeonClearMath::WalkWakesMob(closest, start, mob.reach) || !sees(s, nearest))
                    continue;
                if (who)
                    *who = s;
                return Way::Wakes;
            }
        }
        return Way::Clear;
    }
}

#endif  // _DC_FAR_FIGHT_H
