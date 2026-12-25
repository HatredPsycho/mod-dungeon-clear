#include "Ai/Dungeon/DungeonClear/Util/DcFarFight.h"

#include "gtest/gtest.h"

using namespace DcFarFight;

namespace
{
    constexpr float HOLDER = 40.0f, SPREAD = 25.0f, RANGE = 60.0f, WALK = 90.0f, FLOOR = 5.0f;

    Member Attacked(float fromTank) { return {true, true, fromTank}; }
    Foe Biting() { return {true, true, true, false, true, 3.0f}; }

    // The tank at the origin, the attacked bot 40yd down a straight hall.
    std::vector<G3D::Vector3> const HALL{{0.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}, {40.0f, 0.0f, 0.0f}};

    bool NoDoor(G3D::Vector3 const&, G3D::Vector3 const&) { return false; }
    bool Sees(std::size_t, G3D::Vector3 const&) { return true; }
    bool Blind(std::size_t, G3D::Vector3 const&) { return false; }

    Way WayPast(std::vector<Sleeper> const& mobs) { return Check(HALL, mobs, WALK, FLOOR, NoDoor, Sees); }
}

TEST(DcFarFight, OnlyAFiveManTankWithNothingElseToDoAnswers)
{
    EXPECT_TRUE(TankMayAnswer(false, false, false));
    EXPECT_FALSE(TankMayAnswer(/*raid*/ true, false, false));
    EXPECT_FALSE(TankMayAnswer(false, /*tankHasFight*/ true, false));
    EXPECT_FALSE(TankMayAnswer(false, false, /*fightNearTank*/ true));
}

TEST(DcFarFight, ABotIsHeardBetweenTheSpreadAndTheLimit)
{
    EXPECT_TRUE(Calls(Attacked(40.0f), Biting(), HOLDER, SPREAD, RANGE));
    EXPECT_TRUE(Calls(Attacked(60.0f), Biting(), HOLDER, SPREAD, RANGE));
    EXPECT_FALSE(Calls(Attacked(60.1f), Biting(), HOLDER, SPREAD, RANGE));
    EXPECT_FALSE(Calls(Attacked(25.0f), Biting(), HOLDER, SPREAD, RANGE));
    // Once the tank is on its way, the same enemy still counts at any distance.
    EXPECT_TRUE(IsOn(Attacked(10.0f), Biting(), HOLDER));
}

TEST(DcFarFight, OnlyARealEnemyOnABotCounts)
{
    auto const heard = [](Member const& m, Foe const& f) { return Calls(m, f, HOLDER, SPREAD, RANGE); };
    Member player = Attacked(40.0f);
    player.bot = false;
    EXPECT_FALSE(heard(player, Biting()));
    Member calm = Attacked(40.0f);
    calm.inCombat = false;
    EXPECT_FALSE(heard(calm, Biting()));

    Foe dead = Biting(), notCreature = Biting(), otherTarget = Biting(), leaving = Biting(), immune = Biting(),
        away = Biting();
    dead.alive = false;
    notCreature.creature = false;
    otherTarget.targetsMember = false;
    leaving.goingHome = true;
    immune.attackable = false;
    away.fromMember = 41.0f;
    for (Foe const& f : {dead, notCreature, otherTarget, leaving, immune, away})
        EXPECT_FALSE(heard(Attacked(40.0f), f));
}

TEST(DcFarFight, AFreeHallIsWalked)
{
    EXPECT_EQ(WayPast({}), Way::Clear);
    EXPECT_EQ(WayPast({{20.0f, 35.0f, 0.0f, 29.0f}}), Way::Clear);
}

// The pack stands 25yd from the attacked bot, which it has not noticed, right on the
// tank's way. It must not be excused because the bot is near it.
TEST(DcFarFight, APackOnTheWayKeepsTheTankWhereItIs)
{
    std::size_t who = 99;
    std::vector<Sleeper> const mobs{{20.0f, 60.0f, 0.0f, 29.0f}, {15.0f, 0.0f, 0.0f, 29.0f}};
    // The tank starts 15yd from it, already inside the cautious reach: closer is refused.
    EXPECT_EQ(Check(HALL, mobs, WALK, FLOOR, NoDoor, Sees, &who), Way::Wakes);
    EXPECT_EQ(who, 1u);
    // The same pack 25yd off to the side of the bot, beyond the way's end.
    EXPECT_EQ(WayPast({{40.0f, 25.0f, 0.0f, 29.0f}}), Way::Wakes);
}

TEST(DcFarFight, TheTankMayLeaveABossButNotCrossIt)
{
    EXPECT_EQ(WayPast({{-4.0f, 0.0f, 0.0f, 29.0f}}), Way::Clear);
    EXPECT_EQ(WayPast({{4.0f, 0.0f, 0.0f, 29.0f}}), Way::Wakes);
}

TEST(DcFarFight, AWallOrAnotherFloorHidesTheTank)
{
    std::vector<Sleeper> const beside{{20.0f, 10.0f, 0.0f, 29.0f}};
    EXPECT_EQ(Check(HALL, beside, WALK, FLOOR, NoDoor, Blind), Way::Clear);
    EXPECT_EQ(WayPast({{20.0f, 10.0f, 12.0f, 29.0f}}), Way::Clear);
    // Up the stairs the height is the stairs', not the tank's.
    std::vector<G3D::Vector3> const stairs{{0.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 12.0f}, {40.0f, 0.0f, 12.0f}};
    EXPECT_EQ(Check(stairs, {{40.0f, 10.0f, 12.0f, 20.0f}}, WALK, FLOOR, NoDoor, Sees), Way::Wakes);
}

TEST(DcFarFight, NoRouteALongRouteOrADoorKeepsTheTank)
{
    EXPECT_EQ(Check({}, {}, WALK, FLOOR, NoDoor, Sees), Way::NoRoute);
    EXPECT_EQ(Check({{0.0f, 0.0f, 0.0f}, {91.0f, 0.0f, 0.0f}}, {}, WALK, FLOOR, NoDoor, Sees), Way::TooLong);
    auto const doorOnSecondLeg = [](G3D::Vector3 const& a, G3D::Vector3 const&) { return a.x > 10.0f; };
    EXPECT_EQ(Check(HALL, {}, WALK, FLOOR, doorOnSecondLeg, Sees), Way::Door);
}

// Through the wall 19yd, on foot 185yd past the boss: the tank stays where it is.
TEST(DcFarFight, ANearFightBehindAWallIsWalkedToOnlyByAShortFreeWay)
{
    for (Way const way : {Way::Partial, Way::TooLong, Way::Door, Way::Wakes})
        EXPECT_FALSE(NearFightMayBeWalkedTo(way));
    EXPECT_TRUE(NearFightMayBeWalkedTo(Way::Clear));
    // No route: left to the mover, as before.
    EXPECT_TRUE(NearFightMayBeWalkedTo(Way::NoRoute));

    std::vector<G3D::Vector3> const round{{0.0f, 0.0f, 0.0f}, {-10.0f, 20.0f, 6.0f}, {60.0f, 20.0f, 6.0f},
                                          {60.0f, -20.0f, 0.0f}, {19.0f, 0.0f, 0.0f}};
    EXPECT_FALSE(NearFightMayBeWalkedTo(Check(round, {}, WALK, FLOOR, NoDoor, Sees)));
    EXPECT_TRUE(NearFightMayBeWalkedTo(Check(HALL, {}, WALK, FLOOR, NoDoor, Sees)));
}

// A route cut at the engine's limit comes back as a straight line to the enemy: a gap
// of nothing at all, and still the longest way there is.
TEST(DcFarFight, ARouteCutShortIsNotAMissingRoute)
{
    EXPECT_EQ(RouteToCheck({true, false, false, 0.0f}, 10.0f), Way::Clear);
    EXPECT_EQ(RouteToCheck({false, true, false, 0.0f}, 10.0f), Way::Partial);
    EXPECT_EQ(RouteToCheck({false, true, true, 0.0f}, 10.0f), Way::Partial);
    EXPECT_EQ(RouteToCheck({false, false, true, 30.0f}, 10.0f), Way::Partial);
    EXPECT_EQ(RouteToCheck({false, false, true, 8.0f}, 10.0f), Way::Clear);  // off the mesh by a ledge
    EXPECT_EQ(RouteToCheck({}, 10.0f), Way::NoRoute);                        // no mesh at all
}

TEST(DcFarFight, OnlyAShortWalkRoundTheCornerPassesASleepingPack)
{
    float const walk = RouteLength({{0.0f, 0.0f, 0.0f}, {3.0f, 4.0f, 0.0f}, {3.0f, 4.0f, 10.0f}});
    EXPECT_FLOAT_EQ(walk, 15.0f);
    EXPECT_TRUE(OnlyBossesCount(true, walk, 40.0f));
    EXPECT_FALSE(OnlyBossesCount(true, 40.0f, 40.0f));
    EXPECT_FALSE(OnlyBossesCount(false, walk, 40.0f));  // a far fight: every sleeper, always
}

TEST(DcFarFight, ATankThatMayNotGoStandsByTheFightForAWhile)
{
    Refusal r;
    EXPECT_EQ(r.Next(true, true, 1000, 30000, 5000), NearStep::Walk);
    EXPECT_EQ(r.Next(false, true, 2000, 30000, 5000), NearStep::Stand);
    for (uint32_t t = 3000; t < 32000; t += 1000)
        EXPECT_EQ(r.Next(false, true, t, 30000, 5000), NearStep::Stand);
    // Long enough: the clear goes on, and stays free to go on.
    for (uint32_t t = 32000; t < 40000; t += 1000)
        EXPECT_EQ(r.Next(false, true, t, 30000, 5000), NearStep::Yield);
    // A combat flag with no enemy behind it holds nobody.
    EXPECT_EQ(r.Next(false, false, 50000, 30000, 5000), NearStep::Yield);
    // Another fight, later: a new wait.
    EXPECT_EQ(r.Next(false, true, 60000, 30000, 5000), NearStep::Stand);
    // The way opens, and closes again.
    EXPECT_EQ(r.Next(true, true, 61000, 30000, 5000), NearStep::Walk);
    EXPECT_EQ(r.Next(false, true, 95000, 30000, 5000), NearStep::Stand);
}

TEST(DcFarFight, TheNextPullWaitsForABotUnderAttackButNotForEver)
{
    PullWait w;
    EXPECT_FALSE(w.Holds(false, 1000, 30000, 5000));
    for (uint32_t t = 2000; t < 32000; t += 1000)
        EXPECT_TRUE(w.Holds(true, t, 30000, 5000));
    EXPECT_FALSE(w.GaveUp());
    EXPECT_FALSE(w.Holds(true, 32000, 30000, 5000));
    EXPECT_TRUE(w.GaveUp());
    // Said once.
    EXPECT_FALSE(w.Holds(true, 32500, 30000, 5000));
    EXPECT_FALSE(w.GaveUp());
    // The enemy looks away for a moment: the same fight, no second wait.
    EXPECT_FALSE(w.Holds(false, 33000, 30000, 5000));
    EXPECT_FALSE(w.Holds(true, 34000, 30000, 5000));
    // Another fight later on.
    EXPECT_FALSE(w.Holds(false, 35000, 30000, 5000));
    EXPECT_TRUE(w.Holds(true, 40000, 30000, 5000));
}

TEST(DcFarFight, AFightThatGoesOnFurtherOutCallsTheTankLater)
{
    LongCall call;
    EXPECT_FALSE(call.Due(1000, 15000, 5000));
    // Attacked now and then: the same fight.
    for (uint32_t t = 5000; t < 16000; t += 4000)
        EXPECT_FALSE(call.Due(t, 15000, 5000));
    EXPECT_TRUE(call.Due(16000, 15000, 5000));
    EXPECT_TRUE(call.Due(17000, 15000, 5000));
    // Another fight later on waits its own time.
    EXPECT_FALSE(call.Due(30000, 15000, 5000));
}

TEST(DcFarFight, AWayThatClosesStopsTheTankAtOnceAndOnce)
{
    Walk walk;
    // Never set out: nothing to stop, whatever the way.
    EXPECT_FALSE(walk.MustStop(false));
    walk.Going();
    EXPECT_FALSE(walk.MustStop(true));
    walk.Going();
    EXPECT_TRUE(walk.MustStop(false));
    // Stopped: a walk another step orders next must not be cut every tick.
    EXPECT_FALSE(walk.MustStop(false));
    // Open again, and closed again.
    walk.Going();
    EXPECT_TRUE(walk.MustStop(false));
}

// Shadowfang Keep: the places and boxes of its doors.
namespace
{
    DoorBox CellDoor(float x, float y, float z)
    {
        return {{x, y, z}, {0.0f, 0.0f, -0.186524f}, 0.98245f,
                G3D::Vector3(-0.184702f, -1.75547f, -0.034533f) * 1.37f,
                G3D::Vector3(0.184702f, 1.75547f, 4.40085f) * 1.37f};
    }
    DoorBox const COURTYARD{{-242.581f, 2159.05f, 90.6226f}, {0.0f, 0.0f, -0.826589f}, 0.562806f,
                            {-0.380419f, -0.465986f, 0.001343f}, {0.380436f, 3.49338f, 5.04303f}};
}

TEST(DcFarFight, ACellDoorBesideTheWayIsNotInTheWay)
{
    G3D::Vector3 const tank(-248.0f, 2122.0f, 81.3f), boss(-252.1f, 2123.1f, 81.2f);
    for (DoorBox const& cell : {CellDoor(-247.757f, 2125.23f, 81.0625f), CellDoor(-251.244f, 2116.38f, 81.218f)})
    {
        ASSERT_TRUE(cell.Known());
        EXPECT_FALSE(GoesThrough(cell, tank, boss, 2.0f));
        EXPECT_FALSE(GoesThrough(cell, boss, tank, 2.0f));
    }
    // The way into the cell does go through it.
    EXPECT_TRUE(GoesThrough(CellDoor(-247.757f, 2125.23f, 81.0625f), {-245.9f, 2124.5f, 81.1f},
                            {-249.6f, 2125.96f, 81.1f}, 2.0f));
}

TEST(DcFarFight, AGrateAcrossTheWayIsInTheWay)
{
    // The middle of the panel, which is not where the door's own point is. The floor
    // here is a little lower than the threshold.
    G3D::Vector3 const mid(-241.17f, 2158.5f, 90.0f), ahead(-0.3666f, -0.9304f, 0.0f);
    EXPECT_TRUE(GoesThrough(COURTYARD, mid + ahead * 3.0f, mid - ahead * 3.0f, 2.0f));
    // A leg that stops before it, and one a floor above.
    EXPECT_FALSE(GoesThrough(COURTYARD, mid + ahead * 6.0f, mid + ahead * 1.0f, 2.0f));
    G3D::Vector3 const up(0.0f, 0.0f, 9.0f);
    EXPECT_FALSE(GoesThrough(COURTYARD, mid + ahead * 3.0f + up, mid - ahead * 3.0f + up, 2.0f));
}

TEST(DcFarFight, ADoorWithoutABoxIsNotKnown)
{
    EXPECT_FALSE(DoorBox{}.Known());
}
