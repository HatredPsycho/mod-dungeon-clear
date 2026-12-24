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

TEST(DcTextQuery, FoldsAccentsAndCase)
{
    EXPECT_EQ(DcTextQuery::Fold("Grande inquisitrice Blanchet\xc3\xaate"), "grande inquisitrice blanchetete");
    EXPECT_EQ(DcTextQuery::Fold("Hochinquisitorin Wei\xc3\x9fstr\xc3\xa4hne"), "hochinquisitorin weissstrahne");
    EXPECT_EQ(DcTextQuery::Fold("\xc3\x89L\xc3\x89MENT"), "element");
    EXPECT_EQ(DcTextQuery::Fold("C\xc5\x93ur d\xe2\x80\x99" "Ahn"), "coeur d'ahn");
}

TEST(DcTextQuery, FoldKeepsWhatItDoesNotKnow)
{
    EXPECT_EQ(DcTextQuery::Fold("\xd0\x90\xc3"), "\xd0\x90\xc3");  // Cyrillic, then a cut letter
    EXPECT_EQ(DcTextQuery::Fold(""), "");
}

TEST(DcTextQuery, FindsABossByAnyOfItsNames)
{
    std::vector<std::vector<std::string>> const bosses = {
        {"High Inquisitor Whitemane", "Grande inquisitrice Blanchet\xc3\xaate",
         "Hochinquisitorin Wei\xc3\x9fstr\xc3\xa4hne"},
        {"High Inquisitor Fairbanks", "", "Hochinquisitor Fairbanks"},
        {"Herod", "H\xc3\xa9rode", "Herod"},
    };
    using Found = std::vector<std::size_t>;
    EXPECT_EQ(DcTextQuery::Matching(bosses, "whitemane"), Found{0});
    EXPECT_EQ(DcTextQuery::Matching(bosses, "BLANCHETETE"), Found{0});
    EXPECT_EQ(DcTextQuery::Matching(bosses, "wei\xc3\x9fstr\xc3\xa4hne"), Found{0});
    EXPECT_EQ(DcTextQuery::Matching(bosses, "herode"), Found{2});
    EXPECT_EQ(DcTextQuery::Matching(bosses, "inquisit"), (Found{0, 1}));
    EXPECT_TRUE(DcTextQuery::Matching(bosses, "arugal").empty());
    EXPECT_TRUE(DcTextQuery::Matching(bosses, "").empty());
}

TEST(DcTextQuery, TheFullNameWinsOverALongerOne)
{
    std::vector<std::vector<std::string>> const bosses = {{"Skul the Elder"}, {"Skul"}};
    EXPECT_EQ(DcTextQuery::Matching(bosses, "skul"), std::vector<std::size_t>{1});
}
