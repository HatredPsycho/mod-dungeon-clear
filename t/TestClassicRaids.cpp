/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

// Authored-data lints for the Zul'Gurub patches: Arlokk, who has no creature
// spawn row (the Gong of Bethekk), and Jeklik off her ledge. No world state:
// these pin the shapes the runtime relies on.

#include "gtest/gtest.h"

#include <vector>

#include "Ai/Dungeon/DungeonClear/Data/DungeonEventRegistry.h"
#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonEventTables.h"
#include "Ai/Dungeon/DungeonClear/Data/BossPullbackRegistry.h"
#include "Ai/Dungeon/DungeonClear/Overrides/BossRosterRegistry.h"
#include "Ai/Dungeon/DungeonClear/Overrides/ObjectiveHookRegistry.h"
#include "Ai/Dungeon/DungeonClear/Util/DcBossOrdering.h"
#include "Ai/Dungeon/DungeonClear/Util/DcDifficulty.h"

namespace
{
    DungeonBossInfo Static(uint32 entry, uint32 index, uint32 mapId)
    {
        DungeonBossInfo b;
        b.entry = entry;
        b.encounterIndex = index;
        b.mapId = mapId;
        return b;
    }

    DungeonBossInfo const* FindEntry(std::vector<DungeonBossInfo> const& v, uint32 entry)
    {
        for (DungeonBossInfo const& b : v)
            if (b.entry == entry)
                return &b;
        return nullptr;
    }
}

TEST(DcClassicRaidsTest, ZulGurubAddsArlokkOnTheGong)
{
    // The seven ZG bosses that do have spawn rows, at their DBC order.
    std::vector<DungeonBossInfo> base = {
        Static(14507, 0, 309), Static(14517, 1, 309), Static(14510, 2, 309),
        Static(11382, 3, 309), Static(14509, 5, 309), Static(11380, 8, 309),
        Static(14834, 9, 309),
    };
    auto const out = BossRosterRegistry::Apply(309, DcDiffKey::Raid(0), base);
    ASSERT_EQ(out.size(), 9u);

    DungeonBossInfo const* arlokk = FindEntry(out, 14515);
    ASSERT_NE(arlokk, nullptr);
    EXPECT_EQ(arlokk->kind, DungeonAnchorKind::Boss);
    EXPECT_EQ(arlokk->doneBossStateIndex, 3);  // DATA_ARLOKK
    EXPECT_GE(arlokk->encounterIndex, 32u);    // never aliases a DBC bit
    EXPECT_NEAR(arlokk->x, -11569.2f, 0.1f);   // on the gong
}

TEST(DcClassicRaidsTest, ZulGurubAddsGrilekOnTheBrazier)
{
    std::vector<DungeonBossInfo> const base = {Static(14509, 4, 309), Static(14834, 5, 309), Static(11382, 6, 309)};
    auto const out = BossRosterRegistry::Apply(309, DcDiffKey::Raid(0), base);
    DungeonBossInfo const* grilek = FindEntry(out, 15082);
    ASSERT_NE(grilek, nullptr);
    EXPECT_EQ(grilek->kind, DungeonAnchorKind::Boss);
    EXPECT_EQ(grilek->doneBossStateIndex, 9);  // DATA_EDGE_OF_MADNESS
    EXPECT_GE(grilek->encounterIndex, 32u);    // never aliases a DBC bit
    EXPECT_FALSE(DcBossOrdering::StrengthensHakkar(15082));

    DungeonEvent const* ev = DungeonEventRegistry::Find(309, 2);
    ASSERT_NE(ev, nullptr);
    EXPECT_EQ(ev->activation, EventActivation::Conditional);
    EXPECT_TRUE(ev->repeatable);
    EXPECT_EQ(ev->panelGatesBossEntry, 15082u);
    ASSERT_EQ(ev->steps.size(), 4u);
    EXPECT_EQ(ev->steps[0].kind, EventStepKind::ClearRadius);
    EXPECT_TRUE(ev->steps[0].continueOnTimeout);
    EXPECT_EQ(ev->steps[1].goEntry, 180327u);
    // Nobody comes: the wait ends, and the last step skips him.
    EXPECT_EQ(ev->steps[2].kind, EventStepKind::WaitForSpawn);
    EXPECT_GT(ev->steps[2].timeoutMs, 0u);
    EXPECT_TRUE(ev->steps[2].continueOnTimeout);
    EXPECT_EQ(ev->steps[3].kind, EventStepKind::Custom);
    EXPECT_TRUE(ObjectiveHookRegistry::Has(ev->steps[3].hookId));
}

// Hakkar is stronger for each priest alive: he comes last, whichever DBC numbers the encounters.
TEST(DcClassicRaidsTest, ZulGurubKeepsHakkarForLast)
{
    std::vector<DungeonBossInfo> const coa = {
        Static(14517, 0, 309), Static(14507, 1, 309), Static(14510, 2, 309), Static(14509, 4, 309),
        Static(14834, 5, 309), Static(11382, 6, 309), Static(11380, 7, 309),
    };
    std::vector<DungeonBossInfo> const original = {
        Static(14507, 0, 309), Static(14517, 1, 309), Static(14510, 2, 309), Static(11382, 3, 309),
        Static(14509, 5, 309), Static(11380, 8, 309), Static(14834, 9, 309),
    };
    for (auto const& base : {coa, original})
    {
        auto left = BossRosterRegistry::Apply(309, DcDiffKey::Raid(0), base);
        EXPECT_EQ(FindEntry(left, 14834)->encounterIndex, FindEntry(base, 14834)->encounterIndex) << "his own kill-bit";

        // Kill them in the order the clear picks them.
        std::vector<uint32> killed;
        uint32 key = 0;
        while (auto const next = DcBossOrdering::PickTarget(left, killed.empty() ? 0 : killed.back(), key,
                                                            !killed.empty()))
        {
            killed.push_back(next->entry);
            key = BossOrderKey(*next);
            std::erase_if(left, [&](DungeonBossInfo const& b) { return b.entry == next->entry; });
        }
        ASSERT_EQ(killed.size(), 9u);
        EXPECT_EQ(killed.back(), DcBossOrdering::HAKKAR);
    }

    // On CoA: Jeklik, Venoxis, Mar'li, Arlokk, Thekal, Gri'lek, Mandokir, Jin'do, Hakkar.
    std::vector<uint32> order;
    for (DungeonBossInfo const& b : BossRosterRegistry::Apply(309, DcDiffKey::Raid(0), coa))
        order.push_back(b.entry);
    EXPECT_EQ(order, (std::vector<uint32>{14517, 14507, 14510, 14515, 14509, 15082, 11382, 11380, 14834}));

    int priests = 0;
    for (uint32 const entry : order)
        priests += DcBossOrdering::StrengthensHakkar(entry);
    EXPECT_EQ(priests, 5);
}

TEST(DcClassicRaidsTest, ZulGurubForcesJeklikOffHerLedge)
{
    // She waits passive on a ledge the navmesh can't reach, so the row has to
    // force her.
    BossPullback const* row = BossPullbackRegistry::Find(309, 14517);
    ASSERT_NE(row, nullptr);
    EXPECT_GT(row->forceAggroRange, 0.0f);
    EXPECT_FALSE(row->summonWhenStuckBelow);

    // Her roster anchor has to be the same camp, or boss navigation walks the
    // party under the ledge and the pull never arms (it gates on the anchor).
    std::vector<DungeonBossInfo> base = {
        Static(14507, 0, 309), Static(14517, 1, 309), Static(14510, 2, 309),
        Static(11382, 3, 309), Static(14509, 5, 309), Static(11380, 8, 309),
        Static(14834, 9, 309),
    };
    auto const out = BossRosterRegistry::Apply(309, DcDiffKey::Raid(0), base);
    DungeonBossInfo const* jeklik = FindEntry(out, 14517);
    ASSERT_NE(jeklik, nullptr);
    EXPECT_EQ(jeklik->kind, DungeonAnchorKind::Boss);
    EXPECT_EQ(jeklik->encounterIndex, 1u) << "keeps her own kill-bit";
    EXPECT_FLOAT_EQ(jeklik->x, row->campX);
    EXPECT_FLOAT_EQ(jeklik->y, row->campY);
    EXPECT_FLOAT_EQ(jeklik->z, row->campZ);
}

TEST(DcClassicRaidsTest, ZulGurubGongEventGatesArlokk)
{
    DungeonEvent const* ev = DungeonEventRegistry::Find(309, 1);
    ASSERT_NE(ev, nullptr);
    EXPECT_EQ(ev->activation, EventActivation::Conditional);
    // Repeatable keeps it pending (no not-spawned stall) until she dies.
    EXPECT_TRUE(ev->repeatable);
    EXPECT_EQ(ev->panelGatesBossEntry, 14515u);
    // The pull hold covers the gong platform only, not the ~58 elites within the
    // default 80yd.
    EXPECT_FLOAT_EQ(ev->summonHoldRadius, 20.0f);
    ASSERT_EQ(ev->steps.size(), 1u);
    EXPECT_EQ(ev->steps[0].kind, EventStepKind::UseGameObject);
    EXPECT_EQ(ev->steps[0].goEntry, 180526u);
}

TEST(DcClassicRaidsTest, ScholomanceBrazierEventGatesKirtonos)
{
    DungeonEvent const* ev = DungeonEventRegistry::Find(289, 2);
    ASSERT_NE(ev, nullptr);
    EXPECT_EQ(ev->activation, EventActivation::Conditional);
    // Repeatable keeps it pending (no not-spawned stall) until he dies.
    EXPECT_TRUE(ev->repeatable);
    EXPECT_EQ(ev->panelGatesBossEntry, 10506u);
    EXPECT_FLOAT_EQ(ev->summonHoldRadius, 15.0f);
    ASSERT_EQ(ev->steps.size(), 1u);
    EXPECT_EQ(ev->steps[0].kind, EventStepKind::UseGameObject);
    EXPECT_EQ(ev->steps[0].goEntry, 175564u);

    // The Marduk & Vectus room pre-clear keeps its own id.
    DungeonEvent const* room = DungeonEventRegistry::Find(289, 1);
    ASSERT_NE(room, nullptr);
    EXPECT_NE(room, ev);
}
