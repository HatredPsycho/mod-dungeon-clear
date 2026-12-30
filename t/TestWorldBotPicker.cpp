/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "gtest/gtest.h"

#include "DungeonQueueFill/DcWorldBotPicker.h"
#include "TestRun/DcTestComp.h"

#include <set>

using namespace DcWorldBotPicker;

namespace
{
    constexpr std::uint32_t kGuild = 7;
    constexpr std::uint32_t kPrefer = 9;
    constexpr std::uint32_t kOther = 11;

    Candidate Bot(std::uint64_t guid, std::uint32_t guild, std::uint8_t role, std::uint32_t level = 60,
                  std::uint8_t classId = 1)
    {
        Candidate c;
        c.guid = guid;
        c.guildId = guild;
        c.level = level;
        c.classId = classId;
        c.roleMask = role;
        c.sameFaction = true;
        return c;
    }

    Want Wanting(Mode mode)
    {
        Want w;
        w.mode = mode;
        w.playerGuildId = kGuild;
        w.preferGuildId = kPrefer;
        w.minLevel = 55;
        w.maxLevel = 60;
        w.playerLevel = 60;
        return w;
    }

    std::vector<std::uint8_t> const kParty = {kRoleTank, kRoleHealer, kRoleDamage, kRoleDamage, kRoleDamage};
}

TEST(DcWorldBotPicker, ModeFromTheConfValue)
{
    EXPECT_EQ(ModeFrom(0), Mode::Off);
    EXPECT_EQ(ModeFrom(1), Mode::Guild);
    EXPECT_EQ(ModeFrom(2), Mode::Any);
    EXPECT_EQ(ModeFrom(3), Mode::Off);
}

TEST(DcWorldBotPicker, EachStateThatHoldsABotRejectsIt)
{
    Want const w = Wanting(Mode::Any);
    EXPECT_EQ(Check(Bot(1, kGuild, kRoleTank), w), Reject::None);

    auto with = [&](auto set) { Candidate c = Bot(1, kGuild, kRoleTank); set(c); return Check(c, w); };
    EXPECT_EQ(with([](Candidate& c) { c.sameFaction = false; }), Reject::Faction);
    EXPECT_EQ(with([](Candidate& c) { c.level = 54; }), Reject::Level);
    EXPECT_EQ(with([](Candidate& c) { c.level = 61; }), Reject::Level);
    EXPECT_EQ(with([](Candidate& c) { c.inGroup = true; }), Reject::Group);
    EXPECT_EQ(with([](Candidate& c) { c.inInstance = true; }), Reject::Instance);
    EXPECT_EQ(with([](Candidate& c) { c.inCombat = true; }), Reject::Combat);
    EXPECT_EQ(with([](Candidate& c) { c.dead = true; }), Reject::Dead);
    EXPECT_EQ(with([](Candidate& c) { c.queued = true; }), Reject::Queued);
    EXPECT_EQ(with([](Candidate& c) { c.hasHumanMaster = true; }), Reject::Master);
    EXPECT_EQ(with([](Candidate& c) { c.busy = true; }), Reject::Busy);
    EXPECT_EQ(with([](Candidate& c) { c.coolingDown = true; }), Reject::Cooldown);
    EXPECT_EQ(with([](Candidate& c) { c.held = true; }), Reject::Held);

    // The band's own ends are inside it.
    EXPECT_EQ(with([](Candidate& c) { c.level = 55; }), Reject::None);
    EXPECT_EQ(with([](Candidate& c) { c.level = 60; }), Reject::None);
}

TEST(DcWorldBotPicker, GuildModeTakesOnlyThePlayersAndThePreferredGuild)
{
    Want const w = Wanting(Mode::Guild);
    EXPECT_EQ(Check(Bot(1, kGuild, kRoleTank), w), Reject::None);
    EXPECT_EQ(Check(Bot(2, kPrefer, kRoleTank), w), Reject::None);
    EXPECT_EQ(Check(Bot(3, kOther, kRoleTank), w), Reject::Guild);
    EXPECT_EQ(Check(Bot(4, 0, kRoleTank), w), Reject::Guild);
    EXPECT_EQ(Check(Bot(3, kOther, kRoleTank), Wanting(Mode::Any)), Reject::None);

    // A guildless player has no guild of their own to match: guild id 0 never counts.
    Want guildless = w;
    guildless.playerGuildId = 0;
    EXPECT_EQ(Check(Bot(4, 0, kRoleTank), guildless), Reject::Guild);
}

TEST(DcWorldBotPicker, TierPutsThePlayersGuildFirst)
{
    Want const w = Wanting(Mode::Any);
    EXPECT_EQ(Tier(Bot(1, kGuild, kRoleTank), w), 0);
    EXPECT_EQ(Tier(Bot(2, kPrefer, kRoleTank), w), 1);
    EXPECT_EQ(Tier(Bot(3, kOther, kRoleTank), w), 2);

    Want same = w;
    same.preferGuildId = kGuild;
    EXPECT_EQ(Tier(Bot(1, kGuild, kRoleTank), same), 0);
}

TEST(DcWorldBotPicker, ArenaTeamsAreTheLastResort)
{
    Want w = Wanting(Mode::Any);
    Candidate c = Bot(1, kGuild, kRoleTank);
    c.keptForArena = true;
    EXPECT_EQ(Check(c, w), Reject::Arena);
    EXPECT_EQ(PickForSlots({kRoleTank}, {c}, w, 1)[0], -1);

    w.lastResort = true;
    EXPECT_EQ(Check(c, w), Reject::None);
    EXPECT_EQ(PickForSlots({kRoleTank}, {c}, w, 1)[0], 0);
    // A place that is not asked for (no role) stays empty.
    EXPECT_EQ(PickForSlots({0}, {c}, w, 1)[0], -1);

    // Another reason still stands.
    c.busy = true;
    EXPECT_EQ(Check(c, w), Reject::Busy);
}

TEST(DcWorldBotPicker, OffPicksNothing)
{
    std::vector<Candidate> const bots = {Bot(1, kGuild, kRoleTank), Bot(2, kGuild, kRoleHealer)};
    for (int pick : PickForSlots(kParty, bots, Wanting(Mode::Off), 1))
        EXPECT_EQ(pick, -1);
}

TEST(DcWorldBotPicker, FillsEachRoleFromTheGuildAndLeavesTheRestToTheReserve)
{
    std::vector<Candidate> const bots = {
        Bot(1, kGuild, kRoleDamage),
        Bot(2, kGuild, kRoleTank),
        Bot(3, kGuild, kRoleDamage),
    };
    std::vector<int> const picks = PickForSlots(kParty, bots, Wanting(Mode::Guild), 1);
    ASSERT_EQ(picks.size(), kParty.size());
    EXPECT_EQ(picks[0], 1);   // the tank
    EXPECT_EQ(picks[1], -1);  // no healer in the guild: the reserve
    std::set<int> const dps = {picks[2], picks[3]};
    EXPECT_EQ(dps, (std::set<int>{0, 2}));
    EXPECT_EQ(picks[4], -1);  // two damage dealers only
}

TEST(DcWorldBotPicker, PlayersGuildBeforePreferredGuildBeforeAnyone)
{
    std::vector<Candidate> const bots = {
        Bot(1, kOther, kRoleHealer),
        Bot(2, kPrefer, kRoleHealer),
        Bot(3, kGuild, kRoleHealer),
    };
    std::vector<std::uint8_t> const healerOnly = {kRoleHealer};
    EXPECT_EQ(PickForSlots(healerOnly, bots, Wanting(Mode::Any), 1)[0], 2);

    std::vector<Candidate> const noGuild = {Bot(1, kOther, kRoleHealer), Bot(2, kPrefer, kRoleHealer)};
    EXPECT_EQ(PickForSlots(healerOnly, noGuild, Wanting(Mode::Any), 1)[0], 1);

    std::vector<Candidate> const strangers = {Bot(1, kOther, kRoleHealer)};
    EXPECT_EQ(PickForSlots(healerOnly, strangers, Wanting(Mode::Any), 1)[0], 0);
    EXPECT_EQ(PickForSlots(healerOnly, strangers, Wanting(Mode::Guild), 1)[0], -1);
}

TEST(DcWorldBotPicker, WithinATierTheLevelNearestThePlayerWins)
{
    std::vector<Candidate> const bots = {
        Bot(1, kGuild, kRoleDamage, 55),
        Bot(2, kGuild, kRoleDamage, 59),
        Bot(3, kGuild, kRoleDamage, 57),
    };
    std::vector<std::uint8_t> const oneDps = {kRoleDamage};
    for (std::uint32_t seed = 1; seed <= 20; ++seed)
        EXPECT_EQ(PickForSlots(oneDps, bots, Wanting(Mode::Guild), seed)[0], 1);
}

TEST(DcWorldBotPicker, AHeldOrUnfitBotIsPassedOverForTheNext)
{
    std::vector<Candidate> bots = {
        Bot(1, kGuild, kRoleTank),
        Bot(2, kGuild, kRoleTank, 58),
    };
    bots[0].inCombat = true;
    std::vector<std::uint8_t> const tankOnly = {kRoleTank};
    EXPECT_EQ(PickForSlots(tankOnly, bots, Wanting(Mode::Guild), 1)[0], 1);

    bots[1].busy = true;
    EXPECT_EQ(PickForSlots(tankOnly, bots, Wanting(Mode::Guild), 1)[0], -1);
}

TEST(DcWorldBotPicker, ABotIsPickedOnceEvenWhenItFitsSeveralSlots)
{
    std::vector<Candidate> const bots = {Bot(1, kGuild, kRoleDamage)};
    std::vector<int> const picks = PickForSlots(kParty, bots, Wanting(Mode::Guild), 1);
    int taken = 0;
    for (int pick : picks)
        taken += pick == 0 ? 1 : 0;
    EXPECT_EQ(taken, 1);
}

TEST(DcWorldBotPicker, ABarredTankClassNeverTakesTheTankSeat)
{
    std::vector<Candidate> const bots = {Bot(1, kGuild, kRoleTank, 60, 6)};
    std::vector<std::uint8_t> const tankOnly = {kRoleTank};

    DcTestComp::SetNoTankClasses("6");
    EXPECT_FALSE(PlaysRole(bots[0], kRoleTank));
    EXPECT_EQ(PickForSlots(tankOnly, bots, Wanting(Mode::Guild), 1)[0], -1);

    DcTestComp::SetNoTankClasses("");
    EXPECT_TRUE(PlaysRole(bots[0], kRoleTank));
    EXPECT_EQ(PickForSlots(tankOnly, bots, Wanting(Mode::Guild), 1)[0], 0);
}

TEST(DcWorldBotPicker, ABotOfUnknownRoleIsNeverPicked)
{
    std::vector<Candidate> const bots = {Bot(1, kGuild, 0)};
    for (int pick : PickForSlots(kParty, bots, Wanting(Mode::Any), 1))
        EXPECT_EQ(pick, -1);
}

TEST(DcWorldBotPicker, TheSeedBreaksTiesAndReplays)
{
    std::vector<Candidate> bots;
    for (std::uint64_t g = 1; g <= 8; ++g)
        bots.push_back(Bot(g, kGuild, kRoleDamage));
    std::vector<std::uint8_t> const oneDps = {kRoleDamage};

    std::set<int> seen;
    for (std::uint32_t seed = 1; seed <= 64; ++seed)
    {
        int const pick = PickForSlots(oneDps, bots, Wanting(Mode::Guild), seed)[0];
        EXPECT_EQ(pick, PickForSlots(oneDps, bots, Wanting(Mode::Guild), seed)[0]);
        seen.insert(pick);
    }
    EXPECT_GT(seen.size(), 1u);  // not always the same bot of the guild
}

TEST(DcWorldBotPicker, TheJoinNoticeSaysTheBotComesAsItIs)
{
    EXPECT_EQ(JoinNotice("Thrall", true, "Horde"),
              "Thrall from your guild joins your group with their own level and gear.");
    EXPECT_EQ(JoinNotice("Jaina", false, "Kirin Tor"),
              "Jaina from <Kirin Tor> joins your group with their own level and gear.");
    EXPECT_EQ(JoinNotice("Rexxar", false, ""), "Rexxar joins your group with their own level and gear.");
}
