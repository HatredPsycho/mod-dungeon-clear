/*
 * mod-dungeon-clear — DcShutDoor.h
 *
 * Which shut door a walk goes through. The navmesh does not know doors, so a mob
 * behind one reads as reachable, and a tank that is stuck would fight its way to it
 * where no player can follow.
 * Pure (no core types), unit tested in t/TestDcShutDoor.cpp.
 */

#ifndef _DC_SHUT_DOOR_H
#define _DC_SHUT_DOOR_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <vector>

#include "G3D/Vector3.h"

#include "Ai/Dungeon/DungeonClear/Util/DungeonClearMath.h"

namespace DcShutDoor
{
    struct Door
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        std::uint32_t entry = 0;
    };

    // The door `route` goes through, or null. A leg must pass within `band` of it on
    // its own floor AND be cut by a game object: a door off to the side does the
    // first, a chair the second. `cut(a, b)` is asked last, as it costs a ray.
    // `followsTheMesh`: the path engine answers with a straight line when it finds no
    // way, and that line says nothing about doors.
    template <typename CutFn>
    Door const* Crossed(std::vector<G3D::Vector3> const& route, bool followsTheMesh, std::vector<Door> const& doors,
                        float band, float floorBand, CutFn&& cut)
    {
        if (!followsTheMesh)
            return nullptr;
        for (std::size_t i = 0; i + 1 < route.size(); ++i)
        {
            G3D::Vector3 const& a = route[i];
            G3D::Vector3 const& b = route[i + 1];
            Door const* nearest = nullptr;
            float best = band * band;
            for (Door const& door : doors)
            {
                if (door.z < std::min(a.z, b.z) - floorBand || door.z > std::max(a.z, b.z) + floorBand)
                    continue;
                float const away = DungeonClearMath::DistSqToSegment2D(door.x, door.y, a.x, a.y, b.x, b.y);
                if (away > best)
                    continue;
                best = away;
                nearest = &door;
            }
            if (nearest && cut(a, b))
                return nearest;
        }
        return nullptr;
    }

    enum class Look : std::uint8_t
    {
        Free,        // reachable, no shut door on the way
        Shut,        // behind a shut door
        NoWay,
    };

    struct Pick
    {
        std::size_t index = SIZE_MAX;  // SIZE_MAX: nobody to pull
        std::size_t behind = 0;        // how many were seen behind a shut door
        bool gaveUp = false;           // the budget ran out: somebody may be left
    };

    // The first of `count` mobs, nearest first, that no shut door cuts off. `look(i)`
    // walks the paths, so at most `budget` mobs behind a door are looked at. A mob that
    // stands with one already found there (`together(i, j)`) is left for last: a big
    // pack behind the door would use the budget up before the mob on this side. It is
    // still looked at, as a grate lets two sides see each other.
    template <typename LookFn, typename TogetherFn>
    Pick Nearest(std::size_t count, std::size_t budget, LookFn&& look, TogetherFn&& together)
    {
        Pick pick;
        std::vector<std::size_t> behind, later;
        auto const take = [&](std::size_t i)
        {
            Look const seen = look(i);
            if (seen == Look::Free)
                pick.index = i;
            else if (seen == Look::Shut)
                behind.push_back(i);
            pick.behind = behind.size();
            return seen == Look::Free;
        };
        for (std::size_t i = 0; i < count; ++i)
        {
            if (std::any_of(behind.begin(), behind.end(), [&](std::size_t j) { return together(i, j); }))
            {
                later.push_back(i);
                continue;
            }
            if (behind.size() >= budget)
            {
                pick.gaveUp = true;
                return pick;
            }
            if (take(i))
                return pick;
        }
        for (std::size_t const i : later)
        {
            if (behind.size() >= budget)
            {
                pick.gaveUp = true;
                return pick;
            }
            if (take(i))
                return pick;
        }
        return pick;
    }

    // What the last looks found. The log hears of each mob once in a run, and once
    // that nobody is left on this side, until somebody is again.
    class Said
    {
    public:
        // A tank that found nobody is stuck, and asks on every tick: not that often.
        static constexpr std::uint32_t AGAIN_MS = 2000;

        bool Mob(std::uint64_t guid) { return _mobs.insert(guid).second; }

        bool Nobody(std::uint32_t nowMs)
        {
            bool const first = !_nobody;
            _nobody = true;
            _sinceMs = nowMs;
            return first;
        }

        void Somebody() { _nobody = false; }
        bool TooSoon(std::uint32_t nowMs) const { return _nobody && nowMs - _sinceMs < AGAIN_MS; }

    private:
        std::set<std::uint64_t> _mobs;
        bool _nobody = false;
        std::uint32_t _sinceMs = 0;
    };
}

#endif
