/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _DC_FAR_FIGHT_H
#define _DC_FAR_FIGHT_H

#include <cmath>
#include <cstddef>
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
        TooLong,
        Door,
        Wakes
    };

    // A fight near the tank but out of its sight: may the tank walk there? Near in a
    // straight line can be a wing of stairs away on foot, right past a sleeping boss.
    // Without a route the mover decides, as it always did.
    inline bool NearFightMayBeWalkedTo(Way way)
    {
        return way == Way::Clear || way == Way::NoRoute;
    }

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
