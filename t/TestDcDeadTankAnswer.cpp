/*
 * mod-dungeon-clear — TestDcDeadTankAnswer.cpp
 */

#include "Ai/Dungeon/DungeonClear/Util/DcDeadTankAnswer.h"

#include "gtest/gtest.h"

using DcDeadTankAnswer::AllDead;
using DcDeadTankAnswer::Member;
using DcDeadTankAnswer::NOBODY;
using DcDeadTankAnswer::TankToName;

TEST(DcDeadTankAnswer, OneBotNamesTheDeadTankAndOnlyWhenNoTankStands)
{
    std::vector<Member> party = {{7, true, false, true}, {3, false, false, true}, {5, false, false, true}};
    EXPECT_EQ(TankToName(party, 3), 0u);      // the lowest guid speaks
    EXPECT_EQ(TankToName(party, 5), NOBODY);
    EXPECT_EQ(TankToName(party, 7), NOBODY);  // the tank itself leaves it to that bot

    party[1].alive = true;  // a healer still up: the tank is down all the same
    EXPECT_EQ(TankToName(party, 3), 0u);

    party.push_back({9, true, true, true});  // a second tank stands: the run can start
    EXPECT_EQ(TankToName(party, 3), NOBODY);

    // No tank at all is another answer's business.
    EXPECT_EQ(TankToName({{3, false, true, true}}, 3), NOBODY);

    // Another player's bot does not speak for this one's.
    EXPECT_EQ(TankToName({{2, false, false, false}, {4, true, false, true}}, 4), 1u);
}

// A living bot would take `release` as an order to wait where it stands.
TEST(DcDeadTankAnswer, ReleaseIsOfferedOnlyOverAnEntirelyDeadParty)
{
    EXPECT_TRUE(AllDead({{3, false, false, true}, {7, true, false, true}}));
    EXPECT_FALSE(AllDead({{3, false, true, true}, {7, true, false, true}}));
    EXPECT_FALSE(AllDead({}));
}
