/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "DcHandsOn.h"

#include <algorithm>
#include <mutex>
#include <unordered_map>

#include "Ai/Dungeon/DungeonClear/Util/DcPlayerbotCompat.h"
#include "Map.h"
#include "ObjectGuid.h"
#include "Opcodes.h"
#include "Player.h"
#include "Timer.h"
#include "UnitDefines.h"

namespace
{
    // Written and read by the map threads.
    std::mutex gLock;
    std::unordered_map<ObjectGuid, uint32> gLastInputMs;

    // A key or the mouse, never what the client reports of a move the server made (a fall, a spline).
    bool IsInput(uint32 moveFlags, uint32 opcode)
    {
        switch (opcode)
        {
            case MSG_MOVE_START_FORWARD:
            case MSG_MOVE_START_BACKWARD:
            case MSG_MOVE_START_STRAFE_LEFT:
            case MSG_MOVE_START_STRAFE_RIGHT:
            case MSG_MOVE_START_TURN_LEFT:
            case MSG_MOVE_START_TURN_RIGHT:
            case MSG_MOVE_START_ASCEND:
            case MSG_MOVE_START_DESCEND:
            case MSG_MOVE_JUMP:
            case MSG_MOVE_SET_FACING:
                return true;
            case MSG_MOVE_HEARTBEAT:  // a key held down
                return (moveFlags & (MOVEMENTFLAG_FORWARD | MOVEMENTFLAG_BACKWARD | MOVEMENTFLAG_STRAFE_LEFT |
                                     MOVEMENTFLAG_STRAFE_RIGHT)) != 0;
            default:
                return false;
        }
    }
}

namespace DcHandsOn
{
    void NoteMove(Player* player, uint32 moveFlags, uint32 opcode)
    {
        if (!player || !IsInput(moveFlags, opcode) || !player->FindMap() || !player->FindMap()->IsDungeon())
            return;
        std::lock_guard<std::mutex> guard(gLock);
        gLastInputMs[player->GetGUID()] = std::max<uint32>(1, getMSTime());
    }

    void Forget(Player const* player)
    {
        if (!player)
            return;
        std::lock_guard<std::mutex> guard(gLock);
        gLastInputMs.erase(player->GetGUID());
    }

    bool Drives(Player* bot)
    {
        if (!bot || !DcPlayerbotCompat::IsSelfBot(bot))
            return false;
        std::lock_guard<std::mutex> guard(gLock);
        auto const it = gLastInputMs.find(bot->GetGUID());
        return it != gLastInputMs.end() && Within(it->second, getMSTime());
    }
}
