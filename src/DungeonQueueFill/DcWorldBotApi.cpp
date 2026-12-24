/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "DungeonQueueFill/DcWorldBotApi.h"

#include "CoaSpecialization.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotFactory.h"
#include "Playerbots.h"
#include "RandomBotLevelMgr.h"
#include "RandomPlayerbotMgr.h"

#if __has_include("CoaBotLoan.h")
#include "CoaBotLoan.h"
#define DC_HAS_COA_BOT_LOAN 1
#else
#define DC_HAS_COA_BOT_LOAN 0
#endif
#if __has_include("CoaWorldBots.h")
#include "CoaWorldBots.h"
#define DC_HAS_COA_WORLD_BOTS 1
#else
#define DC_HAS_COA_WORLD_BOTS 0
#endif

#include "TestRun/DcTestRunManager.h"
#include "Util/DcPlayerbotsConfig.h"

namespace
{
    // What Dungeon Clear can answer on its own until the bot module installs
    // the real thing: its own holds (a test run's reservation, a self-found
    // group's hold, a Dungeon Finder offer to another player) and the level
    // hold that keeps the rebalancer off a borrowed bot. It does not see the
    // bot module's simulated runs nor stop its randomiser.
    class FallbackWorldBotApi final : public DcWorldBotApi
    {
    public:
        bool IsWorldBotAvailable(Player* bot, std::string* why) override
        {
            ObjectGuid const guid = bot->GetGUID();
            char const* reason = nullptr;
            if (RandomBotLevelMgr::IsHeld(guid))
                reason = "held by a bench or another fill";
            else if (DcTestRunManager::Instance().IsReserved(guid))
                reason = "in a Dungeon Clear run";
            else if (CoaLfgOfferedToOther(bot, nullptr))
                reason = "offered to another player";
            if (reason && why)
                *why = reason;
            return reason == nullptr;
        }

        bool IsKeptForArena(Player* /*bot*/) override
        {
            return false;
        }

        bool LendWorldBot(ObjectGuid guid, std::string const& /*owner*/, std::uint32_t /*maxSeconds*/) override
        {
            RandomBotLevelMgr::SetHeld(guid, true);
            return true;
        }

        void ReturnWorldBot(ObjectGuid guid) override
        {
            RandomBotLevelMgr::SetHeld(guid, false);
        }

        bool IsSelfFoundRealm() override
        {
            return DC_PB_CONFIG(coaSelfFound, coaSelfFound);
        }
    };

#if DC_HAS_COA_BOT_LOAN
    // The bot module's own loan (CoaBotLoan.h): it sees CoA World's simulated
    // runs, events and missions, and keeps its randomiser off a lent bot.
    class CoaBotLoanApi final : public DcWorldBotApi
    {
    public:
        bool IsWorldBotAvailable(Player* bot, std::string* why) override
        {
            return CoaBotLoan::IsWorldBotAvailable(bot, why);
        }

#if DC_HAS_COA_WORLD_BOTS
        bool IsTakenByWorld(ObjectGuid guid) override
        {
            return CoaWorld::IsBorrowedBot(guid) || CoaWorld::IsHeld(guid.GetCounter());
        }
#endif

        bool IsKeptForArena(Player* bot) override
        {
            return CoaBotLoan::IsKeptForArena(bot);
        }

        bool LendWorldBot(ObjectGuid guid, std::string const& owner, std::uint32_t maxSeconds) override
        {
            return CoaBotLoan::LendWorldBot(guid, owner, maxSeconds);
        }

        void ReturnWorldBot(ObjectGuid guid) override
        {
            CoaBotLoan::ReturnWorldBot(guid);
        }

        bool IsSelfFoundRealm() override
        {
            return CoaBotLoan::IsSelfFoundRealm();
        }
    };

    CoaBotLoanApi gDefault;
#else
    FallbackWorldBotApi gDefault;
#endif
    DcWorldBotApi* gApi = nullptr;
}

DcWorldBotApi& WorldBotApi()
{
    return gApi ? *gApi : static_cast<DcWorldBotApi&>(gDefault);
}

void SetDcWorldBotApi(DcWorldBotApi* api)
{
    gApi = api;
}
