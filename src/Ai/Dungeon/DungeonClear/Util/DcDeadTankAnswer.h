/*
 * mod-dungeon-clear — DcDeadTankAnswer.h
 *
 * A clear starts with a living tank, and a dead one said nothing: a player who
 * typed `dc on` over their dead party got no answer at all. One bot tells them.
 *
 * Pure (no core types), unit tested in t/TestDcDeadTankAnswer.cpp.
 */

#ifndef _DUNGEONCLEAR_DCDEADTANKANSWER_H
#define _DUNGEONCLEAR_DCDEADTANKANSWER_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace DcDeadTankAnswer
{
    struct Member
    {
        std::uint64_t guid = 0;
        bool tank = false;
        bool alive = false;
        bool sameMaster = false;  // answers the same player as the bot asking
    };

    inline constexpr std::size_t NOBODY = static_cast<std::size_t>(-1);

    // The dead tank `self` must name, or NOBODY when it has nothing to say: a
    // tank still stands, the party has none, or another bot of the same player
    // speaks (the lowest guid does). `bots` are the group's bots on this map.
    inline std::size_t TankToName(std::vector<Member> const& bots, std::uint64_t self)
    {
        std::size_t dead = NOBODY;
        for (std::size_t i = 0; i < bots.size(); ++i)
        {
            Member const& m = bots[i];
            if (m.sameMaster && m.guid < self)
                return NOBODY;
            if (!m.tank)
                continue;
            if (m.alive)
                return NOBODY;
            if (dead == NOBODY)
                dead = i;
        }
        return dead;
    }

    // Every bot is down. Only then may the player be told of `release`: a bot still
    // alive takes that word as "wait here" and stops following.
    inline bool AllDead(std::vector<Member> const& bots)
    {
        for (Member const& m : bots)
            if (m.alive)
                return false;
        return !bots.empty();
    }
}

#endif
