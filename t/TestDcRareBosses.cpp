#include "Ai/Dungeon/DungeonClear/Data/DcRareBosses.h"

#include "gtest/gtest.h"

TEST(DcRareBosses, TheListIsSortedWithoutDuplicates)
{
    for (std::size_t i = 1; i < DcRareBosses::ENTRIES.size(); ++i)
        EXPECT_LT(DcRareBosses::ENTRIES[i - 1], DcRareBosses::ENTRIES[i]);
}

TEST(DcRareBosses, KnowsARareFromABoss)
{
    EXPECT_TRUE(DcRareBosses::IsRare(1720));   // Bruegal Ironknuckle
    EXPECT_TRUE(DcRareBosses::IsRare(11467));  // Tsu'zee
    EXPECT_FALSE(DcRareBosses::IsRare(1696));  // Targorr the Dread
    EXPECT_FALSE(DcRareBosses::IsRare(9019));  // Emperor Dagran Thaurissan
    EXPECT_FALSE(DcRareBosses::IsRare(14506)); // Lord Hel'nurath, called by an event
    EXPECT_FALSE(DcRareBosses::IsRare(0));
}
