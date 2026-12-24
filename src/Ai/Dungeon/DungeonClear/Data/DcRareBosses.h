/*
 * mod-dungeon-clear — DcRareBosses.h
 *
 * The rare creatures that count as bosses, most of them on Mythic only: optional
 * kills a party in a hurry may leave out (DungeonClear.SkipRareBosses). Their rank
 * in the database says "boss" like the others', hence the list. Bosses called by
 * an event and end bosses are not in it.
 * Pure (no core objects), unit tested in t/TestDcRareBosses.cpp.
 */

#ifndef _DC_RARE_BOSSES_H
#define _DC_RARE_BOSSES_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

#include "Ai/Dungeon/DungeonClear/Data/DungeonBossInfo.h"

namespace DcRareBosses
{
inline constexpr std::array<std::uint32_t, 26> ENTRIES = {
    1720,   // Bruegal Ironknuckle, the Stockade
    3586,   // Miner Johnson, the Deadmines
    3872,   // Captain Midwinter, Shadowfang Keep
    4425,   // Blind Hunter, Razorfen Kraul
    4842,   // Earthcaller Halmgar, Razorfen Kraul
    5912,   // Brightwing, Wailing Caverns
    6228,   // Dark Iron Ambassador, Gnomeregan
    6488,   // Fallen Champion, Scarlet Monastery
    6489,   // Ironspine, Scarlet Monastery
    6490,   // Azshir the Sleepless, Scarlet Monastery
    7354,   // Ragglesnout, Razorfen Downs
    8923,   // Panzor the Invincible, Blackrock Depths
    9217,   // Wizz'Magg the Magus, Blackrock Spire
    9218,   // Razmorg the Decapitator, Blackrock Spire
    9219,   // Chop'gog the Butcher, Blackrock Spire
    9596,   // Bannok Grimaxe, Blackrock Spire
    9718,   // Ghok Bashguud, Blackrock Spire
    10080,  // Sandarr Dunereaver, Zul'Farrak
    10081,  // Dustwraith, Zul'Farrak
    10082,  // Zerillis, Zul'Farrak
    10263,  // Xot'hot the Burning, Blackrock Spire
    10376,  // Crystal Fang, Blackrock Spire
    10393,  // Skul, Stratholme
    10509,  // Jed Runewatcher, Blackrock Spire
    10809,  // Stonespine, Stratholme
    11467,  // Tsu'zee, Dire Maul
};

constexpr bool IsRare(std::uint32_t entry)
{
    return std::binary_search(ENTRIES.begin(), ENTRIES.end(), entry);
}

// The optional bosses the tank calls himself (DungeonClear.SummonGrilek and
// DungeonClear.SummonZelemar).
inline constexpr std::uint32_t GRILEK = 15082;
inline constexpr std::uint32_t ZELEMAR = 17830;

// Not called, not in the run: neither listed nor counted.
inline void DropUncalled(std::vector<DungeonBossInfo>& bosses, bool summonGrilek, bool summonZelemar)
{
    std::erase_if(bosses, [=](DungeonBossInfo const& info)
    { return (!summonGrilek && info.entry == GRILEK) || (!summonZelemar && info.entry == ZELEMAR); });
}

// Skip the bosses of `bosses` that `leave` names; their names, for the player. `enterInstance`
// takes the run into this instance and comes first: the first time a bot is seen in
// one, that empties the skips, and the next look at the boss list would do it.
template <typename EnterInstance, typename Leave>
std::string LeaveOut(std::vector<DungeonBossInfo> const& bosses, std::unordered_set<std::uint32_t>& skipped,
                     EnterInstance&& enterInstance, Leave&& leave)
{
    enterInstance();
    std::string names;
    for (DungeonBossInfo const& info : bosses)
        if (info.kind == DungeonAnchorKind::Boss && leave(info.entry))
        {
            skipped.insert(info.entry);
            names += (names.empty() ? "" : ", ") + info.name;
        }
    return names;
}
}

#endif
