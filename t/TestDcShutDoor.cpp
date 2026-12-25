/*
 * mod-dungeon-clear — TestDcShutDoor.cpp
 */

#include "Ai/Dungeon/DungeonClear/Util/DcShutDoor.h"

#include "gtest/gtest.h"

#include <string>

using namespace DcShutDoor;

namespace
{
    constexpr float BAND = 8.0f, FLOOR = 6.0f;

    // Down a hall, through a doorway at 20yd, to a mob at 40yd.
    std::vector<G3D::Vector3> const HALL{{0.0f, 0.0f, 0.0f}, {15.0f, 0.0f, 0.0f}, {25.0f, 0.0f, 0.0f}, {40.0f, 0.0f, 0.0f}};

    bool AtTheDoorway(G3D::Vector3 const& a, G3D::Vector3 const& b) { return a.x <= 20.0f && b.x >= 20.0f; }
    bool Never(G3D::Vector3 const&, G3D::Vector3 const&) { return false; }

    Door const* Through(std::vector<Door> const& doors) { return Crossed(HALL, true, doors, BAND, FLOOR, AtTheDoorway); }
}

TEST(DcShutDoor, TheWalkThroughAShutDoorNamesIt)
{
    std::vector<Door> const doors{{20.0f, 6.0f, 0.0f, 1}, {20.0f, 1.0f, 0.0f, 2}};
    Door const* const door = Through(doors);
    ASSERT_NE(door, nullptr);
    EXPECT_EQ(door->entry, 2u);
}

TEST(DcShutDoor, ADoorBesideTheWalkOrOnAnotherFloorIsNotInTheWay)
{
    EXPECT_EQ(Through({}), nullptr);
    EXPECT_EQ(Through({{20.0f, 9.0f, 0.0f, 1}}), nullptr);
    EXPECT_EQ(Through({{20.0f, 0.0f, 12.0f, 1}}), nullptr);
    // Near the walk, but nothing cuts it there.
    EXPECT_EQ(Through({{38.0f, 5.0f, 0.0f, 1}}), nullptr);
    EXPECT_EQ(Crossed(HALL, true, {{20.0f, 0.0f, 0.0f, 1}}, BAND, FLOOR, Never), nullptr);
}

TEST(DcShutDoor, AStraightLineWithNoMeshUnderItSaysNothing)
{
    EXPECT_EQ(Crossed(HALL, false, {{20.0f, 0.0f, 0.0f, 1}}, BAND, FLOOR, AtTheDoorway), nullptr);
}

TEST(DcShutDoor, TheLogSaysEachThingOnce)
{
    Said said;
    EXPECT_TRUE(said.Mob(7));
    EXPECT_FALSE(said.Mob(7));
    EXPECT_TRUE(said.Mob(8));
    EXPECT_TRUE(said.Nobody(1000));
    EXPECT_FALSE(said.Nobody(4000));
    said.Somebody();
    EXPECT_TRUE(said.Nobody(8000));
}

TEST(DcShutDoor, AStuckTankDoesNotLookAgainOnEveryTick)
{
    Said said;
    EXPECT_FALSE(said.TooSoon(1000));
    said.Nobody(1000);
    EXPECT_TRUE(said.TooSoon(1000 + Said::AGAIN_MS - 1));
    EXPECT_FALSE(said.TooSoon(1000 + Said::AGAIN_MS));
    said.Nobody(4000);
    said.Somebody();
    EXPECT_FALSE(said.TooSoon(4001));
}

namespace
{
    // Mobs nearest first: S behind a shut door, F on this side, N with no way to it.
    // Neighbours in `packs` with the same letter stand together ('.' stands alone).
    Pick Among(std::string const& mobs, std::string const& packs, std::size_t budget, int* looks = nullptr)
    {
        return Nearest(
            mobs.size(), budget,
            [&](std::size_t i)
            {
                if (looks)
                    ++*looks;
                return mobs[i] == 'F' ? Look::Free : mobs[i] == 'S' ? Look::Shut : Look::NoWay;
            },
            [&](std::size_t i, std::size_t j) { return packs[i] != '.' && packs[i] == packs[j]; });
    }
}

TEST(DcShutDoor, ABigPackBehindTheDoorDoesNotHideTheMobOnThisSide)
{
    int looks = 0;
    Pick const pick = Among("SSSSSSSSSF", "aaaaaaaaa.", 8, &looks);
    EXPECT_EQ(pick.index, 9u);
    EXPECT_FALSE(pick.gaveUp);
    EXPECT_EQ(looks, 2);
}

TEST(DcShutDoor, AMobSeenThroughAGrateIsStillLookedAt)
{
    EXPECT_EQ(Among("SF", "aa", 8).index, 1u);
    // The one that stands alone goes first.
    EXPECT_EQ(Among("SFF", "aa.", 8).index, 2u);
}

TEST(DcShutDoor, NobodyOnThisSideAndGivingUpAreNotTheSame)
{
    Pick const nobody = Among("SNS", "...", 8);
    EXPECT_EQ(nobody.index, SIZE_MAX);
    EXPECT_EQ(nobody.behind, 2u);
    EXPECT_FALSE(nobody.gaveUp);

    EXPECT_FALSE(Among("SS", "..", 2).gaveUp);
    Pick const gaveUp = Among("SSF", "...", 2);
    EXPECT_EQ(gaveUp.index, SIZE_MAX);
    EXPECT_TRUE(gaveUp.gaveUp);
}
