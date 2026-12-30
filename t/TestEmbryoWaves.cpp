/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

// Road to De Other Side's Chimeric Embryo: the poison waves of his egg phase.
// The kernel's hit test is the boss script's own; these pin that the hold radius
// is out of every wave's reach, and the walk in.

#include "gtest/gtest.h"

#include <cmath>

#include "Ai/Dungeon/DungeonClear/Util/DcEmbryoWavesDecision.h"

namespace E = DcEmbryoWaves;

namespace
{
    constexpr float kPi = 3.14159265f;
}

// The script moves each wave on a 24-point spline around the middle, facing its
// way of travel. Sweep every position along every segment and every point inside
// HOLD: none is ever hit.
TEST(DcEmbryoWavesTest, NoWaveReachesInsideTheHoldRadius)
{
    constexpr int kPoints = 24;
    for (int i = 0; i < kPoints; ++i)
    {
        float const a0 = -2.0f * kPi * i / kPoints;
        float const a1 = -2.0f * kPi * (i + 1) / kPoints;
        float const x0 = E::ORBIT_RADIUS * std::cos(a0), y0 = E::ORBIT_RADIUS * std::sin(a0);
        float const x1 = E::ORBIT_RADIUS * std::cos(a1), y1 = E::ORBIT_RADIUS * std::sin(a1);
        float const facing = std::atan2(y1 - y0, x1 - x0);
        for (int s = 0; s <= 10; ++s)
        {
            float const bx = x0 + (x1 - x0) * s / 10.0f;
            float const by = y0 + (y1 - y0) * s / 10.0f;
            for (float r = 0.0f; r <= E::HOLD; r += 0.25f)
                for (int k = 0; k < 72; ++k)
                {
                    float const t = 2.0f * kPi * k / 72;
                    ASSERT_FALSE(E::OnWave(bx, by, facing, r * std::cos(t), r * std::sin(t)))
                        << "wave at (" << bx << ", " << by << ") hits r=" << r;
                }
        }
    }
}

// ...and the band it sweeps is real: a member standing on the orbit is hit when
// a wave passes, which is what the report saw.
TEST(DcEmbryoWavesTest, AMemberOnTheOrbitIsHit)
{
    EXPECT_TRUE(E::OnWave(E::ORBIT_RADIUS, 0.0f, kPi / 2.0f, E::ORBIT_RADIUS, 3.0f));   // ahead
    EXPECT_TRUE(E::OnWave(E::ORBIT_RADIUS, 0.0f, kPi / 2.0f, E::ORBIT_RADIUS, -3.0f));  // behind
    EXPECT_TRUE(E::OnWave(E::ORBIT_RADIUS, 0.0f, kPi / 2.0f, E::ORBIT_RADIUS + 4.0f, 0.0f));
    EXPECT_FALSE(E::OnWave(E::ORBIT_RADIUS, 0.0f, kPi / 2.0f, E::ORBIT_RADIUS, 7.0f));
    EXPECT_FALSE(E::OnWave(E::ORBIT_RADIUS, 0.0f, kPi / 2.0f, E::ORBIT_RADIUS, -5.0f));
}

TEST(DcEmbryoWavesTest, AMemberInsideTheHoldRadiusStays)
{
    EXPECT_FALSE(E::Decide(E::ARENA_X + 7.9f, E::ARENA_Y, E::ARENA_X, E::ARENA_Y, false).walk);
    EXPECT_FALSE(E::Decide(E::ARENA_X, E::ARENA_Y, E::ARENA_X, E::ARENA_Y, false).walk);
}

TEST(DcEmbryoWavesTest, AMemberInTheBandWalksInOnItsOwnSide)
{
    E::Verdict const v = E::Decide(E::ARENA_X, E::ARENA_Y - 15.0f, E::ARENA_X, E::ARENA_Y, false);
    ASSERT_TRUE(v.walk);
    EXPECT_NEAR(v.x, E::ARENA_X, 0.01f);
    EXPECT_NEAR(v.y, E::ARENA_Y - E::AIM, 0.01f);
}

TEST(DcEmbryoWavesTest, AWalkInFlightRunsToArrival)
{
    // Past ARRIVE but inside HOLD: a member at rest stays, a walking one goes on.
    float const x = E::ARENA_X + (E::ARRIVE + E::HOLD) / 2.0f;
    EXPECT_FALSE(E::Decide(x, E::ARENA_Y, E::ARENA_X, E::ARENA_Y, false).walk);
    EXPECT_TRUE(E::Decide(x, E::ARENA_Y, E::ARENA_X, E::ARENA_Y, true).walk);
    // ...and stops once inside ARRIVE.
    EXPECT_FALSE(E::Decide(E::ARENA_X + E::ARRIVE - 0.1f, E::ARENA_Y, E::ARENA_X, E::ARENA_Y, true).walk);
}
