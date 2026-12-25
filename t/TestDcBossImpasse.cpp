/*
 * mod-dungeon-clear — TestDcBossImpasse.cpp
 */

#include "Ai/Dungeon/DungeonClear/Util/DcBossImpasse.h"
#include "Ai/Dungeon/DungeonClear/Util/DungeonClearMath.h"

#include "gtest/gtest.h"

#include <cstdint>
#include <vector>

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
            in.target = 9499;
            in.atTarget = true;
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
            if (!clock.target)
                For(1);  // the group stands there first
            in.partyFights = in.targetFights = true;
            in.healthPct = healthPct;
            Why const why = For(seconds);
            in.partyFights = in.targetFights = false;
            in.healthPct = 100.0f;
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
    EXPECT_EQ(run.For(2), Why::Nothing);
    run.in.partyFights = run.in.targetFights = true;
    run.in.healthPct = 90.0f;
    EXPECT_EQ(run.For(5), Why::Nothing);
    ++run.in.progress;
    EXPECT_EQ(run.For(5), Why::Nothing);
    run.in.partyFights = run.in.targetFights = false;
    run.in.healthPct = 100.0f;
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
    run.in.partyFights = run.in.targetFights = true;
    run.in.attackable = false;
    EXPECT_EQ(run.For(3600), Why::Nothing);
    run.in.targetFights = false;
    EXPECT_EQ(run.For(3600), Why::Nothing);
}

TEST(DcBossImpasse, AWaitWithAReasonDoesNotCount)
{
    Watched run;
    EXPECT_EQ(run.For(100), Why::Nothing);
    run.in.busy = true;
    EXPECT_EQ(run.For(3600), Why::Nothing);
    run.in.busy = false;
    run.in.atTarget = false;
    EXPECT_EQ(run.For(3600), Why::Nothing);
}

TEST(DcBossImpasse, ProgressStartsTheWaitAgain)
{
    Watched run;
    EXPECT_EQ(run.For(170), Why::Nothing);
    ++run.in.progress;  // an event moved on
    EXPECT_EQ(run.For(170), Why::Nothing);
    run.in.partyFights = true;  // a pack on the way
    EXPECT_EQ(run.For(1), Why::Nothing);
    run.in.partyFights = false;
    EXPECT_EQ(run.For(170), Why::Nothing);
    run.in.target = 9019;  // another boss
    EXPECT_EQ(run.For(170), Why::Nothing);
    run.in.target = 0;  // an event or the player has him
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

// Hooked from afar while the way to him is cleared: no try of the group's.
TEST(DcBossImpasse, OnlyFightsThatStartAtHimAreTries)
{
    Watched run;
    run.in.atTarget = false;
    for (int i = 0; i < 20; ++i)
        EXPECT_EQ(run.Fight(3, 100.0f, 10), Why::Nothing);
    EXPECT_EQ(run.clock.tries, 0u);
}

TEST(DcBossImpasse, AnOldTryIsForgotten)
{
    Watched run;
    for (int i = 0; i < 4; ++i)
        EXPECT_EQ(run.Fight(3, 100.0f, 10), Why::Nothing);
    run.in.busy = true;
    EXPECT_EQ(run.For(600), Why::Nothing);
    run.in.busy = false;
    EXPECT_EQ(run.Fight(3, 100.0f, 10), Why::Nothing);
    EXPECT_EQ(run.clock.tries, 1u);
}

// Each fight ends within seconds and starts again, nobody dies.
TEST(DcBossImpasse, SaysThatAnObjectiveStartsOver)
{
    Watched run;
    run.in.objective = true;
    for (int i = 0; i < 4; ++i)
        EXPECT_EQ(run.Fight(4, 100.0f, 10), Why::Nothing);
    EXPECT_EQ(run.Fight(4, 100.0f, 10), Why::StartsOver);
}

// The Tomb of the Seven: the dwarves come one by one, and the event resets in the
// lull after the fourth. The same four die again each time.
TEST(DcBossImpasse, SaysThatTheTombStartsOver)
{
    Watched run;
    run.in.objective = true;
    Deaths deaths;
    int rounds = 0;
    Why why = Why::Nothing;
    for (; rounds < 20 && why == Why::Nothing; ++rounds)
        for (std::uint32_t dwarf = 1; dwarf <= 4 && why == Why::Nothing; ++dwarf)
        {
            run.in.partyFights = run.in.targetFights = true;
            EXPECT_EQ(run.For(3), Why::Nothing);
            deaths.Add(dwarf, run.in.now, 43200);
            run.in.progress = deaths.fresh;
            run.in.deaths = deaths.total;
            run.in.repeats = deaths.repeats;
            EXPECT_EQ(run.For(1), Why::Nothing);
            run.in.partyFights = run.in.targetFights = false;
            why = run.For(25);
        }
    EXPECT_EQ(why, Why::StartsOver);
    EXPECT_EQ(rounds, 6);  // the first one and five more
}

// One more dwarf than the last time is progress: the count starts again.
TEST(DcBossImpasse, ANewDeathAtAnObjectiveStartsTheCountAgain)
{
    Deaths deaths;
    deaths.Add(1, 1000, 43200);
    deaths.Add(1, 30000, 43200);
    deaths.Add(0, 31000, 0);
    deaths.Add(0, 32000, 0);  // a wave has no spawn id: never the same twice
    deaths.Add(2, 33000, 43200);
    EXPECT_EQ(deaths.fresh, 4u);
    EXPECT_EQ(deaths.repeats, 1u);
    EXPECT_EQ(deaths.total, 5u);

    Watched run;
    run.in.objective = true;
    EXPECT_EQ(run.For(2), Why::Nothing);
    for (std::uint32_t i = 1; i <= 4; ++i)
    {
        run.in.repeats = i;
        EXPECT_EQ(run.For(60), Why::Nothing);
    }
    EXPECT_EQ(run.clock.tries, 4u);
    ++run.in.progress;
    EXPECT_EQ(run.For(1), Why::Nothing);
    EXPECT_EQ(run.clock.tries, 0u);
}

// The Lyceum: the wait for a torch lasts minutes among enemies that come back in
// their own time. However many fall again, nothing has started over.
TEST(DcBossImpasse, EnemiesThatRespawnInTheirOwnTimeAreNoRestart)
{
    // 0: back as soon as the corpse is gone, as the original data has them.
    for (std::uint32_t const respawnSecs : { 0u, 60u })
    {
        Watched run;
        run.in.objective = true;
        Deaths deaths;
        for (int round = 0; round < 20; ++round)
            for (std::uint32_t reservist = 1; reservist <= 3; ++reservist)
            {
                run.in.partyFights = run.in.targetFights = true;
                EXPECT_EQ(run.For(3), Why::Nothing);
                deaths.Add(reservist, run.in.now, respawnSecs);
                run.in.progress = deaths.fresh;
                run.in.deaths = deaths.total;
                run.in.repeats = deaths.repeats;
                EXPECT_EQ(run.For(1), Why::Nothing);
                run.in.partyFights = run.in.targetFights = false;
                EXPECT_EQ(run.For(20), Why::Nothing);
            }
        EXPECT_EQ(deaths.repeats, 0u);
        EXPECT_EQ(deaths.total, 60u);
    }
}

// Waves: each fight brings deaths. And a scripted wait, however long, is not counted.
TEST(DcBossImpasse, LeavesAnObjectiveThatGetsOnAlone)
{
    Watched run;
    run.in.objective = true;
    for (int i = 0; i < 30; ++i)
    {
        run.in.partyFights = run.in.targetFights = true;
        EXPECT_EQ(run.For(5), Why::Nothing);
        ++run.in.progress;
        EXPECT_EQ(run.For(5), Why::Nothing);
        run.in.partyFights = run.in.targetFights = false;
        EXPECT_EQ(run.For(20), Why::Nothing);
    }
    EXPECT_EQ(run.For(3600), Why::Nothing);
}

// Each reason to leave the run alone, one at a time.
TEST(DcBossImpasse, EveryExclusionCounts)
{
    Facts const fine{.alive = true, .leaderAlive = true};
    EXPECT_TRUE(Judged(fine));
    EXPECT_FALSE(Busy(fine));

    auto const with = [&fine](bool Facts::*flag, bool value)
    {
        Facts f = fine;
        f.*flag = value;
        return f;
    };
    EXPECT_FALSE(Judged(with(&Facts::alive, false)));
    EXPECT_FALSE(Judged(with(&Facts::leaderAlive, false)));
    EXPECT_FALSE(Judged(with(&Facts::playerDrives, true)));
    EXPECT_FALSE(Judged(with(&Facts::eventRuns, true)));
    EXPECT_FALSE(Judged(with(&Facts::encounterDriver, true)));
    for (bool Facts::*flag : {&Facts::pullRuns, &Facts::patrolHold, &Facts::muster, &Facts::stalled, &Facts::rezPending,
                              &Facts::looting, &Facts::partyNotReady, &Facts::doorShut, &Facts::roomClear})
    {
        EXPECT_TRUE(Busy(with(flag, true)));
        EXPECT_TRUE(Judged(with(flag, true)));
    }
}

// Rethilgore protected, the tank in a shut cell's doorway: it attacked for 12 minutes and never stopped.
TEST(DcBossImpasse, AGrateTheTankAttacksThroughDoesNotStopTheClock)
{
    EXPECT_TRUE(DoorHoldsTheTank(true, false));
    EXPECT_FALSE(DoorHoldsTheTank(true, true));
    EXPECT_FALSE(DoorHoldsTheTank(false, false));

    auto const stops = [](bool attacksThrough)
    {
        Facts f{.alive = true, .leaderAlive = true};
        f.doorShut = DoorHoldsTheTank(true, attacksThrough);
        Watched run;
        run.in.attackable = false;
        run.in.busy = Busy(f);
        return run.For(720);
    };
    EXPECT_EQ(stops(true), Why::NotAttackable);
    EXPECT_EQ(stops(false), Why::Nothing);
}

TEST(DcBossImpasse, ACombatFlagWithoutAFightDoesNotStopTheClock)
{
    EXPECT_EQ(ReadFlag(false, false, false, false), Flag::None);
    EXPECT_EQ(ReadFlag(true, false, true, false), Flag::Leftover);
    EXPECT_EQ(ReadFlag(true, false, false, false), Flag::Unsure);
    // A fight elsewhere, an add or a pull, is one.
    EXPECT_EQ(ReadFlag(true, true, false, false), Flag::Fight);
    // The boss is in combat himself: the fight has its own limits.
    EXPECT_EQ(ReadFlag(true, false, true, true), Flag::Fight);
}

// The flag as the server reads it: DcCombatFlag's grace, then the clock.
TEST(DcBossImpasse, AFlagThatDropsAndComesBackDoesNotStartTheClockAgain)
{
    // Seconds until the boss is given up. A member is flagged `on` seconds out of every
    // `on` + `off`; with `fights`, an enemy is on it during that time.
    auto const givenUpAfter = [](int on, int off, bool fights)
    {
        Watched run;
        run.in.attackable = false;
        std::uint32_t since = 0;
        for (int i = 0; i < 1200; ++i)
        {
            bool const flagged = i % (on + off) < on;
            bool const engaged = flagged && fights;
            bool const leftover =
                DungeonClearMath::MayDriveWhileFlagged(flagged, engaged, run.in.now, 5000, since) && flagged;
            Flag const flag = ReadFlag(flagged, engaged, leftover, false);
            run.in.partyFights = flag == Flag::Fight;
            run.in.busy = flag == Flag::Unsure;
            if (run.For(1) != Why::Nothing)
                return i;
        }
        return -1;
    };
    // Never dropped: only the first seconds are lost.
    int const steady = givenUpAfter(1200, 0, false);
    EXPECT_GE(steady, 180);
    EXPECT_LE(steady, 190);
    // Cleared every half minute, and back two seconds later.
    int const cleared = givenUpAfter(30, 2, false);
    EXPECT_GT(cleared, steady);
    EXPECT_LE(cleared, 240);
    // Gone before it is sure: slower, but he is given up.
    EXPECT_GT(givenUpAfter(4, 4, false), 0);
    // A real fight keeps the clock at zero, even with holes in it.
    EXPECT_EQ(givenUpAfter(1200, 0, true), -1);
    EXPECT_EQ(givenUpAfter(30, 5, true), -1);
}

// A repeatable event is never noted as done. With the boss up, it must not keep the watch away from him.
// Seen live: the tank's blows land, he never fights back and is healed up between them.
TEST(DcBossImpasse, ABossHitWithoutFightingBackIsGivenUp)
{
    // Seconds until he is given up. Each round he is down to `low`, then back to full.
    auto const givenUpAfter = [](std::vector<float> const& low, bool fights)
    {
        Watched run;
        run.in.partyFights = run.in.targetFights = fights;
        for (int i = 0; i < 1200; ++i)
        {
            run.in.healthPct = i % 4 == 1 ? low[i / 4 % low.size()] : 100.0f;
            if (run.For(1) != Why::Nothing)
                return i;
        }
        return -1;
    };
    int const seconds = givenUpAfter({98.8f, 98.9f, 97.7f, 98.6f, 99.0f, 97.5f}, false);
    EXPECT_GE(seconds, 180);
    EXPECT_LE(seconds, 240);
    // The same blows in a fight are one: it has its own limits.
    EXPECT_EQ(givenUpAfter({98.8f, 97.7f}, true), -1);

    // He does go down, a little at a time: nobody gives up on him.
    Watched run;
    for (int i = 0; i < 1200; ++i)
    {
        run.in.healthPct = 100.0f - i * 0.02f;  // one percent in fifty seconds
        ASSERT_EQ(run.For(1), Why::Nothing);
    }
}

TEST(DcBossImpasse, AnEventThatOpensTheBossDoesNotHideHim)
{
    EXPECT_FALSE(EventHasTheRun(false, 0, 10808));
    EXPECT_FALSE(EventHasTheRun(false, 10808, 10808));  // Repeatable, not due: he stands there
    EXPECT_FALSE(EventHasTheRun(true, 10808, 10808));   // due, and a guard nobody can reach
    EXPECT_TRUE(EventHasTheRun(true, 0, 10808));
    EXPECT_TRUE(EventHasTheRun(true, 10438, 10808));
}

TEST(DcBossImpasse, RemindsLessAndLessThenEnds)
{
    std::vector<std::uint32_t> remindedAt;
    std::uint32_t reminded = 0;
    std::uint32_t minute = 0;
    for (std::uint32_t ms = 0; ms <= 3600000; ms += 1000)
    {
        Then const then = WhilePaused(ms, reminded, {.here = true}, 600000, 120000);
        if (then == Then::Remind)
        {
            ++reminded;
            remindedAt.push_back(ms / 60000);
        }
        minute = ms / 60000;
        if (then == Then::End)
            break;
    }
    EXPECT_EQ(remindedAt, (std::vector<std::uint32_t>{1, 3, 7}));
    EXPECT_EQ(minute, 10u);
}

TEST(DcBossImpasse, EndsAtOnceWithoutAPlayer)
{
    EXPECT_EQ(WhilePaused(0, 0, {}, 600000, 120000), Then::End);
    EXPECT_EQ(WhilePaused(0, 0, {}, 0, 120000), Then::End);
    EXPECT_EQ(WhilePaused(3599000, 6, {.here = true}, 0, 120000), Then::Nothing);  // 0 = waits for ever
}

TEST(DcBossImpasse, WaitsForThePlayerWhoAskedToHold)
{
    EXPECT_EQ(WhilePaused(600000, 3, {.here = true}, 600000, 120000), Then::End);
    EXPECT_EQ(WhilePaused(600000, 3, {.here = true, .asked = true}, 600000, 120000), Then::Nothing);
    EXPECT_EQ(WhilePaused(7200000, 0, {.here = true, .asked = true}, 600000, 120000), Then::Nothing);  // no reminder either
    // Asked or not, it ends once the players are gone.
    EXPECT_EQ(WhilePaused(30000, 0, {.asked = true}, 600000, 120000), Then::End);
    EXPECT_EQ(WhilePaused(700000, 0, {.mayReturn = true, .awayMs = 60000, .asked = true}, 600000, 120000), Then::Nothing);
    EXPECT_EQ(WhilePaused(700000, 0, {.mayReturn = true, .awayMs = 120000, .asked = true}, 600000, 120000), Then::End);
}

TEST(DcBossImpasse, APauseAPlayerAskedForIsLookedAfter)
{
    EXPECT_TRUE(LooksAfter(false, false, false));
    EXPECT_TRUE(LooksAfter(true, true, false));
    EXPECT_TRUE(LooksAfter(true, false, true));
    EXPECT_FALSE(LooksAfter(true, false, false));  // at a door, or by a game master: as it was
}

TEST(DcBossImpasse, APauseAPlayerAskedForOutlastsACrash)
{
    EXPECT_EQ(ReconnectMs(120000, false), 120000u);
    EXPECT_EQ(ReconnectMs(0, false), 0u);
    EXPECT_EQ(ReconnectMs(120000, true), 600000u);
    EXPECT_EQ(ReconnectMs(0, true), 600000u);
    EXPECT_EQ(ReconnectMs(900000, true), 900000u);

    std::uint32_t const grace = ReconnectMs(120000, true);
    EXPECT_EQ(WhilePaused(700000, 0, {.mayReturn = true, .awayMs = 240000, .asked = true}, 600000, grace), Then::Nothing);
    EXPECT_EQ(WhilePaused(700000, 0, {.mayReturn = true, .awayMs = 600000, .asked = true}, 600000, grace), Then::End);
    EXPECT_EQ(WhilePaused(700000, 0, {.asked = true}, 600000, grace), Then::End);  // left the group
}

TEST(DcBossImpasse, APlayerWhoLostTheConnectionHasTimeToComeBack)
{
    EXPECT_EQ(WhilePaused(30000, 0, {.mayReturn = true, .awayMs = 0}, 600000, 120000), Then::Nothing);
    EXPECT_EQ(WhilePaused(90000, 0, {.mayReturn = true, .awayMs = 119000}, 600000, 120000), Then::Nothing);
    EXPECT_EQ(WhilePaused(150000, 1, {.mayReturn = true, .awayMs = 120000}, 600000, 120000), Then::End);
    EXPECT_EQ(WhilePaused(30000, 0, {.mayReturn = true, .awayMs = 0}, 600000, 0), Then::End);  // no grace
    EXPECT_EQ(WhilePaused(600000, 3, {.mayReturn = true, .awayMs = 1000}, 600000, 120000), Then::End);
}

namespace
{
    // Samples a fight every second for `seconds`; the first second it stands still, or 0.
    template <typename Enemies>
    int StillAfter(FightClock& clock, int seconds, Enemies enemies, std::uint32_t deaths = 0)
    {
        for (int s = 1; s <= seconds; ++s)
            if (FightStandsStill(clock, 1000u * s, 3976, deaths, enemies(s), 600000))
                return s;
        return 0;
    }
}

// Both down to one point of health, which nothing takes: one shields and heals, and
// the resurrection that should end it never comes.
TEST(DcBossImpasse, SaysThatMograineAndWhitemaneStandStill)
{
    FightClock clock;
    int const at = StillAfter(clock, 6300, [](int s)
    {
        std::uint32_t const whitemane = s < 60 ? 6000u - 100u * s : 1u;
        return std::vector<Enemy>{{3976, 1}, {3977, whitemane}};
    });
    EXPECT_EQ(at, 60 + 600);
}

// Healed over and over, and beaten back to where she was: still no progress.
TEST(DcBossImpasse, AHealThatIsBeatenOffAgainIsNoProgress)
{
    FightClock clock;
    EXPECT_NE(StillAfter(clock, 900, [](int s) { return std::vector<Enemy>{{3977, 1u + (s % 20) * 50u}}; }), 0);
}

TEST(DcBossImpasse, ASlowFightIsLeftAlone)
{
    FightClock slow;  // one point every nine minutes
    EXPECT_EQ(StillAfter(slow, 36000, [](int s) { return std::vector<Enemy>{{3976, 5000u - s / 540u}}; }), 0);

    FightClock linked;  // the boss cannot be hurt, his guard can
    EXPECT_EQ(StillAfter(linked, 3000, [](int s) { return std::vector<Enemy>{{3976, 100}, {5, 9000u - s}}; }), 0);

    FightClock waves;  // nobody but the dead of each wave changes
    for (std::uint32_t wave = 1; wave < 20; ++wave)
        for (std::uint32_t s = 0; s < 500; ++s)
            EXPECT_FALSE(FightStandsStill(waves, (wave * 500 + s) * 1000, 3976, wave, {{3976, 100}}, 600000));
}

TEST(DcBossImpasse, TheFightClockIsOffWithoutAFightOrALimit)
{
    FightClock clock;
    for (std::uint32_t s = 1; s < 2000; ++s)
    {
        EXPECT_FALSE(FightStandsStill(clock, s * 1000, 0, 0, {{1, 1}}, 600000));
        EXPECT_FALSE(FightStandsStill(clock, s * 1000, 3976, 0, {{1, 1}}, 0));
    }
}
