/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_DCPATROLFORECAST_H
#define _PLAYERBOT_DCPATROLFORECAST_H

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// Where a patrol will be over the next seconds, from its waypoints. Pure.
namespace DcPatrolForecast
{
    constexpr std::uint32_t STEP_MS = 1000;
    constexpr std::uint32_t HOLD_MARGIN_MS = 8000;  // held past the forecast: it stops on the way, or is being fought

    struct Point
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };

    struct Node
    {
        Point at;
        float speed = 0.0f;         // yards a second, on the way to it
        std::uint32_t delayMs = 0;  // spent on it
    };

    // The first moment within `horizonMs` at which `inReach(point)` holds, a step at a time, for a patrol that stands at
    // `from` and walks to nodes[next], then on, round and round. 0 = it never does; a patrol already there is not
    // asked about, the caller sees it.
    template <typename Near>
    std::uint32_t ArrivesIn(Point const& from, std::vector<Node> const& nodes, std::size_t next,
                            std::uint32_t horizonMs, Near const& inReach)
    {
        if (nodes.empty())
            return 0;
        Point at = from;
        next %= nodes.size();
        std::uint32_t waitMs = 0;
        for (std::uint32_t ms = STEP_MS; ms <= horizonMs; ms += STEP_MS)
        {
            std::uint32_t leftMs = STEP_MS;
            // Bounded: nodes on top of each other take no time.
            for (std::size_t hops = 0; leftMs && hops <= nodes.size(); )
            {
                if (waitMs)
                {
                    std::uint32_t const spent = waitMs < leftMs ? waitMs : leftMs;
                    waitMs -= spent;
                    leftMs -= spent;
                    continue;
                }
                Node const& node = nodes[next];
                if (node.speed <= 0.0f)
                    return 0;
                float const dx = node.at.x - at.x;
                float const dy = node.at.y - at.y;
                float const dz = node.at.z - at.z;
                float const length = std::sqrt(dx * dx + dy * dy + dz * dz);
                float const reach = node.speed * float(leftMs) / 1000.0f;
                if (length > reach)
                {
                    float const part = reach / length;
                    at = {at.x + dx * part, at.y + dy * part, at.z + dz * part};
                    break;
                }
                leftMs -= static_cast<std::uint32_t>(length / node.speed * 1000.0f);
                at = node.at;
                waitMs = node.delayMs;
                next = (next + 1) % nodes.size();
                ++hops;
            }
            if (inReach(at))
                return ms;
        }
        return 0;
    }

    // Whether the pull waits for what is coming. `since`: when this pack was first held for it, 0 = never. One budget
    // a pack, so a patrol that keeps coming round cannot hold the run.
    inline bool Holds(bool coming, std::uint32_t since, std::uint32_t now, std::uint32_t horizonMs)
    {
        return coming && (!since || now - since < horizonMs + HOLD_MARGIN_MS);
    }
}

#endif  // _PLAYERBOT_DCPATROLFORECAST_H
