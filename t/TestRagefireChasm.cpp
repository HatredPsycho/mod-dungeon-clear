#include "gtest/gtest.h"

#include "Ai/Dungeon/DungeonClear/Data/DungeonEventRegistry.h"
#include "Ai/Dungeon/DungeonClear/Overrides/BossRosterRegistry.h"
#include "Ai/Dungeon/DungeonClear/Overrides/ObjectiveHookRegistry.h"
#include "Ai/Dungeon/DungeonClear/Util/DcBossOrdering.h"

namespace
{
    constexpr uint32 ZELEMAR = 17830;

    std::vector<DungeonBossInfo> Chasm(Difficulty difficulty)
    {
        std::vector<DungeonBossInfo> base;
        for (uint32 const entry : {11517u, 11520u, 11518u, 11519u})
        {
            DungeonBossInfo b;
            b.entry = entry;
            b.mapId = 389;
            b.encounterIndex = static_cast<uint32>(base.size());
            base.push_back(b);
        }
        return BossRosterRegistry::Apply(389, DcDiffKey::Dungeon(difficulty), base);
    }
}

TEST(DcRagefireChasm, ZelemarComesAfterJergoshOnEveryDifficulty)
{
    for (Difficulty const difficulty :
         {DUNGEON_DIFFICULTY_NORMAL, DUNGEON_DIFFICULTY_HEROIC, DUNGEON_DIFFICULTY_EPIC})
    {
        std::vector<DungeonBossInfo> left = Chasm(difficulty);
        std::vector<uint32> killed;
        uint32 key = 0;
        while (auto const next = DcBossOrdering::PickTarget(left, killed.empty() ? 0 : killed.back(), key,
                                                            !killed.empty()))
        {
            killed.push_back(next->entry);
            key = BossOrderKey(*next);
            std::erase_if(left, [&](DungeonBossInfo const& b) { return b.entry == next->entry; });
        }
        EXPECT_EQ(killed, (std::vector<uint32>{11517, 11520, 11518, ZELEMAR, 11519}));
    }
}

// He has no number of his own there: Oggleflint's death must not count as his.
TEST(DcRagefireChasm, OnlyZelemarsOwnKillCounts)
{
    for (DungeonBossInfo const& b : Chasm(DUNGEON_DIFFICULTY_NORMAL))
        EXPECT_EQ(b.sharedIndex, b.entry == ZELEMAR) << b.entry;
}

TEST(DcRagefireChasm, TheOrbCallsHimAndEveryStepEnds)
{
    DungeonEvent const* ev = DungeonEventRegistry::Find(389, 1);
    ASSERT_NE(ev, nullptr);
    EXPECT_EQ(ev->activation, EventActivation::Conditional);
    EXPECT_TRUE(ev->repeatable);
    EXPECT_EQ(ev->panelGatesBossEntry, ZELEMAR);
    ASSERT_EQ(ev->steps.size(), 4u);
    EXPECT_EQ(ev->steps[0].kind, EventStepKind::ClearRadius);
    EXPECT_EQ(ev->steps[1].goEntry, 182024u);
    EXPECT_EQ(ev->steps[2].kind, EventStepKind::WaitForSpawn);
    for (std::size_t i = 0; i < 3; ++i)
    {
        EXPECT_GT(ev->steps[i].timeoutMs, 0u) << i;
        EXPECT_TRUE(ev->steps[i].continueOnTimeout) << i;
    }
    // Nobody came: the last step skips him.
    EXPECT_EQ(ev->steps[3].kind, EventStepKind::Custom);
    EXPECT_TRUE(ObjectiveHookRegistry::Has(ev->steps[3].hookId));
}
