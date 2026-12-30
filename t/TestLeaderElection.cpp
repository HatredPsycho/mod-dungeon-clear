/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "gtest/gtest.h"

#include <string>
#include <vector>

#include "Ai/Dungeon/DungeonClear/Util/DcLeaderElection.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPlayerLedDecision.h"

namespace
{
    struct Bot
    {
        std::string name;
        DcLeaderElection::Tank tank;
        bool alive = true;
    };

    // A group whose first tank has started the run. The living tanks are elected again each time, as in the game.
    struct Party
    {
        std::vector<Bot> bots;
        bool raid = true;

        Bot const* Leader() const
        {
            std::vector<DcLeaderElection::Tank> tanks;
            std::vector<Bot const*> who;
            for (Bot const& bot : bots)
                if (bot.alive)
                {
                    tanks.push_back(bot.tank);
                    who.push_back(&bot);
                }
            int const i = DcLeaderElection::Pick(tanks, raid);
            return i < 0 ? nullptr : who[i];
        }

        // What `dc on` does for the tank `who`: the dead ones count.
        void Start(std::size_t who)
        {
            std::vector<DcLeaderElection::Tank> tanks;
            for (Bot const& bot : bots)
                tanks.push_back(bot.tank);
            for (int const i : DcLeaderElection::RunsToEnd(tanks, bots[who].tank.guid))
                bots[i].tank.ownsRun = false;
            bots[who].tank.ownsRun = true;
        }

        // What DcLeaderSignal::HandOverRuns does for a Main Tank named on the way.
        bool HandOver(bool busy)
        {
            std::vector<DcLeaderElection::Tank> tanks;
            std::vector<Bot*> who;
            for (Bot& bot : bots)
                if (bot.alive)
                {
                    tanks.push_back(bot.tank);
                    who.push_back(&bot);
                }
            int const to = DcLeaderElection::HandOverTo(tanks, raid, busy);
            for (int i = 0; to >= 0 && i < static_cast<int>(who.size()); ++i)
                who[i]->tank.ownsRun = i == to;
            return to >= 0;
        }

        // The first bot leaves the group, then HandOverRuns looks at its run.
        Bot Leave()
        {
            Bot owner = bots.front();
            bots.erase(bots.begin());
            std::uint64_t const group = 7;
            int const heir = bots.empty() ? -1 : 0;
            DcLeaderElection::Left const left = DcLeaderElection::OwnerLeft(group, 0, heir >= 0);
            if (left == DcLeaderElection::Left::HandOver)
                bots[heir].tank.ownsRun = true;
            if (left != DcLeaderElection::Left::No)
                owner.tank.ownsRun = false;
            return owner;
        }

        std::string LeaderName() const { return Leader() ? Leader()->name : ""; }

        // What DcPlayerLed::PartyTankFor answers the other bots: with no party tank they no longer follow the clear.
        bool FollowsTheClear() const
        {
            Bot const* leader = Leader();
            return DcPlayerLedDecision::ChoosePartyTank(leader && leader->tank.ownsRun, false) ==
                   DcPlayerLedDecision::PartyTankSource::RunLeader;
        }
    };

    Party TwoTanks(bool raid)
    {
        return {{{"first", {20, true, false, 200}}, {"second", {10, false, false, 190}}}, raid};
    }
}

TEST(DcLeaderElectionTest, RaidLootDoesNotChangeTheLeader)
{
    Party raid = TwoTanks(true);
    ASSERT_EQ(raid.LeaderName(), "first");
    ASSERT_TRUE(raid.FollowsTheClear());

    raid.bots[1].tank.gearScore = 210;  // the second tank puts on what the boss dropped
    EXPECT_EQ(raid.LeaderName(), "first");
    EXPECT_TRUE(raid.FollowsTheClear());
}

TEST(DcLeaderElectionTest, RaidBetterGearedTankRaisedDoesNotTakeTheLead)
{
    Party raid = TwoTanks(true);
    raid.bots[1].tank.gearScore = 210;
    raid.bots[1].alive = false;  // the run started without it
    ASSERT_EQ(raid.LeaderName(), "first");

    raid.bots[1].alive = true;
    EXPECT_EQ(raid.LeaderName(), "first");
    EXPECT_TRUE(raid.FollowsTheClear());
}

TEST(DcLeaderElectionTest, TheOwnerLeadsAgainOnceRaised)
{
    for (bool const isRaid : {true, false})
    {
        Party party = TwoTanks(isRaid);
        party.bots[0].alive = false;
        EXPECT_EQ(party.LeaderName(), "second");
        EXPECT_FALSE(party.FollowsTheClear());  // until the owner is raised: DcRezRecovery's part

        party.bots[1].tank.gearScore = 210;
        party.bots[0].alive = true;
        EXPECT_EQ(party.LeaderName(), "first") << "raid " << isRaid;
        EXPECT_TRUE(party.FollowsTheClear());
    }
}

TEST(DcLeaderElectionTest, OneRunPerGroupWhenAnotherTankStartsOne)
{
    for (bool const isRaid : {true, false})
    {
        Party party = TwoTanks(isRaid);
        party.bots[0].alive = false;
        party.Start(1);  // `dc on` with the first tank dead
        ASSERT_EQ(party.LeaderName(), "second");

        party.bots[0].alive = true;  // better geared than the second
        EXPECT_EQ(party.LeaderName(), "second") << "raid " << isRaid;
        EXPECT_FALSE(party.bots[0].tank.ownsRun);
        party.bots[0].tank.guid = 1;  // nor by its guid
        EXPECT_EQ(party.LeaderName(), "second") << "raid " << isRaid;
    }
}

// The first tank, dead, is the Main Tank or not; the second starts a run. One run at any time, whoever leads.
TEST(DcLeaderElectionTest, OneRunPerGroupWithAMainTank)
{
    for (std::size_t const mainTank : {0u, 1u})
    {
        Party raid = TwoTanks(true);
        raid.bots[mainTank].tank.mainTank = true;
        raid.bots[0].alive = false;
        raid.Start(1);
        raid.bots[0].alive = true;
        for (bool const busy : {true, false, false})
        {
            raid.HandOver(busy);
            EXPECT_NE(raid.bots[0].tank.ownsRun, raid.bots[1].tank.ownsRun);
            EXPECT_TRUE(raid.FollowsTheClear());
        }
        EXPECT_EQ(raid.LeaderName(), raid.bots[mainTank].name);
    }
}

TEST(DcLeaderElectionTest, TheRunStaysWithTheGroupItsTankLeaves)
{
    for (bool const isRaid : {true, false})
    {
        Party party = TwoTanks(isRaid);
        Bot const gone = party.Leave();
        EXPECT_FALSE(gone.tank.ownsRun);
        EXPECT_EQ(party.LeaderName(), "second");
        EXPECT_TRUE(party.FollowsTheClear()) << "raid " << isRaid;

        EXPECT_FALSE(party.Leave().tank.ownsRun) << "nobody to go on: it ends, it does not go along";
    }
    using DcLeaderElection::Left;
    EXPECT_EQ(DcLeaderElection::OwnerLeft(7, 7, true), Left::No);
    EXPECT_EQ(DcLeaderElection::OwnerLeft(0, 7, true), Left::No) << "a run started alone";
    EXPECT_EQ(DcLeaderElection::OwnerLeft(7, 9, false), Left::End);
}

TEST(DcLeaderElectionTest, ARunEndsInAnotherInstance)
{
    EXPECT_TRUE(DcLeaderElection::LeftInstance(100, 101));
    EXPECT_FALSE(DcLeaderElection::LeftInstance(100, 100));
    EXPECT_FALSE(DcLeaderElection::LeftInstance(100, 0)) << "on the way";
    EXPECT_FALSE(DcLeaderElection::LeftInstance(0, 101)) << "no run";
}

TEST(DcLeaderElectionTest, TheMainTankOfTheRaidStartsTheRun)
{
    Party raid = TwoTanks(true);
    raid.bots[0].tank.ownsRun = false;
    raid.bots[1].tank.mainTank = true;
    EXPECT_EQ(raid.LeaderName(), "second");
}

// Named during the run: the bots follow the owner through the fight, then the Main Tank.
TEST(DcLeaderElectionTest, TheRunGoesOverToAMainTankNamedOnTheWay)
{
    Party raid = TwoTanks(true);
    raid.bots[1].tank.mainTank = true;

    EXPECT_FALSE(raid.HandOver(/*busy*/ true));
    EXPECT_EQ(raid.LeaderName(), "first");
    EXPECT_TRUE(raid.FollowsTheClear());

    EXPECT_TRUE(raid.HandOver(/*busy*/ false));
    EXPECT_EQ(raid.LeaderName(), "second");
    EXPECT_TRUE(raid.FollowsTheClear());
    EXPECT_FALSE(raid.HandOver(false)) << "once";
}

TEST(DcLeaderElectionTest, TheRunStaysWithoutALivingMainTankOrInAParty)
{
    Party raid = TwoTanks(true);
    EXPECT_FALSE(raid.HandOver(false));
    raid.bots[1].tank.mainTank = true;
    raid.bots[1].alive = false;
    EXPECT_FALSE(raid.HandOver(false));

    Party party = TwoTanks(false);
    party.bots[1].tank.mainTank = true;
    EXPECT_FALSE(party.HandOver(false));
}

TEST(DcLeaderElectionTest, WithoutARunTheRaidTakesTheBestGeared)
{
    Party raid = TwoTanks(true);
    raid.bots[0].tank.ownsRun = false;
    EXPECT_EQ(raid.LeaderName(), "first");
    raid.bots[1].tank.gearScore = 200;  // a tie: the lowest guid
    EXPECT_EQ(raid.LeaderName(), "second");
}

TEST(DcLeaderElectionTest, ThePartyKeepsItsRules)
{
    Party party = TwoTanks(false);
    party.bots[1].tank.gearScore = 900;
    EXPECT_EQ(party.LeaderName(), "first");
    party.bots[0].tank.ownsRun = false;
    EXPECT_EQ(party.LeaderName(), "second");
    party.bots.clear();
    EXPECT_EQ(party.Leader(), nullptr);
}
