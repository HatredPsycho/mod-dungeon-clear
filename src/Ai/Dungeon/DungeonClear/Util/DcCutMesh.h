/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_DCCUTMESH_H
#define _PLAYERBOT_DCCUTMESH_H

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Position.h"

// A tank standing on a piece of navmesh that does not join its objective's.
//
// Some rooms are islands: Scholomance's Jandice room and the hall under
// Kirtonos's porch join nothing else on the mesh. A fight or a fall puts the
// tank in, and no walk leads out. The search then returns a partial corridor and
// the fallback tiers wander the island, because each of their strides looks like
// a route. The way out is the last ground that did route (TryRoutableReturn).
//
// Pure and dependency-free so it unit-tests without a Map.
namespace DcCutMesh
{
    // The route has to stay cut this long: one build from the top of a crate is
    // not an island.
    inline constexpr uint32_t HOLD_MS = 8000;
    // At most one return in this window, whatever the objective.
    inline constexpr uint32_t RETURN_GAP_MS = 60000;
    // Places a complete route was built from, newest last.
    inline constexpr std::size_t TRAIL_MAX = 4;
    // Closer than this to the newest one, it replaces it.
    inline constexpr float TRAIL_SPACING = 15.0f;

    // `cutSince` / `lastReturn` are getMSTime stamps, 0 = never.
    inline bool DueForReturn(uint32_t cutSince, uint32_t lastReturn, uint32_t now)
    {
        return cutSince != 0 && now - cutSince >= HOLD_MS && (lastReturn == 0 || now - lastReturn >= RETURN_GAP_MS);
    }

    // An event step (a drop, a lift, a portal, a wait) crosses the cut on purpose:
    // one that ran this recently still owns where the party stands. `lastDrive` is
    // the executor's stamp, 0 = never.
    inline bool EventOwnsTheCrossing(uint32_t lastDrive, uint32_t now)
    {
        return lastDrive != 0 && now - lastDrive < HOLD_MS;
    }

    // Remember a place a complete route was built from. A few are kept, not one:
    // on the island itself a route to the island's own boss is complete too, and
    // that stamp leads nowhere once the boss is dead.
    inline void Remember(std::vector<Position>& trail, Position const& at)
    {
        if (!trail.empty() && trail.back().GetExactDist(&at) < TRAIL_SPACING)
        {
            trail.back() = at;
            return;
        }
        trail.push_back(at);
        if (trail.size() > TRAIL_MAX)
            trail.erase(trail.begin());
    }

    // The newest remembered place that `joins` the objective, or nullptr.
    template <typename Joins>
    Position const* NewestJoining(std::vector<Position> const& trail, Joins&& joins)
    {
        for (auto it = trail.rbegin(); it != trail.rend(); ++it)
            if (joins(*it))
                return &*it;
        return nullptr;
    }
}

#endif  // _PLAYERBOT_DCCUTMESH_H
