/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_DCWORLDBOTAPI_H
#define _PLAYERBOT_DCWORLDBOTAPI_H

#include "ObjectGuid.h"

#include <cstdint>
#include <string>

class Player;

// What the dungeon finder fill needs from the bot module to borrow a bot that
// lives in the world (DungeonQueueFill.WorldBots). The bot module owns these
// answers (its simulated runs, its guild activities, its randomiser), so the
// fill asks rather than copying that logic. A module that provides them
// installs its own implementation with SetDcWorldBotApi at startup.
//
// When the bot module ships CoaBotLoan.h (CoaBotLoan::IsWorldBotAvailable,
// LendWorldBot, ReturnWorldBot, IsSelfFoundRealm), the default implementation
// is built on it. Without that header the fallback below answers: every bot the fill's own checks
// accept is available, lending and returning do nothing, and the realm is
// self-found when AiPlayerbot.CoaSelfFound is set. That fallback cannot see a
// simulated run nor stop the randomiser during the loan, which is why
// DungeonQueueFill.WorldBots stays 0 by default.
class DcWorldBotApi
{
public:
    virtual ~DcWorldBotApi() = default;

    // Whether `bot` may be borrowed now; when not, `why` says what holds it.
    virtual bool IsWorldBotAvailable(Player* bot, std::string* why) = 0;

    // Whether an activity of the living world (an event, a simulated dungeon on its
    // way to the entrance) has `guid`: it teleports the bot or logs it out in a few
    // minutes, whatever the bot does by then. World thread only.
    virtual bool IsTakenByWorld(ObjectGuid /*guid*/) { return false; }

    // Whether `bot` plays in an active arena team, which waits for it as long as
    // it is lent: borrowed only when nobody else can fill the place.
    virtual bool IsKeptForArena(Player* bot) = 0;

    // The fill borrows `guid` for `owner` (the fill job's id) for at most
    // `maxSeconds`: nothing in the bot module may randomise, teleport, log out
    // or reassign it until it is returned or the loan runs out. False when the
    // bot is already lent to another owner. Only after IsWorldBotAvailable.
    virtual bool LendWorldBot(ObjectGuid guid, std::string const& owner, std::uint32_t maxSeconds) = 0;

    // The loan is over: the bot module takes it back as it was.
    virtual void ReturnWorldBot(ObjectGuid guid) = 0;

    // A self-found realm (Squid World): no bot is ever relevelled nor regeared.
    virtual bool IsSelfFoundRealm() = 0;
};

// The implementation in use (the fallback until a module installs its own).
DcWorldBotApi& WorldBotApi();

// Install `api` (owned by the caller, alive for the worldserver's life);
// nullptr puts the fallback back.
void SetDcWorldBotApi(DcWorldBotApi* api);

#endif  // _PLAYERBOT_DCWORLDBOTAPI_H
