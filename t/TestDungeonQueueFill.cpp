/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "gtest/gtest.h"

#include <algorithm>
#include <set>
#include <vector>

#include "LFG.h"

#include "DungeonQueueFill/DcDungeonQueueFillJob.h"
#include "DungeonQueueFill/DcDungeonQueueFillPlanner.h"

using namespace DcDungeonQueueFillPlanner;

namespace
{
    // Fills are planned for a dungeon set, and the death-knight rows are gated
    // on its expansion as well as the level. Most of these cases care only
    // about the role arithmetic, so they plan for Wrath content.
    constexpr std::uint32_t kWrath = DcTestDungeonRegistry::kExpansionWrath;
    constexpr std::uint32_t kClassic = 0;
    constexpr std::uint32_t kTbc = 1;

    Human H(std::uint8_t mask)
    {
        Human h;
        h.roleMask = mask;
        return h;
    }

    std::size_t CountRole(Result const& r, std::uint8_t bit)
    {
        std::size_t n = 0;
        for (Slot const& s : r.slots)
            if (s.roleMask == bit)
                ++n;
        return n;
    }

    bool Contains(std::vector<std::uint8_t> const& v, std::uint8_t c)
    {
        return std::find(v.begin(), v.end(), c) != v.end();
    }

    // Was the planner FORCED to re-draw an avoided class for slot `i`? Only
    // when every class that role can field is either on the avoid list or
    // already taken by an EARLIER slot — slots are filled tank, healer, then
    // dps, so "earlier" is exactly what the draw had already spent when it got
    // here. The veto is documented as a preference that yields rather than
    // fail, and a party of four can genuinely swallow all four Wrath tank
    // classes, so the tests below assert "not repeated unless forced" rather
    // than an absolute the kernel never promised.
    bool VetoWasForced(Result const& r, std::size_t i, std::vector<std::uint8_t> const& avoid,
                       DcTestComp::Roster roster)
    {
        for (DcTestComp::Slot const& candidate : DcTestComp::RolePool(r.slots[i].role, roster))
        {
            if (Contains(avoid, candidate.classId))
                continue;
            bool spent = false;
            for (std::size_t j = 0; j < i; ++j)
                if (r.slots[j].classId == candidate.classId)
                    spent = true;
            if (!spent)
                return false;  // an alternative was available and not taken
        }
        return true;
    }

    // ---- the constants this kernel restates ------------------------------
    //
    // The planner deliberately spells the LFG role bits and party quotas out
    // rather than including a core header, so that it stays engine-free. That
    // is only safe while the two agree — this is the test that keeps them
    // honest, and the reason the restated values carry a comment saying so.

    TEST(DcDungeonQueueFillPlanner, RoleBitsMatchTheCore)
    {
        EXPECT_EQ(static_cast<std::uint8_t>(lfg::PLAYER_ROLE_NONE), kRoleNone);
        EXPECT_EQ(static_cast<std::uint8_t>(lfg::PLAYER_ROLE_LEADER), kRoleLeader);
        EXPECT_EQ(static_cast<std::uint8_t>(lfg::PLAYER_ROLE_TANK), kRoleTank);
        EXPECT_EQ(static_cast<std::uint8_t>(lfg::PLAYER_ROLE_HEALER), kRoleHealer);
        EXPECT_EQ(static_cast<std::uint8_t>(lfg::PLAYER_ROLE_DAMAGE), kRoleDamage);
    }

    TEST(DcDungeonQueueFillPlanner, QuotasMatchTheCore)
    {
        EXPECT_EQ(static_cast<std::size_t>(lfg::LFG_TANKS_NEEDED), kTanksNeeded);
        EXPECT_EQ(static_cast<std::size_t>(lfg::LFG_HEALERS_NEEDED), kHealersNeeded);
        EXPECT_EQ(static_cast<std::size_t>(lfg::LFG_DPS_NEEDED), kDpsNeeded);
        EXPECT_EQ(kTanksNeeded + kHealersNeeded + kDpsNeeded, kPartySize);
    }

    TEST(DcDungeonQueueFillPlanner, MaskForRoleKnowsTheThreeTokens)
    {
        EXPECT_EQ(kRoleTank, MaskForRole("tank"));
        EXPECT_EQ(kRoleHealer, MaskForRole("heal"));
        EXPECT_EQ(kRoleDamage, MaskForRole("dps"));
        EXPECT_EQ(kRoleNone, MaskForRole("healer"));  // not the token DcTestComp uses
        EXPECT_EQ(kRoleNone, MaskForRole(nullptr));
    }

    // ---- the deficit -----------------------------------------------------

    TEST(DcDungeonQueueFillPlanner, SoloTankNeedsAHealerAndThreeDps)
    {
        Result const r = Plan({H(kRoleTank)}, 80, kWrath, 1);
        ASSERT_EQ(Kind::Ok, r.kind);
        ASSERT_EQ(4u, r.slots.size());
        EXPECT_EQ(0u, CountRole(r, kRoleTank));
        EXPECT_EQ(1u, CountRole(r, kRoleHealer));
        EXPECT_EQ(3u, CountRole(r, kRoleDamage));
    }

    TEST(DcDungeonQueueFillPlanner, SoloHealerNeedsATankAndThreeDps)
    {
        Result const r = Plan({H(kRoleHealer)}, 80, kWrath, 1);
        ASSERT_EQ(Kind::Ok, r.kind);
        ASSERT_EQ(4u, r.slots.size());
        EXPECT_EQ(1u, CountRole(r, kRoleTank));
        EXPECT_EQ(0u, CountRole(r, kRoleHealer));
        EXPECT_EQ(3u, CountRole(r, kRoleDamage));
    }

    TEST(DcDungeonQueueFillPlanner, SoloDpsNeedsATankAHealerAndTwoDps)
    {
        Result const r = Plan({H(kRoleDamage)}, 80, kWrath, 1);
        ASSERT_EQ(Kind::Ok, r.kind);
        ASSERT_EQ(4u, r.slots.size());
        EXPECT_EQ(1u, CountRole(r, kRoleTank));
        EXPECT_EQ(1u, CountRole(r, kRoleHealer));
        EXPECT_EQ(2u, CountRole(r, kRoleDamage));
    }

    // Every legal party of one to four humans completes to exactly 1 tank /
    // 1 healer / 3 dps once the bots are added. An illegal one — roles that
    // cannot make that party at all — is refused by name instead.
    TEST(DcDungeonQueueFillPlanner, EveryLegalPartyCompletesToOneTankOneHealerThreeDps)
    {
        std::uint8_t const masks[] = {kRoleTank, kRoleHealer, kRoleDamage,
                                      kRoleTank | kRoleDamage,
                                      kRoleHealer | kRoleDamage,
                                      static_cast<std::uint8_t>(kRoleTank | kRoleHealer |
                                                                kRoleDamage)};
        for (std::uint8_t const a : masks)
            for (std::uint8_t const b : masks)
                for (std::uint8_t const c : masks)
                    for (std::uint8_t const d : masks)
                    {
                        std::vector<Human> const parties[4] = {
                            {H(a)}, {H(a), H(b)}, {H(a), H(b), H(c)}, {H(a), H(b), H(c), H(d)}};
                        for (std::vector<Human> const& humans : parties)
                        {
                            Result const r = Plan(humans, 80, kWrath, 7);
                            if (r.kind != Kind::Ok)
                            {
                                // The only legal refusal here: roles that
                                // cannot make a 1/1/3 party. The stock
                                // matchmaker could not complete it either.
                                EXPECT_EQ(Kind::Unresolvable, r.kind);
                                continue;
                            }

                            ASSERT_EQ(kPartySize - humans.size(), r.slots.size());

                            std::size_t tanks = 0, healers = 0, dps = 0;
                            for (std::uint8_t const m : r.humanRoles)
                            {
                                tanks += m == kRoleTank;
                                healers += m == kRoleHealer;
                                dps += m == kRoleDamage;
                            }
                            tanks += CountRole(r, kRoleTank);
                            healers += CountRole(r, kRoleHealer);
                            dps += CountRole(r, kRoleDamage);

                            EXPECT_EQ(kTanksNeeded, tanks);
                            EXPECT_EQ(kHealersNeeded, healers);
                            EXPECT_EQ(kDpsNeeded, dps);
                        }
                    }
    }

    // ---- multi-role humans ----------------------------------------------
    //
    // The bug these pin: a player may TICK several roles but plays exactly one
    // of them. Reading "tank or dps" as "tank and dps" leaves the fill one bot
    // short, and a four-man party never matches — the dungeon simply never
    // starts.

    TEST(DcDungeonQueueFillPlanner, AMultiRoleHumanStillNeedsFourBots)
    {
        std::uint8_t const pairs[] = {static_cast<std::uint8_t>(kRoleTank | kRoleDamage),
                                      static_cast<std::uint8_t>(kRoleTank | kRoleHealer),
                                      static_cast<std::uint8_t>(kRoleHealer | kRoleDamage),
                                      static_cast<std::uint8_t>(kRoleTank | kRoleHealer |
                                                                kRoleDamage)};
        for (std::uint8_t const mask : pairs)
            for (std::uint32_t seed = 1; seed <= 50; ++seed)
            {
                Result const r = Plan({H(mask)}, 80, kWrath, seed);
                ASSERT_EQ(Kind::Ok, r.kind);
                EXPECT_EQ(4u, r.slots.size()) << "mask " << int(mask) << " seed " << seed;

                // ...and the four fill exactly the seats the human does not.
                ASSERT_EQ(1u, r.humanRoles.size());
                std::size_t const tanks = CountRole(r, kRoleTank) +
                                          (r.humanRoles[0] == kRoleTank ? 1 : 0);
                std::size_t const healers = CountRole(r, kRoleHealer) +
                                            (r.humanRoles[0] == kRoleHealer ? 1 : 0);
                std::size_t const dps = CountRole(r, kRoleDamage) +
                                        (r.humanRoles[0] == kRoleDamage ? 1 : 0);
                EXPECT_EQ(kTanksNeeded, tanks);
                EXPECT_EQ(kHealersNeeded, healers);
                EXPECT_EQ(kDpsNeeded, dps);
            }
    }

    TEST(DcDungeonQueueFillPlanner, AMultiRoleHumanIsGivenOneOfTheirRolesAtRandom)
    {
        // Both of a "tank or dps" player's roles come up across seeds, and the
        // role they are given is always one they actually ticked.
        std::uint8_t const mask = kRoleTank | kRoleDamage;
        bool sawTank = false, sawDps = false;
        for (std::uint32_t seed = 1; seed <= 50; ++seed)
        {
            std::vector<std::uint8_t> const assigned = AssignHumanRoles({H(mask)}, seed);
            ASSERT_EQ(1u, assigned.size());
            EXPECT_TRUE(assigned[0] & mask) << "seed " << seed;
            sawTank |= assigned[0] == kRoleTank;
            sawDps |= assigned[0] == kRoleDamage;
        }
        EXPECT_TRUE(sawTank);
        EXPECT_TRUE(sawDps);
    }

    TEST(DcDungeonQueueFillPlanner, TheSameSeedAssignsTheSameHumanRoles)
    {
        // The draw is seeded, never rand(): a fill that trips a bug replays
        // from its log line, and this suite does not flake.
        std::uint8_t const all = kRoleTank | kRoleHealer | kRoleDamage;
        for (std::uint32_t seed = 1; seed <= 20; ++seed)
            EXPECT_EQ(AssignHumanRoles({H(all), H(all)}, seed),
                      AssignHumanRoles({H(all), H(all)}, seed));
    }

    TEST(DcDungeonQueueFillPlanner, TwoAllRoleHumansTakeTwoDifferentRoles)
    {
        std::uint8_t const all = kRoleTank | kRoleHealer | kRoleDamage;
        for (std::uint32_t seed = 1; seed <= 50; ++seed)
        {
            std::vector<std::uint8_t> const assigned = AssignHumanRoles({H(all), H(all)}, seed);
            ASSERT_EQ(2u, assigned.size());
            EXPECT_NE(kRoleNone, assigned[0]);
            EXPECT_NE(kRoleNone, assigned[1]);
            // Two tanks is not a party; two dps is.
            if (assigned[0] != kRoleDamage)
                EXPECT_NE(assigned[0], assigned[1]) << "seed " << seed;

            Result const r = Plan({H(all), H(all)}, 80, kWrath, seed);
            ASSERT_EQ(Kind::Ok, r.kind);
            EXPECT_EQ(3u, r.slots.size());
        }
    }

    // A random pick that ignored feasibility would refuse this party whenever
    // both players rolled tank. The draw is over the LEGAL assignments only.
    TEST(DcDungeonQueueFillPlanner, TwoTankOrDpsHumansAlwaysMakeAParty)
    {
        std::uint8_t const tankOrDps = kRoleTank | kRoleDamage;
        for (std::uint32_t seed = 1; seed <= 100; ++seed)
        {
            Result const r = Plan({H(tankOrDps), H(tankOrDps)}, 80, kWrath, seed);
            ASSERT_EQ(Kind::Ok, r.kind) << "seed " << seed;
            EXPECT_EQ(3u, r.slots.size());

            ASSERT_EQ(2u, r.humanRoles.size());
            EXPECT_FALSE(r.humanRoles[0] == kRoleTank && r.humanRoles[1] == kRoleTank);
        }
    }

    TEST(DcDungeonQueueFillPlanner, AHumanWhoTickedNothingIsUnresolvable)
    {
        Result const r = Plan({H(kRoleNone)}, 80, kWrath, 1);
        EXPECT_EQ(Kind::Unresolvable, r.kind);
        EXPECT_FALSE(r.detail.empty());
    }

    TEST(DcDungeonQueueFillPlanner, TwoTankOnlyHumansCannotMakeAParty)
    {
        Result const r = Plan({H(kRoleTank), H(kRoleTank)}, 80, kWrath, 1);
        EXPECT_EQ(Kind::Unresolvable, r.kind);
        EXPECT_FALSE(r.detail.empty());
    }

    TEST(DcDungeonQueueFillPlanner, FourDpsOnlyHumansCannotMakeAParty)
    {
        // Four DPS need a tank AND a healer, but only one slot is left.
        Result const r = Plan({H(kRoleDamage), H(kRoleDamage), H(kRoleDamage), H(kRoleDamage)},
                              80, kWrath, 1);
        EXPECT_EQ(Kind::Unresolvable, r.kind);
    }

    // ---- refusals --------------------------------------------------------

    TEST(DcDungeonQueueFillPlanner, AFullPartyIsRefused)
    {
        std::uint8_t const all = kRoleTank | kRoleHealer | kRoleDamage;
        Result const r = Plan({H(all), H(all), H(all), H(all), H(all)}, 80, kWrath, 1);
        EXPECT_EQ(Kind::PartyFull, r.kind);
        EXPECT_TRUE(r.slots.empty());
    }

    TEST(DcDungeonQueueFillPlanner, NoHumansIsRefused)
    {
        Result const r = Plan({}, 80, kWrath, 1);
        EXPECT_EQ(Kind::NoHumans, r.kind);
    }

    // ---- what the bots are ----------------------------------------------

    TEST(DcDungeonQueueFillPlanner, EveryBotGetsExactlyOneRoleBit)
    {
        // A bot offering two roles adds a branch CheckGroupRoles can resolve
        // into a party with no tank, so the deficit the planner computed would
        // not be the deficit the matchmaker sees.
        for (std::uint32_t seed = 1; seed <= 50; ++seed)
        {
            Result const r = Plan({H(kRoleDamage)}, 80, kWrath, seed);
            ASSERT_EQ(Kind::Ok, r.kind);
            for (Slot const& s : r.slots)
            {
                std::uint8_t const m = s.roleMask;
                EXPECT_TRUE(m == kRoleTank || m == kRoleHealer || m == kRoleDamage);
                EXPECT_EQ(m, MaskForRole(s.role));
            }
        }
    }

    TEST(DcDungeonQueueFillPlanner, FilledSlotsUseDistinctClasses)
    {
        for (std::uint32_t seed = 1; seed <= 50; ++seed)
        {
            Result const r = Plan({H(kRoleDamage)}, 80, kWrath, seed);
            ASSERT_EQ(Kind::Ok, r.kind);
            std::set<std::uint8_t> classes;
            for (Slot const& s : r.slots)
                classes.insert(s.classId);
            EXPECT_EQ(r.slots.size(), classes.size()) << "seed " << seed;
        }
    }

    TEST(DcDungeonQueueFillPlanner, TheSameSeedPlansTheSameParty)
    {
        Result const a = Plan({H(kRoleHealer)}, 80, kWrath, 12345);
        Result const b = Plan({H(kRoleHealer)}, 80, kWrath, 12345);
        ASSERT_EQ(a.slots.size(), b.slots.size());
        for (std::size_t i = 0; i < a.slots.size(); ++i)
        {
            EXPECT_EQ(a.slots[i].classId, b.slots[i].classId);
            EXPECT_STREQ(a.slots[i].specName, b.slots[i].specName);
        }
    }

    // ---- two dungeons in a row are not the same party --------------------
    //
    // The class draw is seeded, and the seed comes off a per-fill job id, so
    // successive fills already draw independently. Independent is not enough:
    // the tank pool is three classes deep before Wrath and four in it, so an
    // independent draw hands the player the same tank a quarter of the time.
    // `avoidClasses` carries the previous party, and these are the tests that
    // say it is actually consulted.

    TEST(DcDungeonQueueFillPlanner, AvoidedClassesAreNotDrawnWhileThePoolHasAlternatives)
    {
        for (std::uint32_t seed = 1; seed <= 300; ++seed)
        {
            Result const first = Plan({H(kRoleDamage)}, 80, kWrath, seed);
            ASSERT_EQ(Kind::Ok, first.kind);

            std::vector<std::uint8_t> avoid;
            for (Slot const& s : first.slots)
                avoid.push_back(s.classId);

            Result const second = Plan({H(kRoleDamage)}, 80, kWrath, seed + 1000, avoid);
            ASSERT_EQ(Kind::Ok, second.kind);
            for (std::size_t i = 0; i < second.slots.size(); ++i)
                if (Contains(avoid, second.slots[i].classId))
                    EXPECT_TRUE(VetoWasForced(second, i, avoid, DcTestComp::Roster::WithDeathKnights))
                        << "seed " << seed << ": re-drew class "
                        << static_cast<int>(second.slots[i].classId) << " for "
                        << second.slots[i].role << " with an alternative going spare";
        }
    }

    // The whole point, stated the way a player would put it: run two dungeons
    // back to back and the party is different. Vetoing a four-class party can
    // exhaust the four-deep Wrath tank pool, so this measures how often the
    // fill is forced to reuse anything at all rather than forbidding it — the
    // number that matters is that the overwhelming majority of back-to-back
    // fills share NOTHING.
    TEST(DcDungeonQueueFillPlanner, BackToBackFillsAlmostNeverShareAMember)
    {
        std::size_t identical = 0, sharedAny = 0;
        constexpr std::size_t kTrials = 500;
        for (std::uint32_t seed = 1; seed <= kTrials; ++seed)
        {
            Result const first = Plan({H(kRoleDamage)}, 80, kWrath, seed);
            ASSERT_EQ(Kind::Ok, first.kind);

            std::vector<std::uint8_t> avoid;
            for (Slot const& s : first.slots)
                avoid.push_back(s.classId);

            // The SAME seed as well: a fill must not be able to reproduce the
            // previous party even when the draw repeats itself exactly.
            Result const second = Plan({H(kRoleDamage)}, 80, kWrath, seed, avoid);
            ASSERT_EQ(Kind::Ok, second.kind);
            ASSERT_EQ(first.slots.size(), second.slots.size());

            std::size_t same = 0;
            for (std::size_t i = 0; i < first.slots.size(); ++i)
                if (first.slots[i].classId == second.slots[i].classId)
                    ++same;
            if (same)
                ++sharedAny;
            if (same == first.slots.size())
                ++identical;
        }

        // Never the same four. A repeat of any single member is the exhausted
        // -pool escape hatch and is rare; 5% leaves room for the pools to
        // change shape without turning this into a tripwire.
        EXPECT_EQ(0u, identical);
        EXPECT_LT(sharedAny, kTrials / 20);
    }

    // The veto is a preference, never a refusal. A tank pool three deep with
    // two of its classes already spoken for has to be allowed to repeat the
    // third rather than field a party with no tank.
    TEST(DcDungeonQueueFillPlanner, AnExhaustedPoolDropsTheVetoRatherThanTheParty)
    {
        // Veto every tank class there is, pre-Wrath (warrior, paladin, druid).
        std::vector<std::uint8_t> const allTanks = {1, 2, 11};
        for (std::uint32_t seed = 1; seed <= 100; ++seed)
        {
            Result const r = Plan({H(kRoleDamage)}, 80, kClassic, seed, allTanks);
            ASSERT_EQ(Kind::Ok, r.kind) << "seed " << seed;
            EXPECT_EQ(1u, CountRole(r, kRoleTank));
            EXPECT_EQ(1u, CountRole(r, kRoleHealer));
            EXPECT_EQ(2u, CountRole(r, kRoleDamage));
        }
    }

    // Distinctness within the party survives the veto: dropping a tier must
    // not let two slots land on one class.
    TEST(DcDungeonQueueFillPlanner, FilledSlotsStayDistinctUnderAnAvoidList)
    {
        std::vector<std::uint8_t> const avoidMost = {1, 2, 3, 4, 5, 6, 7, 8};
        for (std::uint32_t seed = 1; seed <= 200; ++seed)
        {
            Result const r = Plan({H(kRoleHealer)}, 80, kWrath, seed, avoidMost);
            ASSERT_EQ(Kind::Ok, r.kind);
            std::set<std::uint8_t> classes;
            for (Slot const& s : r.slots)
                classes.insert(s.classId);
            EXPECT_EQ(r.slots.size(), classes.size()) << "seed " << seed;
        }
    }

    TEST(DcDungeonQueueFillPlanner, TheSameSeedAndAvoidListPlanTheSameParty)
    {
        // Still no rand(): the avoid list is an ARGUMENT, so the kernel stays
        // pure and a fill replays from the seed in its log line.
        std::vector<std::uint8_t> const avoid = {1, 5, 8};
        for (std::uint32_t seed = 1; seed <= 50; ++seed)
        {
            Result const a = Plan({H(kRoleTank)}, 80, kWrath, seed, avoid);
            Result const b = Plan({H(kRoleTank)}, 80, kWrath, seed, avoid);
            ASSERT_EQ(a.slots.size(), b.slots.size());
            for (std::size_t i = 0; i < a.slots.size(); ++i)
            {
                EXPECT_EQ(a.slots[i].classId, b.slots[i].classId);
                EXPECT_STREQ(a.slots[i].specName, b.slots[i].specName);
            }
        }
    }

    // An empty avoid list is the no-history case, and must plan exactly what
    // the four-argument call always did — the default argument is not allowed
    // to move an old seed's party.
    TEST(DcDungeonQueueFillPlanner, AnEmptyAvoidListChangesNothing)
    {
        for (std::uint32_t seed = 1; seed <= 50; ++seed)
        {
            Result const a = Plan({H(kRoleDamage)}, 80, kWrath, seed);
            Result const b = Plan({H(kRoleDamage)}, 80, kWrath, seed, {});
            ASSERT_EQ(a.slots.size(), b.slots.size());
            for (std::size_t i = 0; i < a.slots.size(); ++i)
                EXPECT_EQ(a.slots[i].classId, b.slots[i].classId) << "seed " << seed;
        }
    }

    // ---- the draw the job shares -----------------------------------------
    //
    // The pool-character pick in DcDungeonQueueFillJob runs off this same
    // stream. It used to take the first free character of the class, which
    // handed every fill that rolled a warrior the SAME warrior — the single
    // biggest reason two dungeons in a row felt identical. It is a modulo draw
    // now, so what matters is that the stream actually spreads over a small
    // candidate list and never leaves it.
    TEST(DcDungeonQueueFillPlanner, NextRandCoversASmallCandidateListAndStaysInIt)
    {
        for (std::size_t count = 2; count <= 8; ++count)
        {
            std::set<std::size_t> seen;
            std::uint32_t state = 0x2545f491u ^ static_cast<std::uint32_t>(count);
            for (int i = 0; i < 400; ++i)
            {
                std::size_t const idx = NextRand(state) % count;
                ASSERT_LT(idx, count);
                seen.insert(idx);
            }
            EXPECT_EQ(count, seen.size()) << "candidates " << count;
        }
    }

    TEST(DcDungeonQueueFillPlanner, NextRandIsPureAndAdvances)
    {
        std::uint32_t a = 12345;
        std::uint32_t b = 12345;
        for (int i = 0; i < 100; ++i)
            EXPECT_EQ(NextRand(a), NextRand(b));
        EXPECT_EQ(a, b);

        // A stream that did not advance would hand every slot in a fill the
        // same draw.
        std::uint32_t c = 1;
        std::uint32_t const first = NextRand(c);
        EXPECT_NE(first, NextRand(c));
    }

    // ---- the death-knight level gate ------------------------------------

    TEST(DcDungeonQueueFillPlanner, NoDeathKnightBelowFiftyFive)
    {
        // A death knight's whole kit starts at 55, so a level-40 fill must
        // never draw one — it would be a party member with nothing to press.
        constexpr std::uint8_t kDeathKnight = 6;
        for (std::uint32_t seed = 1; seed <= 300; ++seed)
        {
            Result const r = Plan({H(kRoleDamage)}, DcTestComp::kDeathKnightMinLevel - 1, kWrath, seed);
            ASSERT_EQ(Kind::Ok, r.kind);
            for (Slot const& s : r.slots)
                EXPECT_NE(kDeathKnight, s.classId) << "seed " << seed;
        }
    }

    TEST(DcDungeonQueueFillPlanner, DeathKnightsAreOnTheTableAtFiftyFive)
    {
        constexpr std::uint8_t kDeathKnight = 6;
        bool seen = false;
        for (std::uint32_t seed = 1; seed <= 300 && !seen; ++seed)
        {
            Result const r = Plan({H(kRoleHealer)}, DcTestComp::kDeathKnightMinLevel, kWrath, seed);
            ASSERT_EQ(Kind::Ok, r.kind);
            for (Slot const& s : r.slots)
                if (s.classId == kDeathKnight)
                    seen = true;
        }
        EXPECT_TRUE(seen);
    }

    TEST(DcDungeonQueueFillPlanner, RosterFollowsTheDeathKnightFloorAndTheExpansion)
    {
        EXPECT_EQ(DcTestComp::Roster::NoDeathKnights,
                  RosterFor(DcTestComp::kDeathKnightMinLevel - 1, kWrath));
        EXPECT_EQ(DcTestComp::Roster::WithDeathKnights,
                  RosterFor(DcTestComp::kDeathKnightMinLevel, kWrath));
        EXPECT_EQ(DcTestComp::Roster::WithDeathKnights, RosterFor(80, kWrath));

        // Both halves of the gate, the way DcTestRunJob applies them: a
        // level-80 party running classic or TBC content still draws no death
        // knight.
        EXPECT_EQ(DcTestComp::Roster::NoDeathKnights, RosterFor(80, kClassic));
        EXPECT_EQ(DcTestComp::Roster::NoDeathKnights, RosterFor(80, kTbc));
    }

    // The live failure this pins: a level-60 player queued a TBC random, the
    // fill drew a death knight, and that bot could not enter the queue at all
    // — no pool death knight has the starting chain LFGMgr demands, so the
    // fill sat in queueing until it timed out and the dungeon never started.
    TEST(DcDungeonQueueFillPlanner, NoDeathKnightForPreWrathContent)
    {
        constexpr std::uint8_t kDeathKnight = 6;
        for (std::uint32_t const expansion : {kClassic, kTbc})
            for (std::uint32_t seed = 1; seed <= 300; ++seed)
            {
                Result const r = Plan({H(kRoleDamage)}, 80, expansion, seed);
                ASSERT_EQ(Kind::Ok, r.kind);
                for (Slot const& s : r.slots)
                    EXPECT_NE(kDeathKnight, s.classId) << "expansion " << expansion
                                                       << " seed " << seed;
            }
    }

    // ---- the job's stage table ------------------------------------------

    using Stage = DcDungeonQueueFillJob::Stage;

    TEST(DcDungeonQueueFillJob, EveryStageHasItsOwnName)
    {
        Stage const stages[] = {Stage::Observed,  Stage::Planning,  Stage::Claiming,
                                Stage::LoggingIn, Stage::Evicting,  Stage::Provisioning,
                                Stage::Sanitizing, Stage::Queueing, Stage::Waiting,
                                Stage::Formed,    Stage::Releasing, Stage::Done};
        std::set<std::string> names;
        for (Stage const s : stages)
        {
            std::string const name = DcDungeonQueueFillJob::StageName(s);
            EXPECT_NE("?", name);
            names.insert(name);
        }
        EXPECT_EQ(sizeof(stages) / sizeof(stages[0]), names.size());
    }

    // The "did the player change their mind mid-setup" watch is expressed as a
    // RANGE over this enum (Claiming..Queueing), so reordering it silently
    // changes which stages notice a cancelled queue. Pin the order.
    TEST(DcDungeonQueueFillJob, SetupStagesAreContiguousAndOrdered)
    {
        EXPECT_LT(Stage::Observed, Stage::Planning);
        EXPECT_LT(Stage::Planning, Stage::Claiming);
        EXPECT_LT(Stage::Claiming, Stage::LoggingIn);
        // The capital eviction sits between login and the factory roll: every
        // stage after it may assume the bot is standing in the open world.
        EXPECT_LT(Stage::LoggingIn, Stage::Evicting);
        EXPECT_LT(Stage::Evicting, Stage::Provisioning);
        EXPECT_LT(Stage::Provisioning, Stage::Sanitizing);
        EXPECT_LT(Stage::Sanitizing, Stage::Queueing);
        EXPECT_LT(Stage::Queueing, Stage::Waiting);
        EXPECT_LT(Stage::Waiting, Stage::Formed);
        EXPECT_LT(Stage::Formed, Stage::Releasing);
        EXPECT_LT(Stage::Releasing, Stage::Done);
    }
}

// A Conquest of Azeroth pool: the plan keeps the role arithmetic and leaves the
// class to the claim (CoA slots, no stock class or premade template).
TEST(DcDungeonQueueFillPlanner, CoaPoolPlansCoaSlotsForEveryRole)
{
    Result const r = Plan({H(kRoleHealer)}, 18, kClassic, 1234, {}, /*coaClasses*/ true);
    ASSERT_EQ(r.kind, Kind::Ok);
    ASSERT_EQ(r.slots.size(), 4u);
    EXPECT_EQ(CountRole(r, kRoleTank), 1u);
    EXPECT_EQ(CountRole(r, kRoleHealer), 0u);
    EXPECT_EQ(CountRole(r, kRoleDamage), 3u);
    for (Slot const& s : r.slots)
    {
        EXPECT_TRUE(s.anyCoaClass);
        EXPECT_EQ(s.classId, 0u);
        EXPECT_EQ(s.roleMask, MaskForRole(s.role));
    }
}

// Same humans, same seed, stock pool: the stock draw, untouched.
TEST(DcDungeonQueueFillPlanner, StockPoolStillDrawsStockClasses)
{
    Result const stock = Plan({H(kRoleHealer)}, 18, kClassic, 1234);
    Result const explicitStock = Plan({H(kRoleHealer)}, 18, kClassic, 1234, {}, false);
    ASSERT_EQ(stock.kind, Kind::Ok);
    ASSERT_EQ(stock.slots.size(), explicitStock.slots.size());
    for (std::size_t i = 0; i < stock.slots.size(); ++i)
    {
        EXPECT_FALSE(stock.slots[i].anyCoaClass);
        EXPECT_GE(stock.slots[i].classId, 1u);
        EXPECT_LE(stock.slots[i].classId, 11u);
        EXPECT_EQ(stock.slots[i].classId, explicitStock.slots[i].classId);
    }
}

// The unresolvable cases are refused before the pool kind matters.
TEST(DcDungeonQueueFillPlanner, CoaPoolStillRefusesTwoTankOnlyPlayers)
{
    Result const r = Plan({H(kRoleTank), H(kRoleTank)}, 18, kClassic, 1, {}, true);
    EXPECT_EQ(r.kind, Kind::Unresolvable);
    EXPECT_TRUE(r.slots.empty());
}

TEST(DcDungeonQueueFillPlanner, PickCoaCandidateSkipsUnableClasses)
{
    std::vector<std::uint8_t> const classes = {12, 13, 14, 13};
    std::set<std::uint8_t> const unable = {12, 14};
    for (std::uint32_t seed = 0; seed < 50; ++seed)
    {
        std::uint32_t state = seed;
        std::ptrdiff_t const i = PickCoaCandidate(classes, unable, {}, state);
        ASSERT_GE(i, 0);
        EXPECT_EQ(classes[std::size_t(i)], 13u);
    }
}

TEST(DcDungeonQueueFillPlanner, PickCoaCandidatePrefersAClassNotFielded)
{
    std::vector<std::uint8_t> const classes = {15, 16, 15, 15};
    std::set<std::uint8_t> const used = {15};
    for (std::uint32_t seed = 0; seed < 50; ++seed)
    {
        std::uint32_t state = seed;
        std::ptrdiff_t const i = PickCoaCandidate(classes, {}, used, state);
        ASSERT_GE(i, 0);
        EXPECT_EQ(classes[std::size_t(i)], 16u);
    }
}

// A pool of one class already fielded still fills the slot: variety is a
// preference, never a reason to fail.
TEST(DcDungeonQueueFillPlanner, PickCoaCandidateRepeatsAClassRatherThanFail)
{
    std::vector<std::uint8_t> const classes = {15, 15};
    std::uint32_t state = 7;
    std::ptrdiff_t const i = PickCoaCandidate(classes, {}, {15}, state);
    EXPECT_GE(i, 0);
}

TEST(DcDungeonQueueFillPlanner, PickCoaCandidateFailsWhenEveryClassIsUnable)
{
    std::uint32_t state = 7;
    EXPECT_EQ(PickCoaCandidate({12, 12}, {12}, {}, state), -1);
    EXPECT_EQ(PickCoaCandidate({}, {}, {}, state), -1);
}

// Nine classes in twenty-one heal. Right after a start none is known yet: the slot
// goes on until it draws one, however many classes it has to rule out first.
TEST(DcDungeonQueueFillPlanner, ACoaSlotGoesOnUntilAClassPlaysTheRole)
{
    std::vector<std::uint8_t> classes;
    for (std::uint8_t c = 12; c < 33; ++c)
        classes.push_back(c);
    std::size_t mostRefused = 0;
    for (std::uint32_t seed = 1; seed <= 200; ++seed)
    {
        std::set<std::uint8_t> unable;
        std::uint8_t redraws = 0;
        std::uint32_t state = seed;
        std::ptrdiff_t i = PickCoaCandidate(classes, unable, {}, state);
        while (i >= 0 && classes[i] >= 21)
        {
            unable.insert(classes[i]);
            ASSERT_TRUE(TakeCoaRedraw(redraws, /*classRefused*/ true));
            i = PickCoaCandidate(classes, unable, {}, state);
        }
        ASSERT_GE(i, 0);
        mostRefused = std::max(mostRefused, unable.size());
    }
    EXPECT_GT(mostRefused, std::size_t(COA_REDRAWS_MAX));
}

// A character refused for itself, its class open: a few tries, no more.
TEST(DcDungeonQueueFillPlanner, ACoaSlotHasAFewTriesWhenTheClassIsNotAtFault)
{
    std::uint8_t redraws = 0;
    for (std::uint8_t n = 0; n < COA_REDRAWS_MAX; ++n)
        EXPECT_TRUE(TakeCoaRedraw(redraws, /*classRefused*/ false));
    EXPECT_FALSE(TakeCoaRedraw(redraws, /*classRefused*/ false));
    EXPECT_TRUE(TakeCoaRedraw(redraws, /*classRefused*/ true));
}

TEST(DcDungeonQueueFillPlanner, SetupIsBoundedRedrawsIncluded)
{
    EXPECT_FALSE(SetupTookTooLong(0, 60000));
    // The queue refuses the first bot and every one drawn after it: not cut short.
    EXPECT_FALSE(SetupTookTooLong((1 + COA_REDRAWS_MAX) * 60000, 60000));
    EXPECT_FALSE(SetupTookTooLong(359999, 60000));
    EXPECT_TRUE(SetupTookTooLong(360000, 60000));
}

TEST(DcDungeonQueueFillPlanner, BotsWaitForAnOfflinePlayerOfAFormedGroup)
{
    EXPECT_TRUE(WaitsForPlayer(/*formed*/ true, /*stillMember*/ true, 0));
    EXPECT_TRUE(WaitsForPlayer(true, true, PLAYER_AWAY_MS - 1));
    EXPECT_FALSE(WaitsForPlayer(true, true, PLAYER_AWAY_MS));
    // Put out of the group, or the group is gone: nobody comes back to it.
    EXPECT_FALSE(WaitsForPlayer(true, /*stillMember*/ false, 0));
    // Still in the queue: released at once.
    EXPECT_FALSE(WaitsForPlayer(/*formed*/ false, false, 0));
    EXPECT_FALSE(WaitsForPlayer(false, true, 0));
}

TEST(DcDungeonQueueFillPlanner, TheRunIsHeldOnceWhileNobodyIsOnline)
{
    EXPECT_TRUE(HoldsTheRun(/*anyPlayerOnline*/ false, /*alreadyHeld*/ false));
    EXPECT_FALSE(HoldsTheRun(false, true));
    // Another player of the group is still there: the run is theirs.
    EXPECT_FALSE(HoldsTheRun(true, false));
    EXPECT_FALSE(HoldsTheRun(true, true));
}

TEST(DcDungeonQueueFillPlanner, PickCoaCandidateReplaysFromItsSeed)
{
    std::vector<std::uint8_t> const classes = {12, 13, 14, 15, 16, 17};
    std::uint32_t a = 99, b = 99;
    for (int n = 0; n < 10; ++n)
        EXPECT_EQ(PickCoaCandidate(classes, {}, {}, a), PickCoaCandidate(classes, {}, {}, b));
}

// ---- the player threshold (DungeonQueueFill.MaxHumansOnline) ---------------

TEST(DcDungeonQueueFillPlanner, FillOpensBelowThePlayerThreshold)
{
    // Default settings: Enable 0, MaxHumansOnline 5.
    EXPECT_TRUE(FillOpen(false, 5, 0));
    EXPECT_TRUE(FillOpen(false, 5, 4));
    EXPECT_FALSE(FillOpen(false, 5, 5));
    EXPECT_FALSE(FillOpen(false, 5, 6));
    EXPECT_TRUE(FillPossible(false, 5));
}

TEST(DcDungeonQueueFillPlanner, EnableForcesTheFillWhateverTheCount)
{
    for (std::uint32_t const humans : {0u, 4u, 5u, 6u, 500u})
    {
        EXPECT_TRUE(FillOpen(true, 5, humans)) << humans;
        EXPECT_TRUE(FillOpen(true, 0, humans)) << humans;
    }
    EXPECT_TRUE(FillPossible(true, 0));
}

TEST(DcDungeonQueueFillPlanner, ZeroThresholdLeavesEnableAlone)
{
    for (std::uint32_t const humans : {0u, 4u, 5u, 6u})
        EXPECT_FALSE(FillOpen(false, 0, humans)) << humans;
    EXPECT_FALSE(FillPossible(false, 0));
}

TEST(DcDungeonQueueFillPlanner, ThresholdOfOneMeansNoOneElseOnline)
{
    // The queueing player counts, so a threshold of 1 never opens.
    EXPECT_FALSE(FillOpen(false, 1, 1));
    EXPECT_TRUE(FillOpen(false, 2, 1));
}

// The failure notice tells the player why, in plain words, and keeps the
// sentence they knew when there is no reason to give.
TEST(DcDungeonQueueFillPlanner, FailureNoticeCarriesThePlayerReason)
{
    EXPECT_EQ(FailureNotice(NoProposalIn(120)),
              "|cffff8000[Dungeon Finder]|r Could not fill your group this time "
              "(no group proposal in 120 s) \xe2\x80\x94 you are still queued normally.");
    EXPECT_EQ(FailureNotice(""),
              "|cffff8000[Dungeon Finder]|r Could not fill your group this time "
              "\xe2\x80\x94 you are still queued normally.");
}

TEST(DcDungeonQueueFillPlanner, NoBotForRoleNamesTheRoleInPlainWords)
{
    EXPECT_EQ(NoBotForRole("tank"), "no bot can play tank");
    EXPECT_EQ(NoBotForRole("heal"), "no bot can play healer");
    EXPECT_EQ(NoBotForRole("dps"), "no bot can play damage");
}

// Self-found: the factory keeps a reserve bot's level, so only one already in
// the dungeon's band may fill; elsewhere any level may, the roll levels it.
TEST(DcDungeonQueueFillPlanner, SelfFoundReserveMustAlreadyBeInTheBand)
{
    EXPECT_FALSE(ReserveLevelFits(true, 1, 18, 23));
    EXPECT_FALSE(ReserveLevelFits(true, 24, 18, 23));
    EXPECT_TRUE(ReserveLevelFits(true, 18, 18, 23));
    EXPECT_TRUE(ReserveLevelFits(true, 23, 18, 23));
    EXPECT_TRUE(ReserveLevelFits(false, 1, 18, 23));
    EXPECT_EQ(FailureNotice(NoSelfFoundBotInBand(18, 23)),
              "|cffff8000[Dungeon Finder]|r Could not fill your group this time (this is a self-found realm and no "
              "reserve bot is between level 18 and 23) \xe2\x80\x94 you are still queued normally.");
}

// The core let the player in: his own level is in the band, whatever his client's table says.
TEST(DcDungeonQueueFillPlanner, ThePlayersOwnLevelIsAlwaysInTheBand)
{
    using Band = std::pair<std::uint32_t, std::uint32_t>;
    EXPECT_EQ(LevelBand({{15, 60}}, 58), Band(15, 60));  // the core's highest level, not the client's 59
    EXPECT_EQ(LevelBand({{15, 59}}, 60), Band(15, 60));
    EXPECT_EQ(LevelBand({{18, 23}}, 16), Band(16, 23));  // let in earlier, by the target level
    EXPECT_EQ(LevelBand({{15, 60}, {18, 23}}, 20), Band(18, 23));
    EXPECT_EQ(LevelBand({{40, 50}, {20, 30}}, 35), Band(35, 35));  // no level in common
    EXPECT_EQ(LevelBand({}, 35), Band(0, 255));
}

// A self-found bot near the player's level is looked for first, any level of the band last.
TEST(DcDungeonQueueFillPlanner, TheReserveIsSearchedNearThePlayerFirst)
{
    EXPECT_TRUE(WithinReach(55, 60, RESERVE_REACH[0]));
    EXPECT_FALSE(WithinReach(54, 60, RESERVE_REACH[0]));
    EXPECT_TRUE(WithinReach(25, 20, RESERVE_REACH[0]));
    EXPECT_TRUE(WithinReach(50, 60, RESERVE_REACH[1]));
    EXPECT_TRUE(WithinReach(15, 60, RESERVE_REACH[2]));
}

// Every class of the role near the player's level, then the planned class farther off.
TEST(DcDungeonQueueFillPlanner, AnotherClassNearThePlayerBeatsThePlannedOneFarOff)
{
    std::vector<std::pair<std::uint8_t, std::uint32_t>> reserve = {{1, 15}, {2, 60}};  // class, level
    std::vector<std::uint8_t> const classes = {1, 2};  // the planned one first
    std::uint32_t const player = 60;
    std::uint32_t taken = 0;
    int calls = 0;
    auto const claim = [&](std::uint8_t classId, std::uint32_t reach)
    {
        ++calls;
        for (auto const& [owner, level] : reserve)
            if (owner == classId && WithinReach(level, player, reach))
            {
                taken = level;
                return true;
            }
        return false;
    };
    EXPECT_EQ(ClaimNearestClass(classes, true, claim), 1);
    EXPECT_EQ(taken, 60u);

    // Both near: the planned one.
    reserve = {{1, 57}, {2, 60}};
    EXPECT_EQ(ClaimNearestClass(classes, true, claim), 0);

    // Nobody near: the far one still fills the place.
    reserve = {{1, 15}};
    EXPECT_EQ(ClaimNearestClass(classes, true, claim), 0);
    EXPECT_EQ(taken, 15u);

    // The bots are levelled: one pass, in the order of the classes.
    reserve.clear();
    calls = 0;
    EXPECT_EQ(ClaimNearestClass(classes, false, claim), -1);
    EXPECT_EQ(calls, 2);
}
