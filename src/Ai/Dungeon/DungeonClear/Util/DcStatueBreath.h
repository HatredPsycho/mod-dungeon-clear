/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_DCSTATUEBREATH_H
#define _PLAYERBOT_DCSTATUEBREATH_H

#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

class Player;
class Position;
class Unit;

// Road to De Other Side (map 937): the snake head statues on the three flights of
// stairs up to the Chimeric Embryo breathe Venom Trap (256923) — 15% of max health
// every half second to every player in front of a statue's mouth. A flight fires
// every few seconds, so walking up the stairs costs a hit or two; STOPPING on them
// is what kills. Live: a party that waited for a straggler and then rested for its
// health on the second flight took 95 hits and wiped, with its healer alive on 80%
// mana, while three parties that walked straight up took 12, 20 and 1.
//
// The breath is not a cone. The core script (CoAOtherSideTrash.cpp, CheckTrapBreath)
// tests a box in front of the trap's home position, along its orientation: from the
// mouth out to TrapReach, TrapHalfWidth either side, and between TrapMaxRise above
// and TrapMaxDrop below the mouth, with line of sight to the mouth. The trap is
// creature 162975, one per statue, spawned at the mouth facing across the stairs.
// The numbers below mirror that script; line of sight is left out, which only
// makes the box a little larger than the real one on the far side of a wall.
namespace DcStatueBreath
{
    inline constexpr uint32_t kMapRoad = 937;
    inline constexpr uint32_t kTrapEntry = 162975;

    // Wall-clock ms since the epoch, the clock of the combat logs' "t": Road's log
    // lines carry it so a volley can be matched to them.
    inline long long WallMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::system_clock::now().time_since_epoch())
            .count();
    }
    inline constexpr float kReach = 11.0f;     // TrapReach
    inline constexpr float kHalfWidth = 3.0f;  // TrapHalfWidth
    inline constexpr float kMaxDrop = 8.0f;    // TrapMaxDrop: player up to 8yd below the mouth
    inline constexpr float kMaxRise = 3.0f;    // TrapMaxRise: player up to 3yd above it
    // Margin added to the box when deciding where to STOP, so a bot does not settle
    // on the rim and drift back in. Crossing is judged on the bare box.
    inline constexpr float kStopMargin = 1.5f;

    // Pure geometry, the core's CheckTrapBreath without the sight test: is (px,py,pz)
    // in the breath of a trap at (mx,my,mz) facing `o`? `margin` widens the box on
    // every side (0 = the box the script tests).
    inline bool InBreath(float mx, float my, float mz, float o,
                         float px, float py, float pz, float margin = 0.0f)
    {
        float const dirX = std::cos(o);
        float const dirY = std::sin(o);
        float const dx = px - mx;
        float const dy = py - my;
        float const ahead = dx * dirX + dy * dirY;
        float const side = std::fabs(dy * dirX - dx * dirY);
        float const drop = mz - pz;
        return ahead >= -margin && ahead <= kReach + margin && side <= kHalfWidth + margin &&
               drop <= kMaxDrop + margin && drop >= -(kMaxRise + margin);
    }

    // A statue's mouth: its trap's home position and facing.
    struct Mouth
    {
        float x, y, z, o;
    };

    inline bool InAnyBreath(Mouth const* mouths, std::size_t n, float px, float py, float pz,
                            float margin)
    {
        for (std::size_t i = 0; i < n; ++i)
            if (InBreath(mouths[i].x, mouths[i].y, mouths[i].z, mouths[i].o, px, py, pz, margin))
                return true;
        return false;
    }

    // Is a floor at height z, `dist` yards (2D) from a point at height z0, the same
    // walkable floor as that point's — the same flight of stairs — rather than the
    // flight above or below? The stairs climb ~0.56yd per yard (5.4yd over the 9.7yd
    // between two pairs of statues on the first flight); anything steeper than 0.75,
    // with a yard of slack, is another floor, which only a long detour reaches.
    inline constexpr float kMaxFloorSlope = 0.75f;
    inline bool SameFloor(float z0, float z, float dist)
    {
        return std::fabs(z - z0) <= 1.0f + kMaxFloorSlope * dist;
    }

    // A point a bot may stop on: clear of every breath (with the stop margin) at the
    // height of the ground there.
    struct SafePoint
    {
        float x, y, z, d;  // d: how far it is from where the search started
    };

    // Statues whose breath (with `margin`) contains the point: the only ones whose
    // axes the short way out runs along.
    inline std::vector<std::size_t> MouthsOver(Mouth const* mouths, std::size_t n, float px, float py,
                                               float pz, float margin)
    {
        std::vector<std::size_t> out;
        for (std::size_t i = 0; i < n; ++i)
            if (InBreath(mouths[i].x, mouths[i].y, mouths[i].z, mouths[i].o, px, py, pz, margin))
                out.push_back(i);
        return out;
    }

    // Safe points from (px,py,pz), nearest first, at most one per direction tried.
    // For each statue whose breath holds the bot it walks three ways out of the box:
    // either way along its sideways axis (up or down the flight, the short way: the
    // box is 6yd wide) and forward along its facing, out of the far end. Never
    // backwards: behind the mouth is the statue itself, the wall or the drop.
    //
    // `ground(x, y, zHint, zOut)` gives the floor's height near zHint (false: no floor
    // there). Each step is judged and returned at THAT height, not the bot's: on the
    // stairs the floor a few yards on is yards higher or lower, and a point judged at
    // the wrong height is either in another statue's breath or off the walkable floor.
    // A floor steeper off the bot's height than the stairs climb is another flight
    // and is skipped (SameFloor).
    template <typename Ground>
    std::vector<SafePoint> SafePointsFrom(Mouth const* mouths, std::size_t n, float px, float py, float pz,
                                          Ground&& ground)
    {
        std::vector<SafePoint> out;
        std::vector<std::size_t> const over = MouthsOver(mouths, n, px, py, pz, kStopMargin);
        // Never behind a statue that breathes on the bot: the forward ray of one
        // statue runs into the one facing it across the stairs, and past it.
        auto const behindAStatue = [&](float x, float y)
        {
            for (std::size_t const j : over)
                if ((x - mouths[j].x) * std::cos(mouths[j].o) + (y - mouths[j].y) * std::sin(mouths[j].o) < 0.0f)
                    return true;
            return false;
        };
        for (std::size_t const i : over)
        {
            float const c = std::cos(mouths[i].o), s = std::sin(mouths[i].o);
            float const rays[3][2] = {{-s, c}, {s, -c}, {c, s}};
            for (auto const& ray : rays)
                for (float d = 0.5f; d <= kReach + 2.0f * kStopMargin; d += 0.5f)
                {
                    float const x = px + d * ray[0], y = py + d * ray[1];
                    if (behindAStatue(x, y))
                        break;
                    float z = pz;
                    if (!ground(x, y, pz, z))
                        continue;
                    if (!SameFloor(pz, z, d))
                        continue;
                    if (!InAnyBreath(mouths, n, x, y, z, kStopMargin))
                    {
                        out.push_back({x, y, z, d});
                        break;
                    }
                }
        }
        std::sort(out.begin(), out.end(), [](SafePoint const& a, SafePoint const& b) { return a.d < b.d; });
        return out;
    }

    // Where a rezzer casts from when the body lies near the statues: a point clear of
    // every breath, within `range` of the body in 3D at the ground's height there,
    // on the body's own flight (SameFloor), and (live) in sight of it. Candidates are rings round
    // the body from the edge of the range inwards; the one nearest the rezzer wins.
    // False when none qualifies: the rezzer then waits on safe ground rather than
    // casting in a breath or shuttling in and out of one.
    template <typename Ground, typename Sight>
    bool SafeCastPoint(Mouth const* mouths, std::size_t n, float bx, float by, float cx, float cy, float cz,
                       float range, Ground&& ground, Sight&& sight, SafePoint& out)
    {
        // Cheap pass first: clear at the body's height, nearest the rezzer first.
        std::vector<SafePoint> cands;
        for (float r = range - 0.5f; r >= 1.0f; r -= 1.0f)
            for (int k = 0; k < 32; ++k)
            {
                float const a = float(k) * 6.2831853f / 32.0f;
                float const x = cx + r * std::cos(a), y = cy + r * std::sin(a);
                if (!InAnyBreath(mouths, n, x, y, cz, kStopMargin))
                    cands.push_back({x, y, cz, std::hypot(x - bx, y - by)});
            }
        std::sort(cands.begin(), cands.end(), [](SafePoint const& a, SafePoint const& b) { return a.d < b.d; });
        // Then the real tests, in that order, stopping at the first that passes.
        for (SafePoint c : cands)
        {
            if (!ground(c.x, c.y, cz, c.z))
                continue;
            if (!SameFloor(cz, c.z, std::hypot(c.x - cx, c.y - cy)))
                continue;
            float const dx = c.x - cx, dy = c.y - cy, dz = c.z - cz;
            if (dx * dx + dy * dy + dz * dz > range * range)
                continue;
            if (InAnyBreath(mouths, n, c.x, c.y, c.z, kStopMargin))
                continue;
            if (!sight(c.x, c.y, c.z))
                continue;
            out = c;
            return true;
        }
        return false;
    }

    // May a bot sit down to eat or drink, or stand and cast a top-off, here? Not
    // under water (how a party drowned) and not in a statue's breath (how one wiped:
    // a rest taken in Venom Trap never ends).
    inline bool MayRestHere(bool underWater, bool inBreath) { return !underWater && !inBreath; }

    // Loot by the statues. Looting is a stop, and a pack killed on the stairs drops
    // its corpses in the breath: walking onto one and opening it is the rest the
    // party wiped to, by another name.
    enum class LootVerdict
    {
        Take,       // neither the bot nor the corpse is in a breath: loot as usual
        SkipForNow, // the bot stands in a breath, the corpse does not: not from here,
                    // the corpse is left for when the bot is clear (timed skip)
        Abandon     // the corpse lies in a breath: its loot is given up for the run
    };

    inline LootVerdict LootHere(bool botInBreath, bool corpseInBreath)
    {
        if (corpseInBreath)
            return LootVerdict::Abandon;
        return botInBreath ? LootVerdict::SkipForNow : LootVerdict::Take;
    }

    // What an out-of-combat follower standing in a breath does.
    enum class FollowerMove
    {
        None,         // not in a breath, or fighting: nothing to do here
        CloseOnTank,  // the tank is alive and on safe ground: join it
        StepOut       // the tank is dead, or stopped in a breath itself: leave by the short way
    };

    // A live tank walking through a breath is the party crossing the stairs, which is
    // allowed: the follower keeps following (None) rather than stepping off the flight.
    inline FollowerMove FollowerInBreath(bool inCombat, bool inBreath, bool tankAlive, bool tankInBreath,
                                         bool tankMoving = false)
    {
        if (inCombat || !inBreath)
            return FollowerMove::None;
        if (tankAlive && !tankInBreath)
            return FollowerMove::CloseOnTank;
        if (tankAlive && tankMoving)
            return FollowerMove::None;
        return FollowerMove::StepOut;
    }

    // The tank, party not ready, standing in a breath (TryBetweenPullsRest, and
    // TryLootYield when someone is looting): it never waits there.
    // In a fight the follow/advance guards are off (they wait for combat to drop),
    // and a healer standing still to cast in a breath took three hits in a second
    // and died. Every bot in a fight, tank included, steps out: the box is a few
    // yards wide, so the mobs follow and the fight goes on clear of it.
    inline bool VacateInFight(bool onRoad, bool inCombat, bool inBreath, bool canMove)
    {
        return onRoad && inCombat && inBreath && canMove;
    }

    // Out of a fight as well, for a bot that is NOT moving: a healer topping a
    // member off, standing still between two statues, died that way on the bench
    // with no guard (the follow guard runs only in the follow action, and the
    // heal outranks it). A bot on the move is crossing with the party and is left
    // to the follow guard, so a crossing is never turned into a sidestep.
    inline bool VacateBreath(bool onRoad, bool inCombat, bool isMoving, bool inBreath, bool canMove)
    {
        return onRoad && inBreath && canMove && (inCombat || !isMoving);
    }

    enum class TankInBreath
    {
        KeepGoing,  // already moving (to its safe point, or an escort leg in flight):
                    // let the move run, do not re-aim it or launch another
        WaitThere,  // a step to safe floor was accepted: wait on arrival
        WalkOn      // no way out found or every one refused: carry on along the route
    };

    inline TankInBreath TankStep(bool isMoving, bool stepAccepted)
    {
        if (isMoving)
            return TankInBreath::KeepGoing;
        return stepAccepted ? TankInBreath::WaitThere : TankInBreath::WalkOn;
    }

    // The rezzer, the body near the statues.
    enum class RezByStatues
    {
        WalkToPoint,  // a clear cast point exists and the rezzer is not on it yet
        Cast,         // on the point: cast from there, the walk-in is skipped
        WaitSafe      // no clear cast point: wait clear of the breath, never walk in
    };

    inline RezByStatues RezStep(bool havePoint, float distToPoint)
    {
        if (!havePoint)
            return RezByStatues::WaitSafe;
        return distToPoint > 1.5f ? RezByStatues::WalkToPoint : RezByStatues::Cast;
    }

    // A follower's camp slot during a pull.
    // A point a follower is told to hold on (the scout-lag crumb behind a stopped
    // tank, the same for every follower): kept when clear of every breath, else
    // moved to the nearest safe floor from it, else not held at all. The bench's
    // volleys hit the four followers standing on ONE point of the stairs.
    enum class HoldPoint
    {
        Keep,
        Moved,
        NoHold,
    };
    template <typename Ground>
    HoldPoint SafeHoldFrom(Mouth const* mouths, std::size_t n, float& x, float& y, float& z, Ground&& ground)
    {
        if (!InAnyBreath(mouths, n, x, y, z, 0.0f))
            return HoldPoint::Keep;
        std::vector<SafePoint> const safe = SafePointsFrom(mouths, n, x, y, z, ground);
        if (safe.empty())
            return HoldPoint::NoHold;
        x = safe.front().x;
        y = safe.front().y;
        z = safe.front().z;
        return HoldPoint::Moved;
    }

    // ---- The trap's cycle (CoAOtherSideTrash.cpp, npc_coa_other_side_venom_trap) ----
    // The statues of a flight breathe in turn, one height level after the other from
    // the bottom up: 1.5s of visible breath, then 3s of fade that still hurts (a hit
    // every 0.5s), then a 1s gap; after the top level, a 6s pause. The phase is the
    // server's game time modulo the cycle, so a bot can read the wave ahead of it.
    // The durations are the core's defaults (a GM command can change them until the
    // next restart; the Road diagnostic line flags a hit outside the computed burn).
    inline constexpr uint32_t kTrapActiveMs = 1500;  // TrapActiveMs
    inline constexpr uint32_t kTrapFadeMs = 3000;    // TrapFadeMs
    inline constexpr uint32_t kTrapGapMs = 1000;     // TrapGapMs
    inline constexpr uint32_t kTrapPauseMs = 6000;   // TrapPauseMs
    inline constexpr uint32_t kTrapBurnMs = kTrapActiveMs + kTrapFadeMs;
    inline constexpr uint32_t kTrapSlotMs = kTrapBurnMs + kTrapGapMs;
    inline constexpr float kTrapFlightReach = 30.0f;  // TrapFlightReach
    inline constexpr float kTrapLevelGap = 2.0f;      // TrapLevelGap
    // Never wait longer than a cycle and a margin before a band: then cross anyway.
    inline constexpr uint32_t kMaxCrossWaitMs = 25000;

    // A statue's place in its flight's wave: how many height levels the flight has,
    // and how many lie below this statue (the core's Rank()).
    struct Rank
    {
        uint32_t levels = 1;
        uint32_t level = 0;
    };

    inline Rank RankOf(Mouth const* mouths, std::size_t n, std::size_t i)
    {
        Mouth const& me = mouths[i];
        std::vector<float> heights;
        auto const known = [&heights](float z)
        {
            for (float const h : heights)
                if (std::fabs(h - z) < kTrapLevelGap)
                    return true;
            return false;
        };
        for (std::size_t j = 0; j < n; ++j)
        {
            float const dx = mouths[j].x - me.x, dy = mouths[j].y - me.y, dz = mouths[j].z - me.z;
            if (dx * dx + dy * dy + dz * dz <= kTrapFlightReach * kTrapFlightReach && !known(mouths[j].z))
                heights.push_back(mouths[j].z);
        }
        if (!known(me.z))
            heights.push_back(me.z);
        Rank r;
        r.levels = static_cast<uint32_t>(heights.size());
        for (float const h : heights)
            if (h < me.z - kTrapLevelGap)
                ++r.level;
        return r;
    }

    inline uint32_t CycleMs(Rank r) { return r.levels * kTrapSlotMs + kTrapPauseMs; }

    // Is the statue burning at game time `gameMs` (slack widens the burn both ways)?
    inline bool BurningAt(Rank r, uint64_t gameMs, uint32_t slackMs = 0)
    {
        int64_t const cycle = CycleMs(r);
        int64_t const phase = static_cast<int64_t>(gameMs % static_cast<uint64_t>(cycle));
        int64_t const start = static_cast<int64_t>(r.level) * kTrapSlotMs;
        for (int64_t k = -1; k <= 1; ++k)
            if (phase >= start + k * cycle - slackMs && phase < start + kTrapBurnMs + k * cycle + slackMs)
                return true;
        return false;
    }

    // Is the statue quiet over the whole of [gameMs + fromMs, gameMs + toMs]?
    inline bool ClearOver(Rank r, uint64_t gameMs, int64_t fromMs, int64_t toMs)
    {
        if (fromMs < 0)
            fromMs = 0;
        if (toMs < fromMs)
            return true;
        int64_t const cycle = CycleMs(r);
        if (toMs - fromMs >= cycle)
            return false;
        int64_t const a = static_cast<int64_t>((gameMs + static_cast<uint64_t>(fromMs)) % static_cast<uint64_t>(cycle));
        int64_t const b = a + (toMs - fromMs);
        int64_t const start = static_cast<int64_t>(r.level) * kTrapSlotMs;
        for (int64_t k = -1; k <= 2; ++k)
        {
            int64_t const s = start + k * cycle, e = s + kTrapBurnMs;
            if (s <= b && e > a)
                return false;
        }
        return true;
    }

    // A statue's box crossed by a route: from `enter` to `exit` yards along it.
    struct Band
    {
        std::size_t mouth;
        float enter, exit;
    };

    // The boxes a route (points with .x .y .z, the first the walker's own place)
    // crosses, sampled every `step` yards; the first span of each box only.
    template <typename P>
    std::vector<Band> BandsAlong(Mouth const* mouths, std::size_t n, P const* pts, std::size_t np,
                                 float step = 0.5f)
    {
        std::vector<Band> out;
        std::vector<int> open(n, -1);  // index in out of a box's span still open
        std::vector<bool> done(n, false);
        float s = 0.0f;
        auto const sample = [&](float x, float y, float z, float at)
        {
            for (std::size_t i = 0; i < n; ++i)
            {
                if (done[i])
                    continue;
                bool const in = InBreath(mouths[i].x, mouths[i].y, mouths[i].z, mouths[i].o, x, y, z, 0.0f);
                if (in && open[i] < 0)
                {
                    open[i] = static_cast<int>(out.size());
                    out.push_back({i, at, at});
                }
                else if (in)
                    out[static_cast<std::size_t>(open[i])].exit = at;
                else if (open[i] >= 0)
                {
                    done[i] = true;
                    open[i] = -1;
                }
            }
        };
        if (np == 0)
            return out;
        sample(pts[0].x, pts[0].y, pts[0].z, 0.0f);
        for (std::size_t k = 1; k < np; ++k)
        {
            float const dx = pts[k].x - pts[k - 1].x, dy = pts[k].y - pts[k - 1].y, dz = pts[k].z - pts[k - 1].z;
            float const len = std::sqrt(dx * dx + dy * dy + dz * dz);
            int const steps = std::max(1, static_cast<int>(std::ceil(len / step)));
            for (int j = 1; j <= steps; ++j)
            {
                float const f = static_cast<float>(j) / static_cast<float>(steps);
                sample(pts[k - 1].x + dx * f, pts[k - 1].y + dy * f, pts[k - 1].z + dz * f, s + len * f);
            }
            s += len;
        }
        return out;
    }

    // May a file `fileLen` yards long, walking at `speed` yd/s, set off now and have
    // its LAST member clear of every band before that band's statue breathes?
    inline bool ClearToGo(std::vector<Band> const& bands, Rank const* ranks, uint64_t gameMs, float fileLen,
                          float speed, uint32_t marginMs = 500)
    {
        if (speed < 1.0f)
            speed = 7.0f;
        for (Band const& b : bands)
        {
            int64_t const from = static_cast<int64_t>(b.enter / speed * 1000.0f) - marginMs;
            int64_t const to = static_cast<int64_t>((b.exit + fileLen) / speed * 1000.0f) + marginMs;
            if (!ClearOver(ranks[b.mouth], gameMs, from, to))
                return false;
        }
        return true;
    }

    // Is there a moment within one cycle from `gameMs` (250ms steps) when the
    // file could set off and clear `bands`?
    inline bool ClearSometime(std::vector<Band> const& bands, Rank const* ranks, uint64_t gameMs, float fileLen,
                              float speed, uint32_t marginMs = 500)
    {
        for (uint32_t d = 0; d < 22500 + 2 * kTrapSlotMs; d += 250)
            if (ClearToGo(bands, ranks, gameMs + d, fileLen, speed, marginMs))
                return true;
        return false;
    }

    // The bands a crossing waits for: a long spline window can run over two or
    // three flights, ~100yd apart on the same clock, and no single moment clears
    // them all (the bench's "ANYWAY, no clear window"). Keep the first flight (the
    // statues within the trap's flight reach of the first box's); when even that
    // never clears for this file, only the first pair (the boxes at its level),
    // crossing the flight in two goes.
    inline std::vector<Band> GateBands(std::vector<Band> const& bands, Mouth const* mouths, Rank const* ranks,
                                       uint64_t gameMs, float fileLen, float speed, uint32_t marginMs = 500)
    {
        if (bands.empty())
            return bands;
        Mouth const& head = mouths[bands.front().mouth];
        std::vector<Band> flight, pair;
        for (Band const& b : bands)
        {
            Mouth const& m = mouths[b.mouth];
            float const dx = m.x - head.x, dy = m.y - head.y, dz = m.z - head.z;
            if (dx * dx + dy * dy + dz * dz > kTrapFlightReach * kTrapFlightReach)
                continue;
            flight.push_back(b);
            if (ranks[b.mouth].level == ranks[bands.front().mouth].level)
                pair.push_back(b);
        }
        if (ClearSometime(flight, ranks, gameMs, fileLen, speed, marginMs))
            return flight;
        return pair;
    }

    // In how many ms (250ms steps, up to horizonMs) the file may set off and clear
    // `bands`: 0 if now, UINT32_MAX if not within the horizon.
    inline uint32_t OpensInMs(std::vector<Band> const& bands, Rank const* ranks, uint64_t gameMs, float fileLen,
                              float speed, uint32_t horizonMs)
    {
        for (uint32_t d = 0; d <= horizonMs; d += 250)
            if (ClearToGo(bands, ranks, gameMs + d, fileLen, speed))
                return d;
        return UINT32_MAX;
    }

    // In a fight, may a bot about to step into a box hold at its edge? Only when
    // the box opens within 5s (the breath lasts 4.5s), the tank is not in danger
    // (over 40%), nothing is hitting this bot, and it has not held 6s already.
    // Otherwise it goes: helping the fight wins. The bench's 19-hit volley was
    // four followers let through a breathing pair the moment the tank engaged.
    inline constexpr uint32_t kFightHoldOpensMs = 5000;
    inline constexpr uint32_t kFightHoldMaxMs = 6000;
    inline bool HoldInFight(bool partyFighting, bool attacked, float tankPct, uint32_t opensInMs, uint32_t heldMs)
    {
        return partyFighting && !attacked && tankPct > 40.0f && opensInMs > 0 && opensInMs <= kFightHoldOpensMs &&
               heldMs < kFightHoldMaxMs;
    }

    // A follower let through does not walk off at once at full run speed: it
    // reacts on its next think, then rides the follow's formation and the stairs.
    // On the bench, three followers set off on "crossing now" were caught 3.7 to
    // 4.7s later in a box the full-speed reckoning had them out of. Reckon them at
    // 70% of the run speed with a 1s margin each side.
    inline constexpr float kFollowerSpeedShare = 0.7f;
    inline constexpr uint32_t kFollowerMarginMs = 1000;

    // A wait the caller did not poll for a while (the party looted, another action
    // held the bot) is not waiting time: shift its start by the unpolled gap beyond
    // 3s, so the 25s give-up counts only time spent at the box's edge.
    inline uint32_t WaitStartAfterGap(uint32_t since, uint32_t lastPollGapMs)
    {
        return lastPollGapMs > 3000 ? since + (lastPollGapMs - 1000) : since;
    }

    // A bot's AI does not think while it casts: a cast begun or carried on in a
    // breath keeps the caster in it. Break it off, unless an ally is about to die
    // (under 20%) and the caster can take a few ticks (over 50%).
    inline bool BreakCastInBreath(bool casting, bool boxed, bool allyDying, float selfPct)
    {
        return casting && boxed && !(allyDying && selfPct > 50.0f);
    }

    enum class CrossGate
    {
        Go,      // clear, and the party is together on safe ground
        Wait,    // hold outside the band
        GiveUp,  // waited a cycle and a margin: cross anyway
    };
    inline CrossGate CrossingGate(bool clear, bool gathered, uint32_t waitedMs)
    {
        if (clear && gathered)
            return CrossGate::Go;
        return waitedMs >= kMaxCrossWaitMs ? CrossGate::GiveUp : CrossGate::Wait;
    }

    enum class CampSlot
    {
        Slot,       // clear: hold on it as usual
        SafePoint,  // in a breath: hold on the nearest safe floor from it instead
        NoHold      // in a breath with no safe floor near: do not hold at all
    };

    inline CampSlot CampSlotChoice(bool slotInBreath, bool haveSafePoint)
    {
        if (!slotInBreath)
            return CampSlot::Slot;
        return haveSafePoint ? CampSlot::SafePoint : CampSlot::NoHold;
    }

    // What a resting or waiting bot should do where it stands.
    enum class StopVerdict
    {
        Stop,      // safe ground: stopping here is fine
        KeepGoing  // in a statue's breath: do not stop here, carry on to safe ground
    };

    inline StopVerdict StopHere(bool inBreath) { return inBreath ? StopVerdict::KeepGoing : StopVerdict::Stop; }

    // Every statue trap spawned on map 937, from the creature spawn table, read once.
    // The statues never move, so this is all the live state the checks need: no grid
    // search, eighteen box tests per call.
    std::vector<Mouth> const& Mouths();

    // Live: is `bot` (or the point x,y,z on its map) in a statue's breath? With the
    // stop margin by default (where to stop); margin 0 is the box the script hits.
    // False off map 937 at the cost of one compare.
    bool IsInBreath(Player* bot, float margin = kStopMargin);
    bool IsInBreath(Player* bot, float x, float y, float z, float margin = kStopMargin);

    // Live: safe points from the bot (or from x,y,z on its map), nearest first, at
    // the navmesh floor's height (see SafePointsFrom).
    std::vector<SafePoint> SafePoints(Player* bot);
    std::vector<SafePoint> SafePoints(Player* bot, float x, float y, float z);

    // Live SafeHoldFrom on the bot's map: `p` is kept, moved, or not to be held.
    HoldPoint SafeHold(Player* bot, Position& p);

    // Live: each mouth's place in its flight's wave (same order as Mouths()).
    std::vector<Rank> const& Ranks();
    // Live: the server's game time in ms, the clock the trap's cycle runs on.
    uint64_t GameMs();
    // Live: is any of the statues whose box holds (x,y,z) burning now (with slack)?
    bool AnyBurningOver(float x, float y, float z, uint32_t slackMs);
    // Live crossing gate, kept per bot: true while the bot must hold before the
    // bands `bands` (on Mouths()). Logs the start and end of each wait; never more
    // than kMaxCrossWaitMs, then a 30s cool-down; once it sets off, no new wait until
    // the file is through the last band. `who` names the caller in the log.
    bool HoldForBreath(Player* bot, std::vector<Band> const& bands, float fileLen, bool gathered, char const* who,
                       bool follower = false);
    // Live: is `bot` or any group member on its map in a fight? (no waiting then)
    bool PartyInCombat(Player* bot);
    // Live: the file behind the tank: how far its farthest living member is, and
    // whether all are within `gatherYd` and out of every box (margin 0).
    void FileBehind(Player* tank, float gatherYd, float& fileLen, bool& gathered);

    // Live: is a body at (cx,cy,cz) near enough the statues for the rezzer to care?
    bool NearTheStatues(Player* bot, float cx, float cy, float cz, float range);

    // Live: where to cast a resurrect on `target`'s body from (see SafeCastPoint),
    // sight to the body included.
    bool SafeCastPoint(Player* bot, Unit* target, float range, SafePoint& out);
}

#endif
