/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_DCDUNGEONQUEUEFILLPLANNER_H
#define _PLAYERBOT_DCDUNGEONQUEUEFILLPLANNER_H

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "TestRun/DcTestComp.h"
#include "TestRun/DcTestDungeonRegistry.h"

// The role arithmetic behind an RDF instant fill: given the humans who just
// queued and the roles they ticked, which bots does the party still need?
//
// Engine-free on purpose — no Player, no LFGMgr, no ObjectGuid — for the same
// reason DcTestRoster and DcTestGearTiers are: this is the half of the feature
// with combinatorics in it (multi-role players, partial parties, the
// death-knight level gate), and a pure kernel is the only half that can be
// exhaustively unit-tested. Turning a plan into logins, factory rolls and
// CMSG_LFG_JOIN packets belongs to DcDungeonQueueFillJob.
//
// Two rules the caller depends on:
//
//   1. A human who ticked several roles plays exactly ONE of them, drawn at
//      random from the roles they ticked. Ticking "tank or dps" says the
//      player is willing to do either, not that they will do both — the party
//      still owes them the other four slots, so the bot deficit is always
//      kPartySize - humans, never one short. The draw is over the legal
//      assignments only (see AssignHumanRoles), so a random pick can never
//      strand a party the roles could have made.
//   2. Every bot is given a SINGLE-role mask. LFGMgr::CheckGroupRoles solves a
//      role assignment over the whole proposal; a bot offering two roles adds
//      a branch that can resolve into a party with no tank. One bit each means
//      the deficit this planner computed is the deficit the matchmaker sees.
//   3. Two dungeons in a row must not hand the player the same party. The
//      class draw alone cannot promise that: the tank pool holds three classes
//      (four in Wrath) and the healer pool four, so an independent draw
//      repeats the tank a quarter of the time. `avoidClasses` carries the
//      classes the player's LAST fill fielded, and they are vetoed while any
//      alternative remains. It is an argument rather than state so the kernel
//      stays pure: same humans, same seed, same avoid set, same party.
namespace DcDungeonQueueFillPlanner
{
    // splitmix32: the one PRNG this feature draws on, seeded by its caller and
    // pure. Public because the pool-character draw in DcDungeonQueueFillJob
    // must share the stream rather than reach for rand(): a fill has to replay
    // from the seed in its log line, and the unit tests must not flake.
    // Advances `state` and returns the draw.
    std::uint32_t NextRand(std::uint32_t& state);

    // Role bits, mirroring lfg::LfgRoles. Spelled out here rather than included
    // so the kernel stays free of core headers; pinned against the core values
    // by a gtest.
    inline constexpr std::uint8_t kRoleNone   = 0x00;
    inline constexpr std::uint8_t kRoleLeader = 0x01;
    inline constexpr std::uint8_t kRoleTank   = 0x02;
    inline constexpr std::uint8_t kRoleHealer = 0x04;
    inline constexpr std::uint8_t kRoleDamage = 0x08;

    // 1 tank / 1 healer / 3 dps — lfg::LFG_TANKS_NEEDED and friends. Same
    // spell-it-out-and-pin-it treatment as the role bits.
    inline constexpr std::size_t kTanksNeeded   = 1;
    inline constexpr std::size_t kHealersNeeded = 1;
    inline constexpr std::size_t kDpsNeeded     = 3;
    inline constexpr std::size_t kPartySize     = 5;

    // One human already in the queue. The mask is the post-validation value
    // read back from LFGMgr::GetRoles, not the client's raw request.
    struct Human
    {
        std::uint8_t roleMask = kRoleNone;
    };

    // One bot to provision and queue.
    struct Slot
    {
        char const* role = "dps";               // "tank" | "heal" | "dps"
        std::uint8_t roleMask = kRoleDamage;    // exactly one of the three bits
        std::uint8_t classId = 0;
        char const* specName = "";              // premade-spec template to force
        char const* fallbackSpec = "";          // substring match if absent
        // A Conquest of Azeroth slot: classId stays 0 until the claim picks a
        // pool character of a CoA class, and the role is given in the world
        // (CoaSwitchRole) rather than by a premade-spec template.
        bool anyCoaClass = false;
    };

    enum class Kind : std::uint8_t
    {
        Ok,
        NoHumans,      // nothing to fill around
        PartyFull,     // kPartySize humans already — nothing to add
        Unresolvable   // the humans' roles cannot make a legal 1/1/3 party
    };

    struct Result
    {
        Kind kind = Kind::Unresolvable;
        std::vector<Slot> slots;  // filled only when Ok; may be empty for PartyFull
        std::string detail;       // human sentence for every non-Ok kind
        // The one role each human was given, in the order they were passed in.
        // Empty for NoHumans/PartyFull; all kRoleNone when the roles cannot make
        // a party at all. The job logs it, because "which role is the player
        // playing" is the first question asked of a fill that looks short.
        std::vector<std::uint8_t> humanRoles;
    };

    // The single role each human is assigned, in the order they were given —
    // one role per human, drawn uniformly from the LEGAL assignments (every
    // human on a role they ticked, nobody over the 1/1/3 quota). All kRoleNone
    // when there is no legal assignment — two tank-only players, say — which is
    // itself the signal that the party cannot be completed (see Unresolvable).
    // `seed` picks which legal assignment: same seed, same roles.
    std::vector<std::uint8_t> AssignHumanRoles(std::vector<Human> const& humans,
                                               std::uint32_t seed);

    // Plan the fill. `level` is the level the bots will be provisioned at (the
    // queuing player's, or the group leader's) and `expansion` the lowest
    // expansion in the queued dungeon set; together they gate the death-knight
    // rows exactly the way a test run's do. `seed` makes the role and class
    // draws deterministic — same inputs, same party — so a fill that trips a
    // bug can be reproduced from the seed in its log line.
    // `avoidClasses` are the classes the player's previous fill fielded (see
    // rule 3). Each is passed over while its role pool still offers a class
    // that is neither already in this party nor on the list; when the pool
    // runs out the veto is dropped rather than the fill failing, because a
    // repeated class is a disappointment and a missing tank is a broken
    // dungeon. Empty for a player with no fill behind them.
    Result Plan(std::vector<Human> const& humans, std::uint32_t level, std::uint32_t expansion,
                std::uint32_t seed, std::vector<std::uint8_t> const& avoidClasses = {},
                bool coaClasses = false);

    // The slot Plan emits for each role on a Conquest of Azeroth realm.
    Slot CoaSlot(char const* role);

    // Which pool character a CoA slot takes, given the class of each free
    // candidate: one whose class is not known unable to play the role
    // (`unableClasses`, learned when CoaSwitchRole refused it), preferring a
    // class the party does not field yet. Index into `candidateClasses`, or -1
    // when every candidate's class is known unable. Pure, for the tests.
    std::ptrdiff_t PickCoaCandidate(std::vector<std::uint8_t> const& candidateClasses,
                                    std::set<std::uint8_t> const& unableClasses,
                                    std::set<std::uint8_t> const& usedClasses,
                                    std::uint32_t& state);

    // How many other characters a CoA slot may try after its first. A class refused
    // for the role is not one of them: it is marked, and the next draw has one fewer.
    inline constexpr std::uint8_t COA_REDRAWS_MAX = 4;

    // One more try for a CoA slot: false when it has had them all.
    bool TakeCoaRedraw(std::uint8_t& redraws, bool classRefused);

    // Setup as a whole, redraws included, against SetupTimeoutSec: each stage has
    // that long, and a redraw starts them again. A bot the queue refuses costs one:
    // the first and COA_REDRAWS_MAX others, and one more for all the logins.
    inline constexpr std::uint32_t SETUP_TIMEOUTS_MAX = COA_REDRAWS_MAX + 2;

    inline bool SetupTookTooLong(std::uint32_t setupMs, std::uint32_t stageTimeoutMs)
    {
        return setupMs / SETUP_TIMEOUTS_MAX >= stageTimeoutMs;
    }

    // How long the bots of a formed group wait for a player who went offline, as
    // the bots of any other group do (AiPlayerbot.CoaOrphanGroupReleaseDelay).
    inline constexpr std::uint32_t PLAYER_AWAY_MS = 300000;

    // The player is offline: do the bots stay? The core keeps an offline player in
    // a Dungeon Finder group, so they do while the player is still a member. Before the
    // group is formed there is nothing to come back to.
    inline bool WaitsForPlayer(bool formed, bool stillMember, std::uint32_t awayMs)
    {
        return formed && stillMember && awayMs < PLAYER_AWAY_MS;
    }

    // While the bots wait, is the run to be held now? Only with no other player online
    // to go on with, and once: a player who comes back may have resumed it.
    inline bool HoldsTheRun(bool anyPlayerOnline, bool alreadyHeld)
    {
        return !anyPlayerOnline && !alreadyHeld;
    }

    // Whether a fill may open, by DungeonQueueFill.Enable and
    // DungeonQueueFill.MaxHumansOnline:
    //   Enable = 1           -> always on, however many players are online;
    //   MaxHumansOnline = 0  -> never on by itself (Enable alone decides);
    //   otherwise            -> on while fewer than MaxHumansOnline real
    //                           players are online, the queueing one included.
    // A small realm gets the fill without touching anything; once enough
    // people are online to make parties of their own, the bots stop taking
    // their places in the queue. Asked when a player queues, never of a fill
    // already in flight. Pure, for the tests.
    inline bool FillOpen(bool enable, std::uint32_t maxHumansOnline, std::uint32_t humansOnline)
    {
        if (enable)
            return true;
        return maxHumansOnline > 0 && humansOnline < maxHumansOnline;
    }

    // Whether the feature can open a fill at all under these settings — false
    // only when both switches are off. While it is false, fills in flight are
    // released; a realm crossing the player threshold never does that.
    inline bool FillPossible(bool enable, std::uint32_t maxHumansOnline)
    {
        return enable || maxHumansOnline > 0;
    }

    // The notice a player gets when a fill gives up: they stay in the real
    // queue and are told why in a few plain words, so a failure can be
    // understood without the server log. An empty reason keeps the bare
    // sentence. Pure, for the tests.
    inline std::string FailureNotice(std::string const& reason)
    {
        std::string out = "|cffff8000[Dungeon Finder]|r Could not fill your group this time";
        if (!reason.empty())
            out += " (" + reason + ")";
        out += " \xe2\x80\x94 you are still queued normally.";
        return out;
    }

    // "no bot can play tank" from a role token ("tank" | "heal" | "dps").
    inline std::string NoBotForRole(std::string const& role)
    {
        std::string const word = role == "heal" ? "healer" : role == "dps" ? "damage" : role;
        return "no bot can play " + word;
    }

    // The levels every one of `dungeons` (lowest, highest) takes. The core let the player in, so his own level is always
    // in the band; with no level in common, it is the only one.
    inline std::pair<std::uint32_t, std::uint32_t> LevelBand(
        std::vector<std::pair<std::uint32_t, std::uint32_t>> const& dungeons, std::uint32_t player)
    {
        std::uint32_t lo = 0;
        std::uint32_t hi = 255;
        for (auto const& [lowest, highest] : dungeons)
        {
            lo = lowest > lo ? lowest : lo;
            hi = highest < hi ? highest : hi;
        }
        if (lo > hi)
            return {player, player};
        return {lo < player ? lo : player, hi > player ? hi : player};
    }

    // Whether a reserve character of `level` may fill a slot. Where the bot
    // factory keeps a bot's own level (self-found), only one already inside
    // the dungeon's band [lo, hi] can join: rolling one would leave it at its
    // level, a level 1 bot in a level 18 dungeon. Elsewhere every level may,
    // the roll brings it to the player's.
    inline bool ReserveLevelFits(bool keepsOwnLevel, std::uint32_t level, std::uint32_t lo, std::uint32_t hi)
    {
        return !keepsOwnLevel || (level >= lo && level <= hi);
    }

    // How far from the player's level a self-found bot of the reserve is looked for: near him first, then anywhere in
    // the dungeons' band. A Classic dungeon takes level 15 to 60, and a bot of 15 is no help beside a player of 60.
    inline constexpr std::uint32_t RESERVE_REACH[] = {5, 10, 255};

    inline bool WithinReach(std::uint32_t level, std::uint32_t player, std::uint32_t reach)
    {
        return (level > player ? level - player : player - level) <= reach;
    }

    // The first of `classes`, in their order, that `claim(classId, reach)` finds a character of: every class near the
    // player's level before any class farther. Its index, or -1. Where the bots are levelled, one pass over the classes.
    template <typename Claim>
    int ClaimNearestClass(std::vector<std::uint8_t> const& classes, bool keepsOwnLevel, Claim&& claim)
    {
        for (std::uint32_t const reach : RESERVE_REACH)
        {
            for (std::size_t i = 0; i < classes.size(); ++i)
                if (claim(classes[i], reach))
                    return static_cast<int>(i);
            if (!keepsOwnLevel)
                break;
        }
        return -1;
    }

    // "this is a self-found realm and no reserve bot is between level 18 and 23".
    inline std::string NoSelfFoundBotInBand(std::uint32_t lo, std::uint32_t hi)
    {
        return "this is a self-found realm and no reserve bot is between level " + std::to_string(lo) + " and " +
               std::to_string(hi);
    }

    // "no group proposal in 120 s".
    inline std::string NoProposalIn(std::uint32_t seconds)
    {
        return "no group proposal in " + std::to_string(seconds) + " s";
    }

    // Role token -> the single role bit. kRoleNone for an unknown token.
    std::uint8_t MaskForRole(char const* role);

    // Which death-knight rule applies to a fill for `expansion` content at
    // `level` — the same two-part gate DcTestRunJob applies to a test comp,
    // which this deliberately mirrors: a death knight is a Wrath class whose
    // kit starts at 55, so a classic or TBC dungeon never draws one however
    // high the party is levelled. Exposed for the status command and pinned by
    // a test; DcTestComp and DcTestDungeonRegistry own the constants.
    inline DcTestComp::Roster RosterFor(std::uint32_t level, std::uint32_t expansion)
    {
        return expansion >= DcTestDungeonRegistry::kExpansionWrath &&
                       level >= DcTestComp::kDeathKnightMinLevel
                   ? DcTestComp::Roster::WithDeathKnights
                   : DcTestComp::Roster::NoDeathKnights;
    }
}

#endif  // _PLAYERBOT_DCDUNGEONQUEUEFILLPLANNER_H
