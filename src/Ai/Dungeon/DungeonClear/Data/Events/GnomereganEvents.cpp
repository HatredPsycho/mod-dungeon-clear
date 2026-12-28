/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonEventTables.h"
#include "Ai/Dungeon/DungeonClear/Overrides/BossRosterRegistry.h"

// Gnomeregan (map 90): no scripted events, only the order of its bosses.
//
// On Mythic the client lists Techbot (6231) as number 5, after Crowd Pummeler,
// but he patrols the platform by the entrance. Taken in that order the party
// climbed back up from the bottom of the dungeon for him. The client's numbers
// start at 1, so 0 puts him first.
//
// Normal and Heroic do not list him: there he is a patrol, and the order is
// unchanged.
void RegisterGnomereganRoster(std::vector<BossRosterPatch>& t)
{
    BossRosterPatch p;
    p.mapId = 90;
    p.reorder = {
        {6231, 0},  // Techbot
    };
    t.push_back(std::move(p));
}
