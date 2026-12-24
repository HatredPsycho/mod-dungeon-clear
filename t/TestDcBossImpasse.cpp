/*
 * mod-dungeon-clear — TestDcBossImpasse.cpp
 */

#include "Ai/Dungeon/DungeonClear/Util/DcBossImpasse.h"

#include "gtest/gtest.h"

using namespace DcBossImpasse;

namespace
{
    constexpr Limits LIMITS{5, 180000};

    // A run that is sampled every second.
    struct Watched
    {
        Clock clock;
        Sample in;
        Limits limits = LIMITS;

        Watched()
        {
            in.now = 1000;
            in.boss = 9499;
            in.atBoss = true;
        }

        // The first verdict within `seconds`.
        Why For(int seconds)
        {
            for (int i = 0; i < seconds; ++i)
            {
                in.now += 1000;
                if (Why const why = Observe(clock, in, limits); why != Why::Nothing)
                    return why;
            }
            return Why::Nothing;
        }

        // A fight of `seconds`, then `rest` seconds out of combat. He is back at full health after it.
        Why Fight(int seconds, float healthPct, int rest)
        {
            in.partyFights = in.bossFights = true;
            in.bossHealthPct = healthPct;
            Why why = For(seconds);
            in.partyFights = in.bossFights = false;
            in.bossHealthPct = 100.0f;
            return why != Why::Nothing ? why : For(rest);
        }
    };
}

// A pack kept as the target stands before the boss: the pull never starts, and nobody says so.
TEST(DcBossImpasse, SaysThatThePullNeverStarts)
{
    Watched run;
    EXPECT_EQ(run.For(180), Why::Nothing);
    EXPECT_EQ(run.For(2), Why::NoPull);
}

// The boss still waits for a guard that nobody goes for.
TEST(DcBossImpasse, SaysThatHeCannotBeAttacked)
{
    Watched run;
    run.in.attackable = false;
    EXPECT_EQ(run.For(180), Why::Nothing);
    EXPECT_EQ(run.For(2), Why::NotAttackable);
}

TEST(DcBossImpasse, CountsTheFightsThatNeverHurtHim)
{
    Watched run;
    for (int i = 0; i < 4; ++i)
        EXPECT_EQ(run.Fight(3, 100.0f, 10), Why::Nothing);
    EXPECT_EQ(run.Fight(3, 100.0f, 10), Why::KeepsLeaving);
    EXPECT_EQ(run.clock.tries, 5u);
}

TEST(DcBossImpasse, AFightThatHurtHimStartsTheCountAgain)
{
    Watched run;
    for (int i = 0; i < 4; ++i)
        EXPECT_EQ(run.Fight(3, 100.0f, 10), Why::Nothing);
    EXPECT_EQ(run.Fight(3, 97.0f, 10), Why::Nothing);
    EXPECT_EQ(run.clock.tries, 0u);
    for (int i = 0; i < 4; ++i)
        EXPECT_EQ(run.Fight(3, 100.0f, 10), Why::Nothing);
    EXPECT_EQ(run.Fight(3, 100.0f, 10), Why::KeepsLeaving);
}

// He was hurt, then an event moves on in the same fight.
TEST(DcBossImpasse, AnEventInTheFightDoesNotForgetThatHeWasHurt)
{
    Watched run;
    run.in.partyFights = run.in.bossFights = true;
    run.in.bossHealthPct = 90.0f;
    EXPECT_EQ(run.For(5), Why::Nothing);
    ++run.in.eventSeq;
    EXPECT_EQ(run.For(5), Why::Nothing);
    run.in.partyFights = run.in.bossFights = false;
    run.in.bossHealthPct = 100.0f;
    EXPECT_EQ(run.For(5), Why::Nothing);
    EXPECT_EQ(run.clock.tries, 0u);
}

// Combat that comes and goes within a few seconds is one try.
TEST(DcBossImpasse, AFlickerOfCombatIsOneTry)
{
    Watched run;
    for (int i = 0; i < 20; ++i)
        EXPECT_EQ(run.Fight(1, 100.0f, 1), Why::Nothing);
    EXPECT_EQ(run.clock.tries, 1u);
}

// A long fight, with phases he cannot be hurt in, and waves without him.
TEST(DcBossImpasse, LeavesAFightAlone)
{
    Watched run;
    run.in.partyFights = run.in.bossFights = true;
    run.in.attackable = false;
    EXPECT_EQ(run.For(3600), Why::Nothing);
    run.in.bossFights = false;
    EXPECT_EQ(run.For(3600), Why::Nothing);
}

TEST(DcBossImpasse, AWaitWithAReasonDoesNotCount)
{
    Watched run;
    EXPECT_EQ(run.For(100), Why::Nothing);
    run.in.busy = true;
    EXPECT_EQ(run.For(3600), Why::Nothing);
    run.in.busy = false;
    run.in.atBoss = false;
    EXPECT_EQ(run.For(3600), Why::Nothing);
}

TEST(DcBossImpasse, ProgressStartsTheWaitAgain)
{
    Watched run;
    EXPECT_EQ(run.For(170), Why::Nothing);
    ++run.in.eventSeq;  // an event moved on
    EXPECT_EQ(run.For(170), Why::Nothing);
    run.in.partyFights = true;  // a pack on the way
    EXPECT_EQ(run.For(1), Why::Nothing);
    run.in.partyFights = false;
    EXPECT_EQ(run.For(170), Why::Nothing);
    run.in.boss = 9019;  // another boss
    EXPECT_EQ(run.For(170), Why::Nothing);
    run.in.boss = 0;  // an event or the player has him
    EXPECT_EQ(run.For(3600), Why::Nothing);
}

TEST(DcBossImpasse, ZeroTurnsALimitOff)
{
    Watched run;
    run.limits = {0, 0};
    EXPECT_EQ(run.For(3600), Why::Nothing);
    for (int i = 0; i < 20; ++i)
        EXPECT_EQ(run.Fight(3, 100.0f, 10), Why::Nothing);
}

// The world stood still: that is no time spent at the boss.
TEST(DcBossImpasse, AGapBetweenSamplesCountsLittle)
{
    Watched run;
    EXPECT_EQ(run.For(10), Why::Nothing);
    run.in.now += 600000;
    EXPECT_EQ(run.For(1), Why::Nothing);
}
