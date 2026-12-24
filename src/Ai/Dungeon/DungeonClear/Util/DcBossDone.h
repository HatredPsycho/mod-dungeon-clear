/*
 * mod-dungeon-clear — DcBossDone.h
 *
 * Is this boss dead? The instance keeps one bit per encounter number, and the
 * client's Mythic lists give the same number to several bosses (twelve of them in
 * Blackrock Spire): the first to die sets the bit for all. So the bit alone only
 * answers for a boss that has its number to itself; for the others it takes the
 * creature's own death. The numbers are counted on the encounters the server
 * loaded, never listed here.
 * Pure (no core objects), unit tested in t/TestDcBossDone.cpp. The live half is
 * DcTargeting::BossDone, the one answer every reader uses.
 */

#ifndef _DC_BOSS_DONE_H
#define _DC_BOSS_DONE_H

#include <algorithm>
#include <map>
#include <utility>
#include <vector>

#include "Ai/Dungeon/DungeonClear/Data/DungeonBossInfo.h"

namespace DcBossDone
{
    enum class Bit : uint8
    {
        Alive,       // not set, and nobody else sets it
        Dead,        // set, and nobody else sets it
        NeedsProof,  // says nothing about this boss: it shares its number, or has none
    };

    constexpr bool Has(uint32 mask, uint32 index) { return index < 32 && (mask & (1u << index)); }

    constexpr Bit Read(uint32 index, bool shared, uint32 mask)
    {
        if (shared)
            return Bit::NeedsProof;
        return Has(mask, index) ? Bit::Dead : Bit::Alive;
    }

    // The numbers several creatures are credited under, as a mask. One pair per
    // encounter: {number, creature}.
    inline uint32 SharedNumbers(std::vector<std::pair<uint32, uint32>> const& encounters)
    {
        std::map<uint32, uint32> owner;
        uint32 shared = 0;
        for (auto const& [index, entry] : encounters)
            if (index < 32)
                if (auto const [it, isNew] = owner.emplace(index, entry); !isNew && it->second != entry)
                    shared |= 1u << index;
        return shared;
    }

    // One row per boss, in number order. A boss listed under two numbers keeps the
    // one it does not share, the kill sets both; else the lowest.
    inline void KeepOneRowPerBoss(std::vector<DungeonBossInfo>& rows, uint32 shared)
    {
        auto const byNumber = [](DungeonBossInfo const& a, DungeonBossInfo const& b)
        { return a.encounterIndex < b.encounterIndex; };
        std::sort(rows.begin(), rows.end(), byNumber);

        std::vector<DungeonBossInfo> kept;
        kept.reserve(rows.size());
        bool moved = false;
        for (DungeonBossInfo const& row : rows)
        {
            auto const it = std::find_if(kept.begin(), kept.end(),
                                         [&row](DungeonBossInfo const& k) { return k.entry == row.entry; });
            if (it == kept.end())
                kept.push_back(row);
            else if (Has(shared, it->encounterIndex) && !Has(shared, row.encounterIndex))
            {
                *it = row;
                moved = true;
            }
        }
        if (moved)
            std::stable_sort(kept.begin(), kept.end(), byNumber);
        rows = std::move(kept);
    }
}

#endif
