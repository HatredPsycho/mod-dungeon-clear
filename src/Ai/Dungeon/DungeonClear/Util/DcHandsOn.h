/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_DCHANDSON_H
#define _PLAYERBOT_DCHANDSON_H

#include "Define.h"

class Player;

// A player who runs his own character as a bot (self-bot) and takes the keys back for a moment: the run goes on, but
// no teleport may move that character under his hands. Without a movement key for HANDS_ON_MS he is taken as away,
// and the tank gets its recovery hops again.
namespace DcHandsOn
{
    inline constexpr uint32 HANDS_ON_MS = 30 * 1000;

    // `lastInputMs` 0 = never seen. Pure, unit-tested.
    inline bool Within(uint32 lastInputMs, uint32 nowMs)
    {
        return lastInputMs != 0 && nowMs - lastInputMs < HANDS_ON_MS;
    }

    // A movement packet of this player's own client.
    void NoteMove(Player* player, uint32 moveFlags, uint32 opcode);
    void Forget(Player const* player);

    // True for a self-bot whose player moved it himself a moment ago. Never for an ordinary bot.
    bool Drives(Player* bot);
}

#endif
