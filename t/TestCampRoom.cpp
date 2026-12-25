/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "gtest/gtest.h"

#include "Ai/Dungeon/DungeonClear/Data/CampRoomRegistry.h"
#include "Ai/Dungeon/DungeonClear/DcPullContext.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPullDecision.h"

// The Blood Steward of Kirtonos' hall (Scholomance, map 289), off its spawns.
TEST(CampRoomTest, TheStewardsHallIsHeld)
{
    EXPECT_TRUE(CampRoomRegistry::Holds(289, 161.4f, 45.2f, 115.8f));    // foot of the stairs
    EXPECT_TRUE(CampRoomRegistry::Holds(289, 170.6f, 25.1f, 115.8f));
    EXPECT_TRUE(CampRoomRegistry::Holds(289, 164.9f, -1.1f, 115.8f));    // the Steward
    EXPECT_TRUE(CampRoomRegistry::Holds(289, 223.0f, 0.0f, 115.7f));     // the end of his round
    EXPECT_TRUE(CampRoomRegistry::Holds(289, 201.1f, 60.3f, 115.8f));    // under the landing
    EXPECT_TRUE(CampRoomRegistry::Holds(289, 184.2f, -18.9f, 115.8f));
    EXPECT_TRUE(CampRoomRegistry::Holds(289, 240.8f, 52.0f, 115.8f));
}

TEST(CampRoomTest, TheFloorsAroundItAreNot)
{
    EXPECT_FALSE(CampRoomRegistry::Holds(289, 198.0f, 64.0f, 128.5f));   // landing above
    EXPECT_FALSE(CampRoomRegistry::Holds(289, 200.0f, 54.0f, 128.9f));
    EXPECT_FALSE(CampRoomRegistry::Holds(289, 181.6f, 45.3f, 121.3f));   // up the stairs
    EXPECT_FALSE(CampRoomRegistry::Holds(289, 240.8f, 75.5f, 110.1f));   // the next room
    EXPECT_FALSE(CampRoomRegistry::Holds(289, 198.0f, 80.0f, 104.3f));   // floors below
    EXPECT_FALSE(CampRoomRegistry::Holds(289, 235.0f, 5.0f, 84.9f));
    EXPECT_FALSE(CampRoomRegistry::Holds(229, 204.1f, -0.1f, 115.7f));   // another dungeon
}

TEST(CampRoomTest, LettingGoOfTheHoldForgetsTheRoom)
{
    DcPullContext pull;
    pull.crowdPull = pull.roomCampFight = pull.campRoom = true;
    pull.DropCrowdHold();
    EXPECT_FALSE(pull.campRoom);
    EXPECT_FALSE(pull.AnchoredCampFight());
}

// A slowed tank gets the time its walk needs, bounded.
TEST(CampRoomTest, ASlowedTankHasMoreTimeToComeBack)
{
    EXPECT_EQ(DcPullDecision::RoomLegBudgetMs(10.0f, 7.0f), 10000u);
    EXPECT_NEAR(DcPullDecision::RoomLegBudgetMs(42.0f, 7.0f), 14000u, 1);
    EXPECT_NEAR(DcPullDecision::RoomLegBudgetMs(42.0f, 4.2f), 20000u, 1);
    EXPECT_EQ(DcPullDecision::RoomLegBudgetMs(55.0f, 0.0f), 40000u);
}

// The healer comes to meet the tank for the whole way out of such a room, released or
// not, and only then.
TEST(CampRoomTest, TheHealerMeetsTheTankOnItsWayOut)
{
    DcPullContext pull;
    pull.campRoom = true;
    pull.phase = DcPullPhase::Forming;
    EXPECT_FALSE(pull.RoomDrag());
    pull.phase = DcPullPhase::Returning;
    EXPECT_TRUE(pull.RoomDrag());
    pull.partyReleased = true;
    EXPECT_TRUE(pull.RoomDrag());
    pull.phase = DcPullPhase::Engage;
    EXPECT_FALSE(pull.RoomDrag());
    pull.phase = DcPullPhase::Returning;
    pull.campRoom = false;
    EXPECT_FALSE(pull.RoomDrag());
}

// Released while the tank is still on its way, the party fights at the camp, in this
// kind of room only.
TEST(CampRoomTest, AReleasedPartyFightsAtTheCamp)
{
    DcPullContext pull;
    pull.phase = DcPullPhase::Returning;
    pull.crowdPull = pull.roomCampFight = pull.campRoom = true;
    EXPECT_FALSE(pull.CampFightOn());
    pull.partyReleased = true;
    EXPECT_TRUE(pull.CampFightOn());
    pull.campRoom = false;
    EXPECT_FALSE(pull.CampFightOn());
    pull.phase = DcPullPhase::Engage;
    EXPECT_TRUE(pull.CampFightOn());
}
