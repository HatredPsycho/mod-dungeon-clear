#include <set>
#include <string>
#include <utility>
#include <vector>

#include "gtest/gtest.h"

#include "Ai/Dungeon/DungeonClear/Util/DcBossDone.h"

using DcBossDone::Bit;

namespace
{
    enum : uint32
    {
        GERSTAHN = 9018,
        PANZOR = 8923,
        ROCCOR = 9025,
        FLAMELASH = 9156,
        LOREGRAIN = 9024,
        EMPEROR = 9019,
        MAGMUS = 9938,
        INCENDIUS = 9017,
        ARENA = 10096,
        SKUL = 10393,
        STONESPINE = 10809,
        UNFORGIVEN = 10516,
    };

    using Encounters = std::vector<std::pair<uint32, uint32>>;

    // Blackrock Depths on Mythic, before and after the server's encounter update.
    Encounters const DEPTHS_OLD = {{0, GERSTAHN}, {0, PANZOR}, {1, ROCCOR},    {1, FLAMELASH}, {3, ARENA},
                                   {3, MAGMUS},   {4, EMPEROR}, {4, LOREGRAIN}, {5, INCENDIUS}, {15, FLAMELASH},
                                   {17, MAGMUS}};
    Encounters const DEPTHS_NEW = {{0, GERSTAHN},   {0, PANZOR},     {1, ROCCOR},  {3, ARENA},   {4, LOREGRAIN},
                                   {5, INCENDIUS}, {15, FLAMELASH}, {17, MAGMUS}, {18, EMPEROR}};
    Encounters const STRATHOLME = {{0, STONESPINE}, {0, SKUL}, {0, UNFORGIVEN}, {1, 10558}};

    // An instance as the server keeps it: the mask, and the deaths it can prove.
    struct Instance
    {
        explicit Instance(Encounters list) : encounters(std::move(list)), shared(DcBossDone::SharedNumbers(encounters))
        {
            for (auto const& [index, entry] : encounters)
            {
                DungeonBossInfo row;
                row.entry = entry;
                row.encounterIndex = index;
                bosses.push_back(row);
            }
            DcBossDone::KeepOneRowPerBoss(bosses, shared);
            for (DungeonBossInfo& boss : bosses)
                boss.sharedIndex = DcBossDone::Has(shared, boss.encounterIndex);
        }

        void Kill(uint32 entry)
        {
            for (auto const& [index, credited] : encounters)
                if (credited == entry)
                    mask |= 1u << index;
            proven.insert(entry);
        }

        DungeonBossInfo const& Boss(uint32 entry) const
        {
            for (DungeonBossInfo const& boss : bosses)
                if (boss.entry == entry)
                    return boss;
            ADD_FAILURE() << entry << " is not in the list";
            return bosses.front();
        }

        bool Done(uint32 entry) const
        {
            DungeonBossInfo const& boss = Boss(entry);
            Bit const bit = DcBossDone::Read(boss.encounterIndex, boss.sharedIndex, mask);
            return bit == Bit::Dead || (bit == Bit::NeedsProof && proven.count(entry));
        }

        Encounters encounters;
        uint32 shared;
        std::vector<DungeonBossInfo> bosses;
        uint32 mask = 0;
        std::set<uint32> proven;
    };
}

TEST(DcBossDone, LoregrainFirstLeavesTheEmperorToDo)
{
    for (Encounters const& list : {DEPTHS_OLD, DEPTHS_NEW})
    {
        Instance depths(list);
        depths.Kill(LOREGRAIN);
        EXPECT_TRUE(depths.Done(LOREGRAIN));
        EXPECT_FALSE(depths.Done(EMPEROR));
        depths.Kill(EMPEROR);
        EXPECT_TRUE(depths.Done(EMPEROR));
    }
}

TEST(DcBossDone, PanzorFirstLeavesGerstahnToDo)
{
    for (Encounters const& list : {DEPTHS_OLD, DEPTHS_NEW})
    {
        Instance depths(list);
        depths.Kill(PANZOR);
        EXPECT_TRUE(depths.Done(PANZOR));
        EXPECT_FALSE(depths.Done(GERSTAHN));
    }
}

TEST(DcBossDone, ThreeBossesOnOneNumberAreToldApart)
{
    Instance strat(STRATHOLME);
    strat.Kill(SKUL);
    EXPECT_TRUE(strat.Done(SKUL));
    EXPECT_FALSE(strat.Done(UNFORGIVEN));
    EXPECT_FALSE(strat.Done(STONESPINE));
}

TEST(DcBossDone, BackInTheInstanceTheProofStillAnswers)
{
    // The mask comes back from the saved instance; the proof is the respawn timer.
    Instance before(DEPTHS_OLD);
    before.Kill(LOREGRAIN);
    Instance after(DEPTHS_OLD);
    after.mask = before.mask;
    after.proven = {LOREGRAIN};
    EXPECT_TRUE(after.Done(LOREGRAIN));
    EXPECT_FALSE(after.Done(EMPEROR));
    // Its timer ran out: it stands there again and is to be done again.
    after.proven.clear();
    EXPECT_FALSE(after.Done(LOREGRAIN));
}

// Plugger has no number on Mythic and sits in the list under 0, Gerstahn's.
TEST(DcBossDone, ABossWithoutANumberIsReadOnItsOwnDeath)
{
    EXPECT_EQ(DcBossDone::Read(0, true, 0u), Bit::NeedsProof);  // killed before the other two
    EXPECT_EQ(DcBossDone::Read(0, true, 1u), Bit::NeedsProof);
}

TEST(DcBossDone, ANumberOfItsOwnNeedsNoProof)
{
    Instance depths(DEPTHS_OLD);
    depths.Kill(INCENDIUS);
    depths.proven.clear();
    EXPECT_TRUE(depths.Done(INCENDIUS));
    EXPECT_FALSE(depths.Done(GERSTAHN));
}

TEST(DcBossDone, ABossWithTwoNumbersKeepsItsOwn)
{
    Instance const depths(DEPTHS_OLD);
    EXPECT_EQ(depths.Boss(FLAMELASH).encounterIndex, 15u);
    EXPECT_EQ(depths.Boss(MAGMUS).encounterIndex, 17u);
    EXPECT_EQ(depths.Boss(EMPEROR).encounterIndex, 4u);
    EXPECT_TRUE(depths.Boss(EMPEROR).sharedIndex);
    for (std::size_t i = 1; i < depths.bosses.size(); ++i)
        EXPECT_LE(depths.bosses[i - 1].encounterIndex, depths.bosses[i].encounterIndex);
}

TEST(DcBossDone, SeveralSpawnsOfOneBossShareNothing)
{
    EXPECT_EQ(DcBossDone::SharedNumbers({{0, GERSTAHN}, {0, GERSTAHN}, {1, ROCCOR}}), 0u);
    EXPECT_EQ(DcBossDone::SharedNumbers(DEPTHS_NEW), 1u);
    EXPECT_EQ(DcBossDone::SharedNumbers({{40, GERSTAHN}, {40, ROCCOR}}), 0u);
}
