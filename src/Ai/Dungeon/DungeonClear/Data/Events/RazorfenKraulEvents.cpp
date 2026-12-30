/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonEventTables.h"
#include "Ai/Dungeon/DungeonClear/Overrides/BossRosterRegistry.h"

// Razorfen Kraul (map 47): no scripted events, only the order of its bosses.
//
// On Mythic the client lists two more bosses, the Blind Hunter and Earthcaller
// Halmgar, on its last two numbers. Taken in that order the party finished with
// Agathelos, then went back for the Hunter it had passed and halfway across the
// Kraul for Halmgar, who stands on the way to Charlga. Walked on the navmesh:
// 3,684 yards in the client's order, 3,068 in this one.
//
// The other difficulties do not have those two: they keep the order they had.
void RegisterRazorfenKraulRoster(std::vector<BossRosterPatch>& t)
{
    BossRosterPatch p;
    p.mapId = 47;
    p.reorder = {
        {4842, 4},  // Earthcaller Halmgar, after Overlord Ramtusk (3)
        {4421, 5},  // Charlga Razorflank
        {4425, 6},  // Blind Hunter
        {4422, 7},  // Agathelos the Raging
    };
    t.push_back(std::move(p));
}
