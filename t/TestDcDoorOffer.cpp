#include "Ai/Dungeon/DungeonClear/Util/DcBlockNotice.h"
#include "Ai/Dungeon/DungeonClear/Util/DcDoorOffer.h"

#include "gtest/gtest.h"

using Answer = DcDoorOffer::Answer;

TEST(DcDoorOffer, WaitsThenOpens)
{
    DcDoorOffer offer;
    EXPECT_EQ(offer.Ask(7, 1000, 5000), Answer::Wait);
    EXPECT_EQ(offer.Ask(7, 5999, 5000), Answer::Wait);
    EXPECT_EQ(offer.Ask(7, 6000, 5000), Answer::Open);
}

TEST(DcDoorOffer, NoWaitSetLeavesTheDoorToThePlayers)
{
    DcDoorOffer offer;
    EXPECT_EQ(offer.Ask(7, 1000, 0), Answer::Leave);
    EXPECT_EQ(offer.Ask(7, 900000, 0), Answer::Leave);
}

TEST(DcDoorOffer, ARefusalHoldsForThatDoorOnly)
{
    DcDoorOffer offer;
    offer.Ask(7, 1000, 5000);
    EXPECT_TRUE(offer.Refuse(2000));
    EXPECT_FALSE(offer.Refuse(2000));
    EXPECT_EQ(offer.Ask(7, 900000, 5000), Answer::Leave);
    EXPECT_EQ(offer.Ask(8, 900000, 5000), Answer::Wait);
}

TEST(DcDoorOffer, APauseRightAfterItOpenedIsNoRefusal)
{
    DcDoorOffer offer;
    offer.Ask(7, 1000, 5000);
    EXPECT_EQ(offer.Ask(7, 6000, 5000), Answer::Open);
    EXPECT_FALSE(offer.Refuse(6500));
    // Shut again: the tank asks again, and that can be refused.
    EXPECT_EQ(offer.Ask(7, 60000, 5000), Answer::Wait);
    EXPECT_TRUE(offer.Refuse(60500));
}

TEST(DcDoorOffer, ADoorLeftToThePlayersIsNothingToRefuse)
{
    DcDoorOffer offer;
    offer.Ask(7, 1000, 0);
    EXPECT_FALSE(offer.Refuse(1500));
}

TEST(DcDoorOffer, APauseElsewhereIsNoRefusal)
{
    DcDoorOffer offer;
    EXPECT_FALSE(offer.Refuse(1000));
    offer.Ask(7, 1000, 5000);
    EXPECT_FALSE(offer.Refuse(1001 + DcDoorOffer::FORGET_MS));
}

TEST(DcDoorOffer, ComingBackLaterStartsTheWaitOver)
{
    DcDoorOffer offer;
    offer.Ask(7, 1000, 5000);
    EXPECT_EQ(offer.Ask(7, 60000, 5000), Answer::Wait);
    EXPECT_EQ(offer.Ask(7, 65000, 5000), Answer::Open);
}

TEST(DcDoorOffer, SurvivesTheClockWrapping)
{
    DcDoorOffer offer;
    EXPECT_EQ(offer.Ask(7, 0xFFFFF000u, 8192), Answer::Wait);
    EXPECT_EQ(offer.Ask(7, 0x00000800u, 8192), Answer::Wait);
    EXPECT_EQ(offer.Ask(7, 0x00001000u, 8192), Answer::Open);
}

// Paused during the offer, then resumed with the door still shut (DcPauseAction
// resets both): said again even within the quiet time, waited for, then opened.
TEST(DcDoorOffer, ResumedBeforeItOpensTheOfferIsMadeAgain)
{
    constexpr std::uint32_t wait = 30000, quiet = 30000;
    DcDoorOffer offer;
    std::vector<DcBlockNotice::Said> said;
    EXPECT_EQ(offer.Ask(7, 1000, wait), Answer::Wait);
    EXPECT_TRUE(DcBlockNotice::IsNews(said, "offer", 1000, quiet));
    EXPECT_TRUE(offer.Refuse(2000));
    EXPECT_EQ(offer.Ask(7, 3000, wait), Answer::Leave);
    EXPECT_FALSE(DcBlockNotice::IsNews(said, "offer", 3000, quiet));

    offer = {};
    said.clear();
    EXPECT_EQ(offer.Ask(7, 5000, wait), Answer::Wait);
    EXPECT_TRUE(DcBlockNotice::IsNews(said, "offer", 5000, quiet));
    for (std::uint32_t now = 6000; now < 35000; now += 1000)
        EXPECT_EQ(offer.Ask(7, now, wait), Answer::Wait);
    EXPECT_EQ(offer.Ask(7, 35000, wait), Answer::Open);
}

TEST(DcDoorOffer, ResumedWithNoWaitSetTheDoorStaysThePlayers)
{
    DcDoorOffer offer;
    EXPECT_EQ(offer.Ask(7, 1000, 0), Answer::Leave);
    offer = {};
    EXPECT_EQ(offer.Ask(7, 5000, 0), Answer::Leave);
    EXPECT_EQ(offer.Ask(7, 900000, 0), Answer::Leave);
}

// While the offer runs the tank stays at the door instead of pulling what is behind it.
TEST(DcDoorOffer, WaitingLastsAsLongAsTheOffer)
{
    DcDoorOffer offer;
    EXPECT_FALSE(offer.Waiting(1000));
    EXPECT_EQ(offer.Ask(7, 1000, 30000), Answer::Wait);
    EXPECT_TRUE(offer.Waiting(2000));
    EXPECT_FALSE(offer.Waiting(1000 + DcDoorOffer::FORGET_MS + 1));  // left the door

    EXPECT_EQ(offer.Ask(7, 3000, 30000), Answer::Wait);
    EXPECT_TRUE(offer.Refuse(4000));
    EXPECT_FALSE(offer.Waiting(4000));

    offer = {};
    EXPECT_EQ(offer.Ask(7, 5000, 1000), Answer::Wait);
    EXPECT_EQ(offer.Ask(7, 6000, 1000), Answer::Open);
    EXPECT_FALSE(offer.Waiting(6000));
}
