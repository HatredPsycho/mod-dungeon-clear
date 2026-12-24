/*
 * mod-dungeon-clear — DcCrowdHold.h
 *
 * Is the fight at the camp of a crowded room getting anywhere? It is while an enemy
 * goes lower than it ever was, or a new one arrives. One that heals itself or
 * another and is brought back down to where it was changes nothing. And whatever
 * happens it ends after a while: enemies may keep coming for good.
 * Pure (no core types), unit tested in t/TestPullDecisions.cpp.
 */

#ifndef _DC_CROWD_HOLD_H
#define _DC_CROWD_HOLD_H

#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

struct DcCrowdHold
{
    static constexpr std::uint32_t MAX_MS = 5 * 60 * 1000;

    std::unordered_map<std::uint64_t, float> lowest;  // health in percent, by enemy
    std::uint32_t begun = 0;                          // the first look
    std::uint32_t since = 0;                          // the last progress

    void Observe(std::vector<std::pair<std::uint64_t, float>> const& enemies, std::uint32_t nowMs)
    {
        bool progress = !since;
        if (!begun)
            begun = nowMs;
        for (auto const& [enemy, health] : enemies)
        {
            auto const [it, isNew] = lowest.emplace(enemy, health);
            if (!isNew && health >= it->second)
                continue;
            it->second = health;
            progress = true;
        }
        if (progress)
            since = nowMs;
    }

    bool TooLong(std::uint32_t nowMs) const { return begun && nowMs - begun >= MAX_MS; }
};

#endif
