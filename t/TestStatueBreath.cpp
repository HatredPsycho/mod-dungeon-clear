/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "gtest/gtest.h"
#include "Ai/Dungeon/DungeonClear/Util/DcStatueBreath.h"

#include <cmath>
#include <cstddef>
#include <fstream>
#include <set>
#include <sstream>
#include <iterator>
#include <string>
#include <vector>

using namespace DcStatueBreath;

namespace
{
    // Two statues of the second flight, home positions from the core's spawn rows as
    // they stand after rev_20261105_13 (at the mouths, facings set in game): they face
    // each other across the stairs.
    constexpr float kEastX = 377.34f, kEastY = -64.94f, kEastZ = 302.31f, kEastO = 2.7055f;
    constexpr float kWestX = 365.00f, kWestY = -59.19f, kWestZ = 302.31f, kWestO = 5.8471f;

    // A point `ahead` yards out of the east mouth and `side` yards off its axis.
    void EastPoint(float ahead, float side, float& x, float& y)
    {
        x = kEastX + ahead * std::cos(kEastO) - side * std::sin(kEastO);
        y = kEastY + ahead * std::sin(kEastO) + side * std::cos(kEastO);
    }
}

TEST(DcStatueBreathTest, TheLiveWipeSpotIsInTheBreathOfBothStatues)
{
    // Where the first two of the party died, standing still on the second flight.
    // Its z is not in the death record; two yards below the mouths is the stairs.
    float const x = 374.83f, y = -62.14f, z = kEastZ - 2.0f;
    EXPECT_TRUE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, z));
    EXPECT_TRUE(InBreath(kWestX, kWestY, kWestZ, kWestO, x, y, z));
    EXPECT_EQ(StopHere(true), StopVerdict::KeepGoing);
}

TEST(DcStatueBreathTest, TheBoxIsTheScriptsBoxNotACone)
{
    float x, y;
    float const z = kEastZ - 2.0f;
    // Straight out to the reach, and no further.
    EastPoint(kReach - 0.1f, 0.0f, x, y);
    EXPECT_TRUE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, z));
    EastPoint(kReach + 0.5f, 0.0f, x, y);
    EXPECT_FALSE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, z));
    // As wide at the far end as at the mouth: a cone would have widened.
    EastPoint(kReach - 0.5f, kHalfWidth - 0.1f, x, y);
    EXPECT_TRUE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, z));
    EastPoint(kReach - 0.5f, kHalfWidth + 0.5f, x, y);
    EXPECT_FALSE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, z));
    // Nothing behind the mouth.
    EastPoint(-1.0f, 0.0f, x, y);
    EXPECT_FALSE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, z));
}

TEST(DcStatueBreathTest, TheBreathOnlyReachesItsOwnFlight)
{
    float x, y;
    EastPoint(5.0f, 0.0f, x, y);
    // Up to 8yd below the mouth, up to 3yd above it: the flight below and the one
    // above are out of reach.
    EXPECT_TRUE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, kEastZ - 7.5f));
    EXPECT_FALSE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, kEastZ - 8.5f));
    EXPECT_TRUE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, kEastZ + 2.5f));
    EXPECT_FALSE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, kEastZ + 3.5f));
}

TEST(DcStatueBreathTest, TheStopMarginKeepsAWaitingBotOffTheRim)
{
    float x, y;
    float const z = kEastZ - 2.0f;
    // Half a yard outside the side of the box: a walker crossing there is not hit,
    // but a bot that stopped there is one shuffle from being in it.
    EastPoint(5.0f, kHalfWidth + 0.5f, x, y);
    EXPECT_FALSE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, z));
    EXPECT_TRUE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, z, kStopMargin));
    // Past the margin it is safe ground for a stop.
    EastPoint(5.0f, kHalfWidth + kStopMargin + 0.5f, x, y);
    EXPECT_FALSE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, z, kStopMargin));
    EXPECT_EQ(StopHere(false), StopVerdict::Stop);
}

TEST(DcStatueBreathTest, SafeGroundIsAFewStepsUpTheStairs)
{
    // The statues breathe ACROSS the stairs, so a tank that must wait inside a breath
    // walks on along the stairs: from the middle of the flight, safe ground for a
    // stop is no more than the half width plus the margin away.
    float const z = kEastZ - 2.0f;
    float const midX = (kEastX + kWestX) / 2.0f, midY = (kEastY + kWestY) / 2.0f;
    EXPECT_TRUE(InBreath(kEastX, kEastY, kEastZ, kEastO, midX, midY, z, kStopMargin));
    float const upX = -std::sin(kEastO), upY = std::cos(kEastO);  // along the stairs
    float const step = kHalfWidth + kStopMargin + 0.5f;
    for (float const dir : {1.0f, -1.0f})
    {
        float const x = midX + dir * step * upX, y = midY + dir * step * upY;
        EXPECT_FALSE(InBreath(kEastX, kEastY, kEastZ, kEastO, x, y, z, kStopMargin));
        EXPECT_FALSE(InBreath(kWestX, kWestY, kWestZ, kWestO, x, y, z, kStopMargin));
    }
}

namespace
{
    // The first two flights, as rev_20261105_13 leaves them: pairs facing each other
    // across the stairs, a pair every ~9.7yd up the flight.
    Mouth const kFlight1[] = {
        {417.06f, 53.74f, 272.15f, 5.8469f}, {430.38f, 47.53f, 272.15f, 2.7053f},
        {413.21f, 44.79f, 277.58f, 5.8470f}, {426.04f, 38.81f, 277.58f, 2.7054f},
        {408.69f, 35.13f, 284.91f, 5.8467f}, {421.51f, 29.15f, 284.91f, 2.7051f},
    };
    constexpr std::size_t kFlight1N = sizeof(kFlight1) / sizeof(kFlight1[0]);
    Mouth const kFlight2[] = {
        {368.77f, -51.44f, 297.65f, 5.8464f}, {380.85f, -57.08f, 297.65f, 2.7048f},
        {365.00f, -59.19f, 302.31f, 5.8471f}, {377.34f, -64.94f, 302.31f, 2.7055f},
        {360.88f, -67.25f, 307.22f, 5.8462f}, {373.81f, -73.29f, 307.22f, 2.7046f},
    };
    constexpr std::size_t kFlight2N = sizeof(kFlight2) / sizeof(kFlight2[0]);

    // A flat floor at the height asked for.
    auto const kFlat = [](float, float, float zHint, float& z) { z = zHint; return true; };
    auto const kSeeAll = [](float, float, float) { return true; };

    // The first flight as a ramp: the bench's stuck follower stood on it at
    // (421.7, 53.3, 266.7), and the floor climbs ~5.5yd per pair of statues, along
    // the line from the first pair's mouths to the second's.
    bool Flight1Floor(float x, float y, float, float& z)
    {
        float const ux = -0.395f, uy = -0.919f;  // up the flight
        z = 266.7f + 0.557f * ((x - 421.7f) * ux + (y - 53.3f) * uy);
        return true;
    }

    float AheadOf(Mouth const& m, float x, float y)
    {
        return (x - m.x) * std::cos(m.o) + (y - m.y) * std::sin(m.o);
    }
}

TEST(DcStatueBreathTest, AFollowerJoinsALiveTankOnSafeGroundOnly)
{
    using M = FollowerMove;
    // Fighting, or not in a breath: the statue rule has nothing to say.
    EXPECT_EQ(FollowerInBreath(true, true, true, false), M::None);
    EXPECT_EQ(FollowerInBreath(false, false, true, false), M::None);
    // The tank is up and clear: join it.
    EXPECT_EQ(FollowerInBreath(false, true, true, false), M::CloseOnTank);
    // The tank died on the stairs, or stopped in a breath itself: joining it would
    // pile the party into the breath on its body. Leave by the short way instead.
    EXPECT_EQ(FollowerInBreath(false, true, false, false), M::StepOut);
    EXPECT_EQ(FollowerInBreath(false, true, false, true), M::StepOut);
    EXPECT_EQ(FollowerInBreath(false, true, true, true), M::StepOut);
}

TEST(DcStatueBreathTest, APartyCrossingTheStairsKeepsFollowing)
{
    // The tank walking up through a breath is the crossing the fix allows: the
    // follower behind it must not step off the flight.
    EXPECT_EQ(FollowerInBreath(false, true, true, true, /*tankMoving*/ true), FollowerMove::None);
    // A dead tank does not walk: step out.
    EXPECT_EQ(FollowerInBreath(false, true, false, true, true), FollowerMove::StepOut);
}

TEST(DcStatueBreathTest, NoRestNoTopOffInTheBreath)
{
    // The review's blocker: the drink/eat triggers outrank follow-tank, so the rest
    // itself must refuse the breath, as it refuses water.
    EXPECT_TRUE(MayRestHere(false, false));
    EXPECT_FALSE(MayRestHere(false, true));
    EXPECT_FALSE(MayRestHere(true, false));
}

TEST(DcStatueBreathTest, TheShortWayOutLeavesEveryBreathOfTheFlight)
{
    // From the live wipe spot, the ways out of all six breaths, nearest first.
    float const px = 374.83f, py = -62.14f, pz = 300.3f;
    ASSERT_TRUE(InAnyBreath(kFlight2, kFlight2N, px, py, pz, 0.0f));
    std::vector<SafePoint> const out = SafePointsFrom(kFlight2, kFlight2N, px, py, pz, kFlat);
    ASSERT_FALSE(out.empty());
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        EXPECT_FALSE(InAnyBreath(kFlight2, kFlight2N, out[i].x, out[i].y, out[i].z, kStopMargin));
        EXPECT_LE(out[i].d, kReach + 2.0f * kStopMargin);
        if (i)
            EXPECT_LE(out[i - 1].d, out[i].d);
    }
}

TEST(DcStatueBreathTest, NeverOutBehindTheStatue)
{
    // Two yards straight out of the east mouth: backwards is the shortest way out of
    // the box, and it is into the statue. Every way offered is in front of it.
    Mouth const& east = kFlight2[3];
    float const px = east.x + 2.0f * std::cos(east.o), py = east.y + 2.0f * std::sin(east.o);
    float const pz = east.z - 2.0f;
    std::vector<SafePoint> const out = SafePointsFrom(kFlight2, kFlight2N, px, py, pz, kFlat);
    ASSERT_FALSE(out.empty());
    for (SafePoint const& p : out)
        EXPECT_GE(AheadOf(east, p.x, p.y), 0.0f);
}

TEST(DcStatueBreathTest, TheStuckFollowerOnTheFirstFlightGetsAFloorLevelWayOut)
{
    // The bench's real block: (421.7, 53.3, 266.7), 1.6yd off the axis of the first
    // flight's west mouth and 5.4yd under it, refused four times when the way out
    // was aimed at the bot's own height on a ramp.
    float const px = 421.7f, py = 53.3f, pz = 266.7f;
    ASSERT_TRUE(InBreath(kFlight1[0].x, kFlight1[0].y, kFlight1[0].z, kFlight1[0].o, px, py, pz));
    std::vector<SafePoint> const out = SafePointsFrom(kFlight1, kFlight1N, px, py, pz, Flight1Floor);
    ASSERT_FALSE(out.empty());
    for (SafePoint const& p : out)
    {
        float floor = 0.0f;
        Flight1Floor(p.x, p.y, pz, floor);
        EXPECT_FLOAT_EQ(p.z, floor);  // aimed at the floor, not at the bot's height
        EXPECT_FALSE(InAnyBreath(kFlight1, kFlight1N, p.x, p.y, p.z, kStopMargin));
        EXPECT_GE(AheadOf(kFlight1[0], p.x, p.y), 0.0f);
    }
    // No floor anywhere (a ledge): nothing is offered, and the caller logs the block.
    auto const noFloor = [](float, float, float, float&) { return false; };
    EXPECT_TRUE(SafePointsFrom(kFlight1, kFlight1N, px, py, pz, noFloor).empty());
}

TEST(DcStatueBreathTest, OffTheFlightsNothingIsHot)
{
    // The Embryo's floor and the stairs' foot are not in any breath.
    EXPECT_FALSE(InAnyBreath(kFlight2, kFlight2N, 480.61f, -232.17f, 173.47f, kStopMargin));
    EXPECT_FALSE(InAnyBreath(kFlight2, kFlight2N, 374.83f, -62.14f, 285.0f, kStopMargin));
    // Not in a breath: no ways out are searched at all.
    EXPECT_TRUE(SafePointsFrom(kFlight2, kFlight2N, 330.0f, -10.0f, 300.0f, kFlat).empty());
}

TEST(DcStatueBreathTest, ARezzerCastsFromClearGroundInRangeOrWaits)
{
    // A body where the party died, on the second flight; the rezzer coming up.
    float const cx = 374.83f, cy = -62.14f, cz = 300.3f;
    float const bx = 369.0f, by = -55.0f;
    SafePoint p{};
    ASSERT_TRUE(SafeCastPoint(kFlight2, kFlight2N, bx, by, cx, cy, cz, 20.0f, kFlat, kSeeAll, p));
    EXPECT_FALSE(InAnyBreath(kFlight2, kFlight2N, p.x, p.y, p.z, kStopMargin));
    EXPECT_LE(std::hypot(std::hypot(p.x - cx, p.y - cy), p.z - cz), 20.0f);
    // Too short a reach to get out of the flight's breaths: no point, it waits.
    EXPECT_FALSE(SafeCastPoint(kFlight2, kFlight2N, bx, by, cx, cy, cz, 2.0f, kFlat, kSeeAll, p));
    // No sight of the body from anywhere clear: no point either.
    auto const blind = [](float, float, float) { return false; };
    EXPECT_FALSE(SafeCastPoint(kFlight2, kFlight2N, bx, by, cx, cy, cz, 20.0f, kFlat, blind, p));
}

TEST(DcStatueBreathTest, ARezzersRangeIsCountedAtTheFloorsHeight)
{
    // On the ramp of the first flight a point 19yd off in 2D can be 21yd off in 3D:
    // that one is out of a 20yd resurrect's reach and must not be chosen.
    float const cx = 421.7f, cy = 53.3f, cz = 266.7f;
    SafePoint p{};
    ASSERT_TRUE(SafeCastPoint(kFlight1, kFlight1N, 440.0f, 70.0f, cx, cy, cz, 20.0f, Flight1Floor, kSeeAll, p));
    float floor = 0.0f;
    Flight1Floor(p.x, p.y, cz, floor);
    EXPECT_FLOAT_EQ(p.z, floor);
    EXPECT_LE(std::hypot(std::hypot(p.x - cx, p.y - cy), p.z - cz), 20.0f);
    EXPECT_FALSE(InAnyBreath(kFlight1, kFlight1N, p.x, p.y, p.z, kStopMargin));
}

TEST(DcStatueBreathTest, NoLootingInTheBreathNorOfACorpseInIt)
{
    using V = LootVerdict;
    // Neither in a breath: loot as before.
    EXPECT_EQ(LootHere(false, false), V::Take);
    // A pack killed on the stairs: its corpse lies in the breath, its loot is given up.
    EXPECT_EQ(LootHere(false, true), V::Abandon);
    EXPECT_EQ(LootHere(true, true), V::Abandon);
    // The bot stands in a breath beside a corpse that is clear: not from here, later.
    EXPECT_EQ(LootHere(true, false), V::SkipForNow);
    // The live corpse spot of the wipe is in the breath; a step up the flight is not.
    EXPECT_TRUE(InAnyBreath(kFlight2, kFlight2N, 374.83f, -62.14f, 300.3f, 0.0f));
    EXPECT_FALSE(InAnyBreath(kFlight2, kFlight2N, 330.0f, -10.0f, 300.3f, 0.0f));
}

TEST(DcStatueBreathTest, TheTankNeverHoldsInTheBreath)
{
    using T = TankInBreath;
    // A move already in flight (its step out, or an escort leg) is left to run: not
    // re-aimed every tick, and no fresh glide launched on top of it.
    EXPECT_EQ(TankStep(/*moving*/ true, /*accepted*/ false), T::KeepGoing);
    // Standing in the breath with a way out accepted: it waits on arrival.
    EXPECT_EQ(TankStep(false, true), T::WaitThere);
    // Standing with no way off at all: walking on is the only other way off the stairs.
    EXPECT_EQ(TankStep(false, false), T::WalkOn);
}

TEST(DcStatueBreathTest, TheRezzerWalksToItsCastPointCastsThereOrWaits)
{
    using R = RezByStatues;
    EXPECT_EQ(RezStep(true, 12.0f), R::WalkToPoint);
    EXPECT_EQ(RezStep(true, 1.0f), R::Cast);
    // No clear point in range: wait clear of the breath, never the old walk-in.
    EXPECT_EQ(RezStep(false, 0.0f), R::WaitSafe);
}

TEST(DcStatueBreathTest, ACampSlotInTheBreathMovesToSafeFloor)
{
    using C = CampSlot;
    EXPECT_EQ(CampSlotChoice(false, false), C::Slot);
    EXPECT_EQ(CampSlotChoice(true, true), C::SafePoint);
    EXPECT_EQ(CampSlotChoice(true, false), C::NoHold);
}

TEST(DcStatueBreathTest, TheFlightAboveIsNotTheSameFloor)
{
    // The first flight climbs 5.4yd over the 9.7yd between two pairs: same floor.
    EXPECT_TRUE(SameFloor(266.7f, 272.1f, 9.7f));
    // 6yd up at 2yd off is the flight above (or a ledge), not a step along this one.
    EXPECT_FALSE(SameFloor(266.7f, 272.7f, 2.0f));
    // A ramp floor offered as a way out never fails the test it was built for.
    float const px = 421.7f, py = 53.3f, pz = 266.7f;
    // A floor that jumps 7yd up a yard off (the next flight over the bot's head) is
    // never offered as a way out.
    auto const upstairs = [](float, float, float zHint, float& z) { z = zHint + 7.0f; return true; };
    for (SafePoint const& p : SafePointsFrom(kFlight1, kFlight1N, px, py, pz, upstairs))
        EXPECT_TRUE(SameFloor(pz, p.z, p.d));
}

TEST(DcStatueBreathTest, InAFightEveryBotStepsOutOfTheBreath)
{
    // The bench's death: a healer casting in the breath, in a fight, three hits in
    // a second. In a fight every bot in a breath steps out, tank included.
    EXPECT_TRUE(VacateInFight(true, true, true, true));
    // Out of a fight the follow/advance guards own it; out of a breath, nothing.
    EXPECT_FALSE(VacateInFight(true, false, true, true));
    EXPECT_FALSE(VacateInFight(true, true, false, true));
    // Rooted or stunned: do not claim the tick from what might free it.
    EXPECT_FALSE(VacateInFight(true, true, true, false));
    EXPECT_FALSE(VacateInFight(false, true, true, true));
}

TEST(DcStatueBreathTest, AHealerStandingStillBetweenTwoStatuesStepsOut)
{
    // The bench's second death, on the third flight: a healer out of combat,
    // standing still at (321.3, -167.7) between the statues at (314.0, -161.0)
    // and (332.1, -169.4), hit three times in two seconds: inside both boxes
    // (2.81yd and 2.86yd off the axes, of 3.0), so the guards saw her; nothing
    // that runs while a bot stands still out of a fight acted on it.
    EXPECT_TRUE(InBreath(314.017f, -161.015f, 337.24f, 5.847f, 321.434f, -167.569f, 333.0f, 0.0f));
    EXPECT_TRUE(InBreath(332.126f, -169.393f, 337.24f, 2.734f, 321.276f, -167.824f, 333.0f, 0.0f));
    // Standing still out of a fight: steps out. Crossing with the party: left to
    // the follow guard. In a fight: steps out, moving or not.
    EXPECT_TRUE(VacateBreath(true, false, /*moving*/ false, true, true));
    EXPECT_FALSE(VacateBreath(true, false, /*moving*/ true, true, true));
    EXPECT_TRUE(VacateBreath(true, true, /*moving*/ true, true, true));
    EXPECT_FALSE(VacateBreath(true, false, false, /*inBreath*/ false, true));
    EXPECT_FALSE(VacateBreath(true, false, false, true, /*canMove*/ false));
    EXPECT_FALSE(VacateBreath(false, false, false, true, true));
}

// Road on the bench, after the exit landed: the big volleys hit the four followers
// at once, standing on ONE point (run 081431-2: three of them at (417.0, 33.3)
// on the first flight; run 083418-3: all four at (373.6, -51.8) on the second).
// One point for all is the scout-lag crumb behind the stopped tank. A hold point in
// a breath is moved to safe floor, clear of every box; a clear one is kept.
TEST(DcStatueBreathTest, TheFollowersHoldPointBehindAStoppedTankIsNeverInABreath)
{
    struct Case { Mouth const* m; std::size_t n; float x, y, z; };
    for (Case const& c : {Case{kFlight1, kFlight1N, 417.0f, 33.3f, 277.3f},
                          Case{kFlight2, kFlight2N, 373.6f, -51.8f, 291.1f}})
    {
        ASSERT_TRUE(InAnyBreath(c.m, c.n, c.x, c.y, c.z, 0.0f)) << c.x << "," << c.y;
        float x = c.x, y = c.y, z = c.z;
        EXPECT_EQ(SafeHoldFrom(c.m, c.n, x, y, z, kFlat), HoldPoint::Moved) << c.x << "," << c.y;
        EXPECT_FALSE(InAnyBreath(c.m, c.n, x, y, z, 0.0f)) << "moved to " << x << "," << y;
        EXPECT_LT(std::hypot(x - c.x, y - c.y), 15.0f) << "a short step, not across the stairs";
    }
    // Clear ground is kept as it is.
    float x = 400.0f, y = 80.0f, z = 266.0f;
    ASSERT_FALSE(InAnyBreath(kFlight1, kFlight1N, x, y, z, 0.0f));
    EXPECT_EQ(SafeHoldFrom(kFlight1, kFlight1N, x, y, z, kFlat), HoldPoint::Keep);
    EXPECT_EQ(x, 400.0f);
    // No safe floor anywhere near: not held there.
    auto const noFloor = [](float, float, float, float&) { return false; };
    x = 373.6f; y = -51.8f; z = 291.1f;
    EXPECT_EQ(SafeHoldFrom(kFlight2, kFlight2N, x, y, z, noFloor), HoldPoint::NoHold);
}

// ---- The trap's cycle ----
namespace
{
    // The 18 statues as the world database spawns them (creature 162975, map 937):
    // the trap measures from this home position.
    Mouth const kRoadStatues[] = {
        {415.247f, 54.585f, 270.15f, 5.8469f},   {432.193f, 46.685f, 270.15f, 2.7053f},
        {411.397f, 45.635f, 275.58f, 5.847f},    {427.853f, 37.965f, 275.58f, 2.7054f},
        {406.878f, 35.976f, 282.91f, 5.8467f},   {423.322f, 28.304f, 282.91f, 2.7051f},
        {366.958f, -50.594f, 295.65f, 5.8464f},  {382.662f, -57.926f, 295.65f, 2.7048f},
        {363.187f, -58.345f, 300.31f, 5.8471f},  {379.153f, -65.785f, 300.31f, 2.7055f},
        {359.068f, -66.404f, 305.22f, 5.8462f},  {375.622f, -74.136f, 305.22f, 2.7046f},
        {318.178f, -151.774f, 330.326f, 5.79076f}, {336.038f, -160.084f, 330.47f, 2.7497f},
        {314.017f, -161.015f, 337.24f, 5.847f},  {332.126f, -169.393f, 337.24f, 2.73399f},
        {309.057f, -170.215f, 344.22f, 5.8469f}, {328.205f, -179.261f, 344.22f, 2.65152f},
    };
    constexpr std::size_t kRoadStatuesN = sizeof(kRoadStatues) / sizeof(kRoadStatues[0]);

    // Every Venom Trap hit of the bench's first Road run on the build with the
    // diagnostic (tr-20261219-093646-1): where the bot stood, and the wall clock.
    struct TrapHit
    {
        float x, y, z;
        long long t;
    };
    TrapHit const kRun093646Hits[] = {
        {421.8f, 53.5f, 266.5f, 1797670265859LL}, {421.0f, 50.0f, 267.7f, 1797670266368LL},
        {419.1f, 43.1f, 271.8f, 1797670270853LL}, {419.2f, 43.4f, 271.6f, 1797670270853LL},
        {419.4f, 43.6f, 271.4f, 1797670270853LL}, {419.1f, 43.0f, 271.8f, 1797670271364LL},
        {417.9f, 40.2f, 273.5f, 1797670271364LL}, {418.0f, 40.5f, 273.3f, 1797670271364LL},
        {418.1f, 40.7f, 273.2f, 1797670271364LL}, {417.8f, 40.2f, 273.6f, 1797670271879LL},
        {417.9f, 39.4f, 273.9f, 1797670271879LL}, {417.8f, 39.4f, 274.0f, 1797670271879LL},
        {418.1f, 39.6f, 273.8f, 1797670272379LL}, {418.4f, 39.8f, 273.6f, 1797670272379LL},
        {418.6f, 39.7f, 273.7f, 1797670272379LL}, {418.3f, 39.3f, 273.9f, 1797670272885LL},
        {418.2f, 39.1f, 274.0f, 1797670273387LL}, {378.5f, -55.3f, 291.7f, 1797670333870LL},
        {376.9f, -58.3f, 293.7f, 1797670334381LL}, {374.4f, -63.0f, 296.8f, 1797670339374LL},
        {374.4f, -63.1f, 296.8f, 1797670339374LL}, {372.9f, -65.8f, 298.6f, 1797670339884LL},
        {372.9f, -65.8f, 298.6f, 1797670339885LL}, {375.0f, -61.9f, 296.1f, 1797670341408LL},
    };

    // Does a statue whose box holds the hit (0.5yd of position slack: the line is
    // written a tick after the damage) burn at that moment, with the game clock
    // started `bootMs` (epoch) ago?
    bool HitExplained(TrapHit const& h, long long bootMs, Rank const* ranks)
    {
        uint64_t const gameMs = static_cast<uint64_t>(h.t - bootMs);
        for (std::size_t i = 0; i < kRoadStatuesN; ++i)
        {
            Mouth const& m = kRoadStatues[i];
            if (InBreath(m.x, m.y, m.z, m.o, h.x, h.y, h.z, 0.5f) && BurningAt(ranks[i], gameMs, 100))
                return true;
        }
        return false;
    }
}

TEST(DcStatueBreathTest, EachFlightBreathesInThreeLevelsFromTheBottomUp)
{
    // Each flight: three pairs, three heights, the bottom pair first.
    for (std::size_t i = 0; i < kRoadStatuesN; ++i)
    {
        Rank const r = RankOf(kRoadStatues, kRoadStatuesN, i);
        EXPECT_EQ(r.levels, 3u) << i;
        EXPECT_EQ(r.level, (i % 6) / 2) << i;
        EXPECT_EQ(CycleMs(r), 22500u) << i;
    }
    // Level 1: burns from 5.5s to 10s of each 22.5s cycle.
    Rank const mid{3, 1};
    EXPECT_FALSE(BurningAt(mid, 5499));
    EXPECT_TRUE(BurningAt(mid, 5500));
    EXPECT_TRUE(BurningAt(mid, 9999));
    EXPECT_FALSE(BurningAt(mid, 10000));
    EXPECT_TRUE(BurningAt(mid, 22500 * 1000ULL + 6000));
}

// The proof the formula is the server's: one boot time places EVERY hit of the
// bench run inside the burn of a statue whose box held the bot, and the hits span
// two flights and several levels, so a wrong level or cycle would not fit.
TEST(DcStatueBreathTest, EveryHitOfTheBenchRunFallsInItsStatuesBurn)
{
    Rank ranks[kRoadStatuesN];
    for (std::size_t i = 0; i < kRoadStatuesN; ++i)
        ranks[i] = RankOf(kRoadStatues, kRoadStatuesN, i);
    long long const firstHit = kRun093646Hits[0].t;
    // The hits logged inside a box (a line is written a tick late, maybe out of it).
    std::vector<TrapHit> boxed;
    for (TrapHit const& h : kRun093646Hits)
        for (std::size_t i = 0; i < kRoadStatuesN; ++i)
            if (InBreath(kRoadStatues[i].x, kRoadStatues[i].y, kRoadStatues[i].z, kRoadStatues[i].o, h.x, h.y,
                         h.z, 0.5f))
            {
                boxed.push_back(h);
                break;
            }
    ASSERT_GE(boxed.size(), 20u);
    int fits = 0;
    // The boot time only matters modulo the cycle: try every phase, 10ms apart.
    for (long long off = 0; off < 22500; off += 10)
    {
        long long const boot = firstHit - 10'000'000LL - off;
        bool all = true;
        for (TrapHit const& h : boxed)
            if (!HitExplained(h, boot, ranks))
            {
                all = false;
                break;
            }
        fits += all ? 1 : 0;
    }
    // A narrow band of boot phases fits (the burns are 4.5s, the hits spread over
    // 75s and two flights); a wrong formula would fit none, a meaningless one all.
    EXPECT_GT(fits, 0);
    EXPECT_LT(fits, 400) << "fits too many phases: the check proves nothing";
}

TEST(DcStatueBreathTest, TheFileCrossesOnlyWhenItsLastMemberClearsBeforeTheBreath)
{
    Rank const ranks[] = {{3, 1}};
    // One box 4 to 10yd ahead; a 24yd file at 7yd/s: the last one is through at
    // (10 + 24) / 7 = 4.9s, plus the 0.5s margin.
    std::vector<Band> const bands = {{0, 4.0f, 10.0f}};
    // Just after the level's burn ends (10s): clear until 28s.
    EXPECT_TRUE(ClearToGo(bands, ranks, 10000, 24.0f, 7.0f));
    // 1s before the burn (4.5s): the head would still be in the box as it starts.
    EXPECT_FALSE(ClearToGo(bands, ranks, 4500, 0.0f, 7.0f));
    // 4.5s before the next burn (1s into the next cycle): the head is through in
    // 1.9s, but the last of a 24yd file (4.9s) is not.
    EXPECT_TRUE(ClearToGo(bands, ranks, 22500 + 1000, 0.0f, 7.0f));
    EXPECT_FALSE(ClearToGo(bands, ranks, 22500 + 1000, 24.0f, 7.0f));
    // During the burn: wait.
    EXPECT_FALSE(ClearToGo(bands, ranks, 7000, 0.0f, 7.0f));

    EXPECT_EQ(CrossingGate(true, true, 0), CrossGate::Go);
    EXPECT_EQ(CrossingGate(true, false, 3000), CrossGate::Wait);  // the party first
    EXPECT_EQ(CrossingGate(false, true, 24000), CrossGate::Wait);
    EXPECT_EQ(CrossingGate(false, true, kMaxCrossWaitMs), CrossGate::GiveUp);  // never stuck
}

TEST(DcStatueBreathTest, ARouteUpTheFirstFlightCrossesItsThreeBandsInOrder)
{
    struct P
    {
        float x, y, z;
    };
    // Up the middle of the first flight, from below the bottom pair to above the
    // top one (the stairs' centre line between the facing statues).
    P const route[] = {{425.0f, 60.0f, 266.0f}, {415.5f, 31.0f, 284.0f}};
    std::vector<Band> const bands = BandsAlong(kRoadStatues, kRoadStatuesN, route, 2);
    ASSERT_GE(bands.size(), 3u);
    for (std::size_t i = 1; i < bands.size(); ++i)
        EXPECT_GE(bands[i].enter, bands[i - 1].enter);
    for (Band const& b : bands)
    {
        EXPECT_LT(b.mouth, 6u) << "only the first flight's statues";
        EXPECT_GE(b.exit, b.enter);
    }
    // Nothing on a route that stays below the flight.
    P const below[] = {{440.0f, 80.0f, 262.0f}, {445.0f, 90.0f, 262.0f}};
    EXPECT_TRUE(BandsAlong(kRoadStatues, kRoadStatuesN, below, 2).empty());
}

// A spline window over two flights never clears at one moment (the flights are
// ~100yd apart on one clock): the gate keeps the first flight, or its first pair.
TEST(DcStatueBreathTest, TheCrossingWaitsForTheFirstFlightOnly)
{
    struct P
    {
        float x, y, z;
    };
    Rank ranks[kRoadStatuesN];
    for (std::size_t i = 0; i < kRoadStatuesN; ++i)
        ranks[i] = RankOf(kRoadStatues, kRoadStatuesN, i);
    // Up the first flight, then on to the top of the second.
    P const route[] = {{425.0f, 60.0f, 266.0f}, {415.5f, 31.0f, 284.0f}, {375.0f, -45.0f, 292.0f},
                       {367.0f, -71.0f, 307.0f}};
    std::vector<Band> const bands = BandsAlong(kRoadStatues, kRoadStatuesN, route, 4);
    bool secondFlight = false;
    for (Band const& b : bands)
        secondFlight |= b.mouth >= 6;
    ASSERT_TRUE(secondFlight);
    for (float file : {0.0f, 17.0f})
    {
        std::vector<Band> const gate = GateBands(bands, kRoadStatues, ranks, 1000, file, 7.0f);
        ASSERT_FALSE(gate.empty());
        for (Band const& b : gate)
            EXPECT_LT(b.mouth, 6u) << "file " << file;
        // Whatever it kept, some moment in the next cycle clears it: never a
        // 25s give-up for want of a window.
        EXPECT_TRUE(ClearSometime(gate, ranks, 1000, file, 7.0f)) << "file " << file;
    }
    // A lone bot clears the whole flight between two waves.
    std::vector<Band> flight;
    for (Band const& b : bands)
        if (b.mouth < 6)
            flight.push_back(b);
    EXPECT_TRUE(ClearSometime(flight, ranks, 0, 0.0f, 7.0f));
}

// The healer of the bench's second Road run on this build (tr-20261219-111359-2)
// stood at (418.5,39.2,273.9), in the middle pair's box, casting heal after heal
// out of combat, and died there: a hit in a box breaks the cast off.
TEST(DcStatueBreathTest, ACastInABreathIsBrokenOffUnlessAnAllyIsDying)
{
    bool boxed = false;
    for (std::size_t i = 0; i < kRoadStatuesN && !boxed; ++i)
        boxed = InBreath(kRoadStatues[i].x, kRoadStatues[i].y, kRoadStatues[i].z, kRoadStatues[i].o, 418.5f,
                         39.2f, 273.9f, 0.0f);
    ASSERT_TRUE(boxed) << "the healer's place is in a box";
    EXPECT_TRUE(BreakCastInBreath(true, true, false, 15.0f));   // her case: break off
    EXPECT_TRUE(BreakCastInBreath(true, true, true, 15.0f));    // too low to stay for anyone
    EXPECT_FALSE(BreakCastInBreath(true, true, true, 80.0f));   // an ally dying, she can take it
    EXPECT_FALSE(BreakCastInBreath(true, false, false, 15.0f)); // out of the box: cast on
    EXPECT_FALSE(BreakCastInBreath(false, true, false, 15.0f)); // nothing to break
}

// The bench's 19-hit volley: four followers waiting at the bottom pair's edge,
// let through the breath the moment the tank engaged above the stairs.
TEST(DcStatueBreathTest, InAFightAFollowerHoldsAtABreathingBoxOnlyBriefly)
{
    Rank const ranks[] = {{3, 0}};
    std::vector<Band> const bands = {{0, 2.0f, 8.0f}};
    // Mid-burn (2s into the bottom level's 4.5s): it opens within 5s.
    uint32_t const opens = OpensInMs(bands, ranks, 2000, 0.0f, 7.0f, kFightHoldOpensMs);
    EXPECT_GT(opens, 0u);
    EXPECT_LE(opens, kFightHoldOpensMs);
    EXPECT_TRUE(HoldInFight(true, false, 90.0f, opens, 0));
    EXPECT_FALSE(HoldInFight(true, true, 90.0f, opens, 0));      // hit: fight back
    EXPECT_FALSE(HoldInFight(true, false, 35.0f, opens, 0));     // the tank needs help
    EXPECT_FALSE(HoldInFight(true, false, 90.0f, opens, 6000));  // held long enough
    EXPECT_FALSE(HoldInFight(false, false, 90.0f, opens, 0));    // no fight: the crossing gate's job
    // Clear now: go.
    EXPECT_EQ(OpensInMs(bands, ranks, 10000, 0.0f, 7.0f, kFightHoldOpensMs), 0u);
    EXPECT_FALSE(HoldInFight(true, false, 90.0f, 0, 0));
}

// Registered in both engines next to the way out, like it.
TEST(DcStatueBreathTest, TheFightHoldIsRegisteredInBothEngines)
{
    std::string here = __FILE__;
    for (char& c : here)
        if (c == '\\')
            c = '/';
    std::ifstream in(here.substr(0, here.rfind("/t/")) + "/src/Ai/Dungeon/DungeonClear/Strategy/DungeonClearStrategy.cpp",
                     std::ios::binary);
    ASSERT_TRUE(in.good());
    std::string const text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::size_t n = 0;
    for (std::size_t at = text.find("\"dungeon clear road breath hold\", DcRel::RoadBreathHold"); at != std::string::npos;
         at = text.find("\"dungeon clear road breath hold\", DcRel::RoadBreathHold", at + 1))
        ++n;
    EXPECT_EQ(n, 2u);
}

// Exe bench, Road run 1 with the crossing gate: three followers let through on
// "crossing now" were caught 3.7s (two) and 4.7s (one) later in the third flight's
// middle box, 26-32yd behind the tank. Each case: the box along the bot's line to
// the tank, and when its burn began after the go. The full-speed reckoning let
// them go; the follower's reckoning holds them.
TEST(DcStatueBreathTest, AFollowerIsReckonedSlowerThanItsRunSpeed)
{
    Rank const ranks[] = {{3, 1}};  // a middle pair: burns 5.5s to 10s of the cycle
    struct Case
    {
        float enter, exit;
        uint32_t burnAfterMs;
    };
    Case const cases[] = {{15.0f, 21.0f, 3700}, {14.5f, 20.5f, 3700}, {13.0f, 20.0f, 3700}};
    for (Case const& c : cases)
    {
        std::vector<Band> const bands = {{0, c.enter, c.exit}};
        uint64_t const go = 5500 - c.burnAfterMs;
        EXPECT_TRUE(ClearToGo(bands, ranks, go, 0.0f, 7.0f)) << c.enter << ": the old reckoning let it go";
        EXPECT_FALSE(ClearToGo(bands, ranks, go, 0.0f, 7.0f * kFollowerSpeedShare, kFollowerMarginMs))
            << c.enter << ": the follower's reckoning holds it";
    }
}

// The slower reckoning must not close the window: the first flight crossed whole
// still has a moment every cycle, for a lone follower and for a 24yd file.
TEST(DcStatueBreathTest, TheSlowerReckoningStillLeavesAWindowEveryCycle)
{
    Rank ranks[kRoadStatuesN];
    for (std::size_t i = 0; i < kRoadStatuesN; ++i)
        ranks[i] = RankOf(kRoadStatues, kRoadStatuesN, i);
    struct P
    {
        float x, y, z;
    };
    P const route[] = {{425.0f, 60.0f, 266.0f}, {415.5f, 31.0f, 284.0f}};
    std::vector<Band> const bands = BandsAlong(kRoadStatues, kRoadStatuesN, route, 2);
    ASSERT_GE(bands.size(), 4u);
    for (float file : {0.0f, 24.0f})
        for (uint64_t start = 0; start < 22500; start += 1500)
            EXPECT_TRUE(ClearSometime(bands, ranks, start, file, 7.0f * kFollowerSpeedShare, kFollowerMarginMs))
                << "file " << file << " from " << start;
}

// The tank's 25s give-up counts time at the box's edge only: a 10s loot in the
// middle of a wait (no poll) pushes the start on.
TEST(DcStatueBreathTest, AWaitDoesNotCountTheTimeNobodyAskedIt)
{
    EXPECT_EQ(WaitStartAfterGap(1000, 500), 1000u);     // polled as usual
    EXPECT_EQ(WaitStartAfterGap(1000, 3000), 1000u);
    EXPECT_EQ(WaitStartAfterGap(1000, 10000), 10000u);  // a 10s loot: 9s off
}

// The way out of a breath must run whoever owns the generic ground hazards: CoA
// Combat's guard (A5) has no entry for Road's statues, and with it built in every
// node under `#if !DC_MODULE_OWNS_GROUND_HAZARDS` is compiled out. Read the
// strategy source and require the Road node in BOTH engines, outside every #if,
// and its trigger and action creators outside every #if too.
namespace
{
    std::string ReadSource(std::string const& rel)
    {
        std::string here = __FILE__;
        for (char& c : here)
            if (c == '\\')
                c = '/';
        std::string const root = here.substr(0, here.rfind("/t/"));
        std::ifstream in(root + "/" + rel, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }

    // For each line containing `needle`, the #if depth there (0 = unconditional),
    // and which of the two InitTriggers bodies it sits in (by the last one seen).
    struct Hit { int depth; std::string fn; };
    std::vector<Hit> Hits(std::string const& src, std::string const& needle)
    {
        std::vector<Hit> out;
        std::istringstream in(src);
        std::string line, fn;
        int depth = 0;
        while (std::getline(in, line))
        {
            std::size_t const b = line.find_first_not_of(" \t");
            std::string const t = b == std::string::npos ? "" : line.substr(b);
            if (t.rfind("#if", 0) == 0)
                ++depth;
            else if (t.rfind("#endif", 0) == 0)
                --depth;
            if (t.rfind("void ", 0) == 0 && t.find("::InitTriggers(") != std::string::npos)
                fn = t.substr(5, t.find("::") - 5);
            if (line.find(needle) != std::string::npos)
                out.push_back({depth, fn});
        }
        return out;
    }
}

TEST(DcStatueBreathTest, TheRoadVacateIsRegisteredInBothEnginesWhateverTheModuleOwns)
{
    std::string const strat = ReadSource("src/Ai/Dungeon/DungeonClear/Strategy/DungeonClearStrategy.cpp");
    ASSERT_FALSE(strat.empty()) << "strategy source not found next to " << __FILE__;
    std::set<std::string> engines;
    for (Hit const& h : Hits(strat, "NextAction(\"dungeon clear road breath vacate\""))
    {
        EXPECT_EQ(h.depth, 0) << "the Road node sits under an #if in " << h.fn;
        if (h.depth == 0)
            engines.insert(h.fn);
    }
    EXPECT_EQ(engines, (std::set<std::string>{"DungeonClearStrategy", "DungeonClearCombatStrategy"}));

    for (char const* ctx : {"src/Ai/Dungeon/DungeonClear/DungeonClearTriggerContext.h",
                            "src/Ai/Dungeon/DungeonClear/DungeonClearActionContext.h"})
    {
        std::vector<Hit> const hits = Hits(ReadSource(ctx), "creators[\"dungeon clear road breath vacate\"]");
        ASSERT_EQ(hits.size(), 1u) << ctx;
        // The context headers carry an include guard: one level is the file itself.
        EXPECT_LE(hits[0].depth, 1) << ctx << ": the creator sits under an #if";
    }
}
