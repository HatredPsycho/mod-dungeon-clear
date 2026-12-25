/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "gtest/gtest.h"

#include "Ai/Dungeon/DungeonClear/Data/CampRoomRegistry.h"
#include "Ai/Dungeon/DungeonClear/DcPullContext.h"

// The Blood Steward of Kirtonos' hall (Scholomance, map 289), off its spawns.
TEST(CampRoomTest, TheStewardsHallIsHeld)
{
    EXPECT_TRUE(CampRoomRegistry::Holds(289, 161.4f, 45.2f, 115.8f));    // foot of the stairs
    EXPECT_TRUE(CampRoomRegistry::Holds(289, 170.6f, 25.1f, 115.8f));
    EXPECT_TRUE(CampRoomRegistry::Holds(289, 204.1f, -0.1f, 115.7f));    // the Steward
    EXPECT_TRUE(CampRoomRegistry::Holds(289, 184.2f, -18.9f, 115.8f));
    EXPECT_TRUE(CampRoomRegistry::Holds(289, 240.8f, 52.0f, 115.8f));
}

TEST(CampRoomTest, TheFloorsAroundItAreNot)
{
    EXPECT_FALSE(CampRoomRegistry::Holds(289, 198.0f, 64.0f, 128.5f));   // landing above
    EXPECT_FALSE(CampRoomRegistry::Holds(289, 200.0f, 54.0f, 128.9f));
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
