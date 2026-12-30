/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "gtest/gtest.h"

#include <string>

#include "Ai/Dungeon/DungeonClear/Util/DcRealRunLog.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRunSteps.h"

namespace
{
    constexpr std::uint32_t ANGERFORGE = 9033;
    constexpr std::uint32_t TOMB = 0x4F000006;  // an objective the server has a number for
    constexpr std::uint32_t EMPEROR = 9019;
    constexpr std::uint32_t EVENT = 0x7F000001;  // not on the list

    char const* Stopped(DcRunSteps const& steps)
    {
        return DcRealRunLog::ResultFor(false, false, steps.Count(), steps.Total());
    }
}

// Blackrock Depths, Upper City: the Tomb of the Seven was counted with the server's
// number and with the objective, and a run stopped before the Emperor read "clear".
TEST(DcRunStepsTest, AStepToldTwiceCountsOnce)
{
    DcRunSteps steps;
    for (std::uint32_t entry : {ANGERFORGE, TOMB, EMPEROR})
        steps.Learn(entry);

    steps.Done(ANGERFORGE);
    steps.Done(TOMB);   // the server's number
    steps.Done(TOMB);   // the objective
    steps.Done(EVENT);  // an event the list does not hold
    EXPECT_EQ(steps.Count(), 2u);
    EXPECT_EQ(steps.Total(), 3u);
    EXPECT_STREQ(Stopped(steps), "aborted");

    steps.Done(EMPEROR);
    EXPECT_EQ(steps.Count(), 3u);
    EXPECT_STREQ(Stopped(steps), "clear");
}

// A run started again halfway: what was dead before it is not its own.
TEST(DcRunStepsTest, WhatWasDoneBeforeTheRunIsNotItsOwn)
{
    DcRunSteps steps;
    steps.Learn(ANGERFORGE, true);
    steps.Learn(EMPEROR);
    steps.Done(ANGERFORGE);
    EXPECT_EQ(steps.Count(), 0u);
    EXPECT_EQ(steps.Total(), 2u);
}

// The Detention Block hands over to the Upper City: its list joins the total.
TEST(DcRunStepsTest, TheNextWingJoinsTheTotal)
{
    DcRunSteps steps;
    steps.Learn(9018);
    steps.Done(9018);
    EXPECT_STREQ(Stopped(steps), "clear");

    steps.Learn(9018, true);  // the same list again changes nothing
    steps.Learn(ANGERFORGE);
    steps.Learn(EMPEROR);
    steps.Done(ANGERFORGE);
    EXPECT_EQ(steps.Count(), 2u);
    EXPECT_EQ(steps.Total(), 3u);
    EXPECT_STREQ(Stopped(steps), "aborted");
}
