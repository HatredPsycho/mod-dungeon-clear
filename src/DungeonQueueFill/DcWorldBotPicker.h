/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_DCWORLDBOTPICKER_H
#define _PLAYERBOT_DCWORLDBOTPICKER_H

#include <cstdint>
#include <string>
#include <vector>

// Dungeon finder instant fill, "world bots first" (DungeonClear.DungeonQueueFill.WorldBots).
//
// Before the fill claims a character from the addclass reserve, it looks for a
// bot that is ALREADY online and free: first one of the queuing player's guild,
// then one of the guild named by DungeonQueueFill.PreferGuild, then (mode 2)
// any free bot. The player then runs the dungeon with bots they know.
//
// A world bot is borrowed exactly as it is. Its level, talents, gear, guild and
// position are never changed, on any realm: on a self-found world (Squid World)
// they are its own, and elsewhere they are still somebody's world. A bot that
// does not fit the dungeon as it stands (level outside the band, no spec for
// the missing role, busy) is passed over, and the role goes to the reserve.
//
// This file is PURE: the job reads each candidate's state off the live Player
// and the bot module, and this decides. Same inputs, same picks.
namespace DcWorldBotPicker
{
    // DungeonQueueFill.WorldBots.
    enum class Mode : std::uint8_t
    {
        Off = 0,    // the reserve only, as before
        Guild = 1,  // the player's guild, then PreferGuild
        Any = 2,    // then any free bot of the player's faction
    };

    Mode ModeFrom(std::uint32_t value);

    // Role bits, the same values as the planner's (DcDungeonQueueFillPlanner).
    inline constexpr std::uint8_t kRoleTank = 0x02;
    inline constexpr std::uint8_t kRoleHealer = 0x04;
    inline constexpr std::uint8_t kRoleDamage = 0x08;

    // One online bot, as the job read it.
    struct Candidate
    {
        std::uint64_t guid = 0;
        std::uint32_t guildId = 0;  // 0: no guild
        std::uint32_t level = 0;
        std::uint8_t classId = 0;
        std::uint8_t roleMask = 0;  // the role its CURRENT spec plays (one bit; 0: unknown)
        bool sameFaction = false;
        bool inGroup = false;
        bool inInstance = false;    // a dungeon, raid or battleground map
        bool inCombat = false;
        bool dead = false;
        bool queued = false;        // in an LFG or battleground queue
        bool hasHumanMaster = false;
        bool busy = false;          // the bot module says so (simulated run, guild activity...)
        bool coolingDown = false;   // lent by a fill less than WorldBotCooldown ago
        bool held = false;          // already held by another fill job
        bool keptForArena = false;  // in an active arena team
    };

    // What the fill wants of a world bot.
    struct Want
    {
        Mode mode = Mode::Off;
        std::uint32_t playerGuildId = 0;
        std::uint32_t preferGuildId = 0;  // 0: none named, or the name matched no guild
        std::uint32_t minLevel = 0;       // the dungeon's band, inclusive
        std::uint32_t maxLevel = 0;
        std::uint32_t playerLevel = 0;    // ties go to the bot nearest this level
        // The reserve had nobody for the place: the members of active arena teams,
        // passed over until then, may be borrowed too.
        bool lastResort = false;
    };

    // Why a candidate is passed over, the first reason found (the order is the
    // order of the checks below). Logged by the job, one word per bot.
    enum class Reject : std::uint8_t
    {
        None,
        Faction,
        Guild,      // mode Guild and not of the player's nor the preferred guild
        Level,
        Group,
        Instance,
        Combat,
        Dead,
        Queued,
        Master,
        Busy,
        Cooldown,
        Held,
        Arena,      // kept for its arena team
        Role,       // its spec plays no role the fill needs (checked per slot)
    };

    char const* RejectName(Reject r);

    // Every check that does not depend on the slot. Mode Off rejects nothing
    // here: the caller never asks then.
    Reject Check(Candidate const& c, Want const& want);

    // 0 the player's guild, 1 the preferred guild, 2 any other bot. A bot in
    // the player's guild that is also the preferred guild is tier 0.
    int Tier(Candidate const& c, Want const& want);

    // Whether `c` may take a slot of `slotRole` (one role bit). A class listed
    // in DcTestComp::NoTankClass (a Warcraft Reborn death knight) never tanks.
    bool PlaysRole(Candidate const& c, std::uint8_t slotRole);

    // The pick for each slot, in slot order: an index into `candidates`, or -1
    // when no world bot fits and the slot goes to the reserve. Slots are served
    // in the order given (the planner puts the tank first, then the healer,
    // where the choice is narrowest). For each slot: the lowest tier, then the
    // level nearest the player's, then the seed. A candidate is picked once.
    std::vector<int> PickForSlots(std::vector<std::uint8_t> const& slotRoles,
                                  std::vector<Candidate> const& candidates, Want const& want,
                                  std::uint32_t seed);

    // The line the player reads for a world bot that joins (English, one sentence).
    std::string JoinNotice(std::string const& botName, bool fromPlayerGuild, std::string const& guildName);
}

#endif  // _PLAYERBOT_DCWORLDBOTPICKER_H
