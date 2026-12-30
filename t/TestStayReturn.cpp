/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "gtest/gtest.h"
#include "Ai/Dungeon/DungeonClear/Util/DcStayReturn.h"

#include <cstring>

using namespace DcStayReturn;

namespace
{
    constexpr float kFollowDistance = 1.5f;  // playerbots.conf FollowDistance
}

TEST(DcStayReturnTest, AHeldHealerIsNotWalkedToAStayPoint80YardsOff)
{
    // The player told the healer to stay somewhere earlier; it is now held at camp,
    // 80yd from that point. The stock return must not take it off camp.
    EXPECT_FALSE(ReturnAllowed(/*held*/ true, /*set*/ true, 80.0f, kFollowDistance));
}

TEST(DcStayReturnTest, ThePlayersStayOrderTakesEffectAgainWhenTheHoldEnds)
{
    // Same saved point, same 80yd, hold released: the player's order is back, and
    // nothing of it was cleared by the hold.
    EXPECT_TRUE(ReturnAllowed(/*held*/ false, /*set*/ true, 80.0f, kFollowDistance));
}

TEST(DcStayReturnTest, OutsideTheHoldItIsTheStockTrigger)
{
    // No saved point, or standing on it: nothing to return to, as in stock.
    EXPECT_FALSE(ReturnAllowed(false, false, 80.0f, kFollowDistance));
    EXPECT_FALSE(ReturnAllowed(false, true, 1.0f, kFollowDistance));
    // The multiplier keys on the stock action's own name.
    EXPECT_EQ(std::strcmp(kActionName, "return to stay position"), 0);
}
