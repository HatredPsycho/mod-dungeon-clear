/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "gtest/gtest.h"

#include <cmath>
#include <vector>

#include "Ai/Dungeon/DungeonClear/Util/DcPatrolForecast.h"

using namespace DcPatrolForecast;

namespace
{
    // Within 10 yards of the origin.
    bool AtOrigin(Point const& p) { return std::hypot(p.x, p.y) <= 10.0f; }
}

TEST(DcPatrolForecast, SeesThePatrolThatWalksIn)
{
    // 50 yards away at 2.5 a second: 10 yards off after 16 seconds.
    std::vector<Node> const nodes = {{{0.0f, 0.0f, 0.0f}, 2.5f, 0}, {{50.0f, 0.0f, 0.0f}, 2.5f, 0}};
    EXPECT_EQ(ArrivesIn({50.0f, 0.0f, 0.0f}, nodes, 0, 20000, AtOrigin), 16000u);
    EXPECT_EQ(ArrivesIn({50.0f, 0.0f, 0.0f}, nodes, 0, 15000, AtOrigin), 0u);
}

TEST(DcPatrolForecast, LeavesTheOneThatWalksAwayAlone)
{
    std::vector<Node> const nodes = {{{0.0f, 0.0f, 0.0f}, 2.5f, 0}, {{100.0f, 0.0f, 0.0f}, 2.5f, 0}};
    EXPECT_EQ(ArrivesIn({50.0f, 0.0f, 0.0f}, nodes, 1, 20000, AtOrigin), 0u);
}

TEST(DcPatrolForecast, CountsTheTurnAndTheHalt)
{
    // Out to 60, five seconds there, and back: 4 + 5 + 20 seconds.
    std::vector<Node> const nodes = {{{0.0f, 0.0f, 0.0f}, 2.5f, 0}, {{60.0f, 0.0f, 0.0f}, 2.5f, 5000}};
    EXPECT_EQ(ArrivesIn({50.0f, 0.0f, 0.0f}, nodes, 1, 40000, AtOrigin), 29000u);
}

TEST(DcPatrolForecast, DoesNotLoopOnNodesOnTopOfEachOther)
{
    std::vector<Node> const nodes = {{{50.0f, 0.0f, 0.0f}, 2.5f, 0}, {{50.0f, 0.0f, 0.0f}, 2.5f, 0}};
    EXPECT_EQ(ArrivesIn({50.0f, 0.0f, 0.0f}, nodes, 0, 20000, AtOrigin), 0u);
    EXPECT_EQ(ArrivesIn({50.0f, 0.0f, 0.0f}, {}, 0, 20000, AtOrigin), 0u);
    EXPECT_EQ(ArrivesIn({50.0f, 0.0f, 0.0f}, {{{0.0f, 0.0f, 0.0f}, 0.0f, 0}}, 0, 20000, AtOrigin), 0u);
}

TEST(DcPatrolForecast, HoldsOnceAPack)
{
    EXPECT_TRUE(Holds(true, 0, 1000, 20000));
    EXPECT_TRUE(Holds(true, 1000, 28000, 20000));
    EXPECT_FALSE(Holds(true, 1000, 29000, 20000));
    EXPECT_FALSE(Holds(false, 0, 1000, 20000));
}
