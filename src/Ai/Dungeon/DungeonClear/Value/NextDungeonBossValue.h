/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_NEXTDUNGEONBOSSVALUE_H
#define _PLAYERBOT_NEXTDUNGEONBOSSVALUE_H

#include <optional>
#include <vector>

#include "Ai/Dungeon/DungeonClear/Data/DungeonBossInfo.h"
#include "Value.h"
#include "Ai/Dungeon/DungeonClear/DcValueKeys.h"

class AiObjectContext;
class Player;
class PlayerbotAI;

class NextDungeonBossValue : public CalculatedValue<std::optional<DungeonBossInfo>>
{
public:
    NextDungeonBossValue(PlayerbotAI* botAI)
        : CalculatedValue<std::optional<DungeonBossInfo>>(botAI, DcKey::NextDungeonBoss, 2)
    {
    }

    // What is left to do here, in clear order: neither done, nor a corpse, nor
    // passed over.
    static std::vector<DungeonBossInfo> Remaining(Player* bot, AiObjectContext* context);

protected:
    std::optional<DungeonBossInfo> Calculate() override;
};

#endif
