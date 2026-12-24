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

// The first `dc on` in a new instance: the bot's skips still belong to the last one
// and are emptied by whatever looks at this one first.
TEST(DcRareBosses, TheFirstRunInANewInstanceKeepsThemLeftOut)
{
    std::vector<DungeonBossInfo> bosses(3);
    bosses[0].entry = 1696;
    bosses[0].name = "Targorr the Dread";
    bosses[1].entry = 1720;
    bosses[1].name = "Bruegal Ironknuckle";
    bosses[2].entry = 8923;
    bosses[2].name = "Panzor the Invincible";
    bosses[2].kind = DungeonAnchorKind::Objective;

    std::unordered_set<std::uint32_t> skipped = {9019};
    std::uint32_t instance = 41;
    auto const look = [&]
    {
        if (instance == 42)
            return;
        instance = 42;
        skipped.clear();
    };

    EXPECT_EQ(DcRareBosses::LeaveOut(bosses, skipped, look, DcRareBosses::IsRare), "Bruegal Ironknuckle");
    look();
    EXPECT_EQ(skipped, (std::unordered_set<std::uint32_t>{1720}));
}

// Off, the list is the one from before they could be called.
TEST(DcRareBosses, ABossNotCalledIsNotInTheRun)
{
    auto const left = [](bool grilek, bool zelemar)
    {
        std::vector<DungeonBossInfo> bosses(3);
        bosses[0].entry = 14834;  // Hakkar
        bosses[1].entry = DcRareBosses::GRILEK;
        bosses[2].entry = DcRareBosses::ZELEMAR;
        DcRareBosses::DropUncalled(bosses, grilek, zelemar);
        std::vector<std::uint32_t> entries;
        for (DungeonBossInfo const& info : bosses)
            entries.push_back(info.entry);
        return entries;
    };
    using Entries = std::vector<std::uint32_t>;
    EXPECT_EQ(left(true, true), (Entries{14834, DcRareBosses::GRILEK, DcRareBosses::ZELEMAR}));
    EXPECT_EQ(left(false, true), (Entries{14834, DcRareBosses::ZELEMAR}));
    EXPECT_EQ(left(true, false), (Entries{14834, DcRareBosses::GRILEK}));
    EXPECT_EQ(left(false, false), (Entries{14834}));
}
