/*
 * mod-dungeon-clear — TestDcBlockNotice.cpp
 */

#include "Ai/Dungeon/DungeonClear/Util/DcBlockNotice.h"

#include "gtest/gtest.h"

#include <string>
#include <vector>

using namespace DcBlockNotice;

namespace
{
    // One sample every 400 ms (the status tick), from `from` to `to`.
    std::vector<Say> Ticks(Clock& clock, std::uint32_t from, std::uint32_t to, bool blocked, std::uint32_t what,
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
    EXPECT_EQ(Ticks(clock, 1000, 61400, true, 639, 60000), (std::vector<Say>{Say::WarnMoveOn, Say::MoveOn}));
    EXPECT_FALSE(clock.running);
}

TEST(DcBlockNotice, OnlyRemindsWhenThePlayerMustAct)
{
    Clock clock;
    EXPECT_EQ(Ticks(clock, 1000, 181400, true, 639, 0), (std::vector<Say>{Say::Remind, Say::Remind, Say::Remind}));
}

TEST(DcBlockNotice, AShortGapIsTheSameBlock)
{
    Clock clock;
    EXPECT_EQ(Ticks(clock, 1000, 41000, true, 639, 60000), (std::vector<Say>{Say::WarnMoveOn}));
    EXPECT_TRUE(Ticks(clock, 41000, 46600, false, 639, 60000).empty());
    EXPECT_EQ(Ticks(clock, 46600, 62200, true, 639, 60000), (std::vector<Say>{Say::MoveOn}));
}

TEST(DcBlockNotice, ProgressStartsTheDelayAgain)
{
    Clock clock;
    Ticks(clock, 1000, 41000, true, 639, 60000);
    Ticks(clock, 41000, 61000, false, 639, 60000);
    EXPECT_FALSE(clock.running);
    EXPECT_TRUE(Ticks(clock, 61000, 81000, true, 639, 60000).empty());
}

TEST(DcBlockNotice, AnotherBossStartsTheDelayAgain)
{
    Clock clock;
    Ticks(clock, 1000, 41000, true, 639, 60000);
    EXPECT_TRUE(Ticks(clock, 41000, 61000, true, 646, 60000).empty());
}

TEST(DcBlockNotice, SurvivesTheClockWrap)
{
    Clock clock;
    std::uint32_t const from = 0u - 30000u;
    EXPECT_EQ(Ticks(clock, from, from + 60800, true, 639, 60000), (std::vector<Say>{Say::WarnMoveOn, Say::MoveOn}));
}

TEST(DcBlockNotice, ThePlayersTimeAtADoorDoesNotCount)
{
    Clock clock;
    Ticks(clock, 1000, 81000, true, 639, 0);
    EXPECT_EQ(Ticks(clock, 81000, 121000, true, 639, 60000), (std::vector<Say>{Say::WarnMoveOn}));
    EXPECT_EQ(Ticks(clock, 121000, 141400, true, 639, 60000), (std::vector<Say>{Say::MoveOn}));
}

// A player moves the tank he runs as a bot: its way out waits for him, and so does the delay.
TEST(DcBlockNotice, ThePlayersOwnMovesAreNotABlock)
{
    EXPECT_EQ(DelayFor(true, false, 60000), 60000u);
    EXPECT_EQ(DelayFor(true, true, 60000), 0u);
    EXPECT_EQ(DelayFor(false, false, 60000), 0u);

    Clock clock;
    EXPECT_EQ(Ticks(clock, 1000, 91000, true, 639, DelayFor(true, true, 60000)), (std::vector<Say>{Say::Remind}));
    EXPECT_EQ(Ticks(clock, 91000, 131000, true, 639, DelayFor(true, false, 60000)), (std::vector<Say>{Say::WarnMoveOn}));
}

TEST(DcBlockNotice, OneBossGivenUpOnUntilSomethingIsDone)
{
    GiveUps ups;
    EXPECT_TRUE(MayGiveUp(ups, 5));
    ups = {true, 4};
    EXPECT_FALSE(MayGiveUp(ups, 4));  // the next one looks unreachable too
    EXPECT_TRUE(MayGiveUp(ups, 3));   // a boss died since
}

TEST(DcBlockNotice, TwoWordingsOfOneStallAreSaidOnce)
{
    std::vector<Said> said;
    int spoken = 0;
    // Two rungs per 400 ms tick, for two minutes, about the same boss; and a door.
    for (std::uint32_t now = 1000; now != 121000; now += 400)
    {
        spoken += IsNews(said, "boss 639", now, 30000);
        spoken += IsNews(said, "boss 639", now, 30000);
        spoken += IsNews(said, "a door is shut", now, 30000);
    }
    EXPECT_EQ(spoken, 2);
    EXPECT_TRUE(IsNews(said, "boss 639", 151000, 30000));  // it came back later
    EXPECT_EQ(said.size(), 1u);
}
