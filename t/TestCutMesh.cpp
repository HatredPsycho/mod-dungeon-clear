/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "gtest/gtest.h"

#include "Ai/Dungeon/DungeonClear/Util/DcCutMesh.h"

#include <vector>

namespace
{
    // Scholomance: the main floor by Malicia, then Jandice's isolated room.
    Position const MAIN(100.8f, -0.3f, 85.4f);
    Position const ISLAND(236.0f, 94.4f, 95.8f);
}

TEST(DcCutMeshTest, ACutRouteHasToLast)
{
    EXPECT_FALSE(DcCutMesh::DueForReturn(0, 0, 100000));
    EXPECT_FALSE(DcCutMesh::DueForReturn(100000, 0, 100000 + DcCutMesh::HOLD_MS - 1));
    EXPECT_TRUE(DcCutMesh::DueForReturn(100000, 0, 100000 + DcCutMesh::HOLD_MS));
}

TEST(DcCutMeshTest, ReturnsAreSpacedOut)
{
    uint32_t const back = 200000;
    EXPECT_FALSE(DcCutMesh::DueForReturn(back + 1000, back, back + DcCutMesh::RETURN_GAP_MS - 1));
    EXPECT_TRUE(DcCutMesh::DueForReturn(back + 1000, back, back + DcCutMesh::RETURN_GAP_MS));
}

TEST(DcCutMeshTest, ARunningEventOwnsTheCrossing)
{
    EXPECT_FALSE(DcCutMesh::EventOwnsTheCrossing(0, 100000));
    EXPECT_TRUE(DcCutMesh::EventOwnsTheCrossing(99000, 100000));
    EXPECT_FALSE(DcCutMesh::EventOwnsTheCrossing(100000, 100000 + DcCutMesh::HOLD_MS));
}

TEST(DcCutMeshTest, AStampOnTheIslandDoesNotHideTheOneBefore)
{
    std::vector<Position> trail;
    DcCutMesh::Remember(trail, MAIN);
    DcCutMesh::Remember(trail, ISLAND);
    Position const* const to =
        DcCutMesh::NewestJoining(trail, [](Position const& p) { return p.GetPositionX() < 200.0f; });
    ASSERT_NE(to, nullptr);
    EXPECT_FLOAT_EQ(to->GetPositionX(), MAIN.GetPositionX());
}

TEST(DcCutMeshTest, NothingJoiningMeansNoReturn)
{
    std::vector<Position> trail;
    DcCutMesh::Remember(trail, MAIN);
    EXPECT_EQ(DcCutMesh::NewestJoining(trail, [](Position const&) { return false; }), nullptr);
    EXPECT_EQ(DcCutMesh::NewestJoining({}, [](Position const&) { return true; }), nullptr);
}

TEST(DcCutMeshTest, TheTrailMergesNeighboursAndStaysShort)
{
    std::vector<Position> trail;
    DcCutMesh::Remember(trail, Position(0.0f, 0.0f, 0.0f));
    DcCutMesh::Remember(trail, Position(5.0f, 0.0f, 0.0f));
    ASSERT_EQ(trail.size(), 1u);
    EXPECT_FLOAT_EQ(trail.back().GetPositionX(), 5.0f);
    for (int i = 1; i <= 10; ++i)
        DcCutMesh::Remember(trail, Position(5.0f + 20.0f * i, 0.0f, 0.0f));
    EXPECT_EQ(trail.size(), DcCutMesh::TRAIL_MAX);
    EXPECT_FLOAT_EQ(trail.back().GetPositionX(), 205.0f);
}
