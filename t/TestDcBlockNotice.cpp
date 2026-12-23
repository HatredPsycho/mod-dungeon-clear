/*
 * mod-dungeon-clear — TestDcBlockNotice.cpp
 */

#include "Ai/Dungeon/DungeonClear/Util/DcBlockNotice.h"

#include "gtest/gtest.h"

#include <vector>

using namespace DcBlockNotice;

namespace
{
    // One sample every 400 ms (the status tick), from `from` to `to`.
    std::vector<Say> Run(Clock& clock, std::uint32_t from, std::uint32_t to, bool blocked, std::uint32_t what,
                         std::uint32_t moveOnMs)
    {
        std::vector<Say> said;
        for (std::uint32_t now = from; now != to; now += 400)
            if (Say const say = Observe(clock, {blocked, what, moveOnMs, now}); say != Say::Nothing)
                said.push_back(say);
        return said;
    }
}

TEST(DcBlockNotice, WarnsThenMovesOn)
{
    Clock clock;
    EXPECT_EQ(Run(clock, 1000, 61800, true, 639, 60000), (std::vector<Say>{Say::WarnMoveOn, Say::MoveOn}));
    EXPECT_FALSE(clock.running);
}

TEST(DcBlockNotice, OnlyRemindsWhenThePlayerMustAct)
{
    Clock clock;
    EXPECT_EQ(Run(clock, 1000, 181400, true, 639, 0), (std::vector<Say>{Say::Remind, Say::Remind, Say::Remind}));
}

TEST(DcBlockNotice, AShortGapIsTheSameBlock)
{
    Clock clock;
    EXPECT_EQ(Run(clock, 1000, 41000, true, 639, 60000), (std::vector<Say>{Say::WarnMoveOn}));
    EXPECT_TRUE(Run(clock, 41000, 46600, false, 639, 60000).empty());
    EXPECT_EQ(Run(clock, 46600, 62200, true, 639, 60000), (std::vector<Say>{Say::MoveOn}));
}

TEST(DcBlockNotice, ProgressStartsTheDelayAgain)
{
    Clock clock;
    Run(clock, 1000, 41000, true, 639, 60000);
    Run(clock, 41000, 61000, false, 639, 60000);
    EXPECT_FALSE(clock.running);
    EXPECT_TRUE(Run(clock, 61000, 81000, true, 639, 60000).empty());
}

TEST(DcBlockNotice, AnotherBossStartsTheDelayAgain)
{
    Clock clock;
    Run(clock, 1000, 41000, true, 639, 60000);
    EXPECT_TRUE(Run(clock, 41000, 61000, true, 646, 60000).empty());
}

TEST(DcBlockNotice, SurvivesTheClockWrap)
{
    Clock clock;
    std::uint32_t const from = 0u - 30000u;
    EXPECT_EQ(Run(clock, from, from + 60800, true, 639, 60000), (std::vector<Say>{Say::WarnMoveOn, Say::MoveOn}));
}
