/*
 * mod-dungeon-clear — TestDcTextQuery.cpp
 */

#include "Ai/Dungeon/DungeonClear/Util/DcTextQuery.h"

#include "gtest/gtest.h"

TEST(DcTextQuery, ReadsAnEntry)
{
    EXPECT_EQ(DcTextQuery::Entry("639"), 639u);
    EXPECT_EQ(DcTextQuery::Entry("4294967295"), 4294967295u);
}

// `dc go 99999999999` used to throw std::out_of_range out of the map thread.
TEST(DcTextQuery, NeverThrowsOnANumberThatDoesNotFit)
{
    EXPECT_FALSE(DcTextQuery::Entry("4294967296"));
    EXPECT_FALSE(DcTextQuery::Entry("99999999999"));
    EXPECT_FALSE(DcTextQuery::Entry(std::string(5000, '9')));
}

TEST(DcTextQuery, IsNotAnEntry)
{
    EXPECT_FALSE(DcTextQuery::Entry(""));
    EXPECT_FALSE(DcTextQuery::Entry("vancleef"));
    EXPECT_FALSE(DcTextQuery::Entry("639x"));
    EXPECT_FALSE(DcTextQuery::Entry(" 639"));
    EXPECT_FALSE(DcTextQuery::Entry("-1"));
}

TEST(DcTextQuery, LowersAccentedTextSafely)
{
    EXPECT_EQ(DcTextQuery::Lower("Edwin VanCleef"), "edwin vancleef");
    EXPECT_EQ(DcTextQuery::Lower("G\xc3\xa9n\xc3\xa9ral"), "g\xc3\xa9n\xc3\xa9ral");
}
