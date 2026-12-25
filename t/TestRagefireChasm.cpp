#include <set>

#include "gtest/gtest.h"

#include "Ai/Dungeon/DungeonClear/Data/DungeonEventRegistry.h"
#include "Ai/Dungeon/DungeonClear/Overrides/BossRosterRegistry.h"
#include "Ai/Dungeon/DungeonClear/Overrides/ObjectiveHookRegistry.h"
#include "Ai/Dungeon/DungeonClear/Util/DcBossOrdering.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPlayerLedEventDecision.h"
#include "Ai/Dungeon/DungeonClear/Util/DungeonEventExecutor.h"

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

// Every boss is counted under a number of its own. Normal never credits Zelemar's: his kill answers.
TEST(DcRagefireChasm, NoBossHidesAnothersKill)
{
    for (Difficulty const difficulty :
         {DUNGEON_DIFFICULTY_NORMAL, DUNGEON_DIFFICULTY_HEROIC, DUNGEON_DIFFICULTY_EPIC})
    {
        std::vector<DungeonBossInfo> const bosses = Chasm(difficulty);
        ASSERT_EQ(bosses.size(), 5u);
        std::set<uint32> numbers;
        for (DungeonBossInfo const& b : bosses)
        {
            EXPECT_TRUE(numbers.insert(b.encounterIndex).second) << b.entry;
            EXPECT_EQ(b.sharedIndex, b.entry == ZELEMAR && difficulty == DUNGEON_DIFFICULTY_NORMAL) << b.entry;
            if (b.entry == ZELEMAR)
                EXPECT_EQ(b.encounterIndex, 5u);
        }
    }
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
    EXPECT_TRUE(ev->steps[1].onlyIfSpawned);  // one already used is never clicked
    EXPECT_EQ(ev->steps[2].kind, EventStepKind::WaitForSpawn);
    // He attacks 3 s after the click: only the click waits for the party.
    for (std::size_t i = 0; i < ev->steps.size(); ++i)
        EXPECT_EQ(ev->steps[i].waitPartyReady, i == 1) << i;
    for (std::size_t i = 0; i < 3; ++i)
    {
        EXPECT_GT(ev->steps[i].timeoutMs, 0u) << i;
        EXPECT_TRUE(ev->steps[i].continueOnTimeout) << i;
    }
    // Nobody came: the last step skips him.
    EXPECT_EQ(ev->steps[3].kind, EventStepKind::Custom);
    EXPECT_TRUE(ObjectiveHookRegistry::Has(ev->steps[3].hookId));
}

// No other event waits for the party before a step.
TEST(DcRagefireChasm, OnlyTheOrbWaitsForTheParty)
{
    std::size_t waiting = 0;
    for (DungeonEvent const& ev : DungeonEventRegistry::AllEvents())
        for (EventStep const& step : ev.steps)
            if (step.waitPartyReady)
            {
                ++waiting;
                EXPECT_EQ(ev.mapId, 389u) << ev.name;
                EXPECT_EQ(step.goEntry, 182024u) << ev.name;
            }
    EXPECT_EQ(waiting, 1u);
}

// A party ready one moment and not the next: the click is never given up on for the time
// spent waiting, which would skip Zelemar. Its own 30 s still end it.
TEST(DcRagefireChasm, WaitingForThePartyDoesNotUseUpTheClick)
{
    DungeonEvent const* ev = DungeonEventRegistry::Find(389, 1);
    ASSERT_NE(ev, nullptr);
    ASSERT_EQ(ev->steps.size(), 4u);
    uint32 now = 1000;
    DungeonEventProgress prog;
    prog.BeginEvent(ev->id, now);
    prog.stepIndex = 1;
    prog.maxStepIndex = 1;
    for (int i = 0; i < 20; ++i)
    {
        now += 15000;
        EXPECT_TRUE(DungeonEventExecutor::HoldsForParty(ev->steps[1], prog, now, [] { return false; }));
        now += 1000;
        EXPECT_FALSE(DungeonEventExecutor::HoldsForParty(ev->steps[1], prog, now, [] { return true; }));
        EXPECT_EQ(DungeonEventExecutor::Advance(*ev, prog, StepResult::Running, now, 30000),
                  EventDriveOutcome::Running);
        ASSERT_EQ(prog.stepIndex, 1u) << i;
    }
    DungeonEventExecutor::Advance(*ev, prog, StepResult::Running, now + 30000, 30000);
    EXPECT_EQ(prog.stepIndex, 2u);

    // A step that is not marked never asks.
    bool asked = false;
    EXPECT_FALSE(DungeonEventExecutor::HoldsForParty(ev->steps[0], prog, now, [&] { return asked = true; }));
    EXPECT_FALSE(asked);
}

// With a player as Main Tank DC runs no custom step: none may stand before the click, which waits for the go.
TEST(DcRagefireChasm, AMainTankCanOrderTheOrb)
{
    using namespace DcPlayerLedEventDecision;
    DungeonEvent const* ev = DungeonEventRegistry::Find(389, 1);
    ASSERT_NE(ev, nullptr);
    ASSERT_EQ(ev->steps.size(), 4u);
    for (std::size_t i = 0; i < 3; ++i)
        EXPECT_NE(ClassifyInEvent(*ev, i), StepActor::Audit) << i;
    EXPECT_EQ(ClassifyInEvent(*ev, 1), StepActor::Bot);
    EXPECT_TRUE(StartsEncounter(ev->steps[1]));
}
