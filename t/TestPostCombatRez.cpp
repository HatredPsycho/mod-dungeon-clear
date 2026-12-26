/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "gtest/gtest.h"

#include "DcRezDecision.h"

using DcRezDecision::Decide;
using DcRezDecision::Inputs;
using DcRezDecision::Member;
using DcRezDecision::Outcome;
using DcRezDecision::Reason;
using DcRezDecision::Result;

namespace
{
    // A five-member party, everyone alive. Roster (group order):
    // [0] prot-paladin leader tank (rez class, not healer),
    // [1] priest healer bot,
    // [2] mage DPS bot (no rez class),
    // [3] warrior DPS bot (no rez class),
    // [4] human warlock (no rez class, not a bot).
    // Individual tests flip deaths / classes / roles off this base.
    std::vector<Member> BaseParty()
    {
        Member tank;   tank.canRezClass = true; tank.isTankRole = true; tank.isBot = true;
        Member healer; healer.canRezClass = true; healer.isHealerRole = true; healer.isBot = true;
        Member mage;   mage.isBot = true;
        Member warr;   warr.isBot = true;
        Member human;  // the real player's seat
        return {tank, healer, mage, warr, human};
    }

    Inputs BaseInputs()
    {
        Inputs in;
        in.enabled = true;
        in.nowMs = 100000;
        in.pendingSinceMs = 0;   // clock not yet stamped
        in.timeoutMs = 90000;
        in.partyEngaged = false;
        return in;
    }
}

// ---- no work to do --------------------------------------------------------------

TEST(DcRezDecisionTest, NoDeathsIsNone)
{
    Result const r = Decide(BaseInputs(), BaseParty());
    EXPECT_EQ(r.outcome, Outcome::None);
    EXPECT_EQ(r.reason, Reason::NoDeaths);
}

TEST(DcRezDecisionTest, EmptyRosterIsNone)
{
    Result const r = Decide(BaseInputs(), {});
    EXPECT_EQ(r.outcome, Outcome::None);
    EXPECT_EQ(r.reason, Reason::NoDeaths);
}

TEST(DcRezDecisionTest, FeatureDisabledIsNone)
{
    // With the feature off the kernel stands down entirely — outcome None, so
    // recovery machinery is inert. The glue converts this into the classic
    // immediate disable-on-death.
    auto party = BaseParty();
    party[2].isDead = true;
    Inputs in = BaseInputs();
    in.enabled = false;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::None);
    EXPECT_EQ(r.reason, Reason::Disabled);
}

// ---- election -------------------------------------------------------------------

TEST(DcRezDecisionTest, DeadDpsWithHealerBotHoldsRecovering)
{
    auto party = BaseParty();
    party[2].isDead = true;
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::Recovering);
    EXPECT_EQ(r.rezzerIdx, 1);  // the priest healer, not the paladin tank at [0]
    EXPECT_EQ(r.targetIdx, 2);
}

TEST(DcRezDecisionTest, HealerElectedBeforeEarlierNonHealerRezzer)
{
    // The paladin tank sits FIRST in group order and can rez, but a living
    // healer always outranks a non-healer rezzer.
    auto party = BaseParty();
    party[3].isDead = true;
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.rezzerIdx, 1);
}

TEST(DcRezDecisionTest, NonHealerRezzerElectedWhenHealerIsTheCorpse)
{
    // The healer is the one who died -> the prot paladin leader rezzes
    // (the leader-rung case: the rez rung outranks the boss pull).
    auto party = BaseParty();
    party[1].isDead = true;
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::Recovering);
    EXPECT_EQ(r.rezzerIdx, 0);
    EXPECT_EQ(r.targetIdx, 1);
}

TEST(DcRezDecisionTest, RezzerDiedReelectsNextCandidate)
{
    // Stateless re-election: the priest (the natural pick) is dead too, so the
    // next living candidate — the paladin tank — is elected. No stored rezzer
    // GUID exists to go stale.
    auto party = BaseParty();
    party[1].isDead = true;
    party[2].isDead = true;
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.rezzerIdx, 0);
    EXPECT_EQ(r.targetIdx, 1);  // dead healer outranks dead DPS as the target
}

TEST(DcRezDecisionTest, HumanOnlyRezzerWaits)
{
    // The only living rez class is the human -> hold and prompt, never drive.
    auto party = BaseParty();
    party[0].isDead = true;
    party[1].isDead = true;
    party[4].canRezClass = true;  // the human is (say) a shaman
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::WaitingOnHuman);
    EXPECT_EQ(r.rezzerIdx, 4);
}

// ---- target priority ------------------------------------------------------------

TEST(DcRezDecisionTest, DeadHealerOutranksDeadDps)
{
    auto party = BaseParty();
    party[1].isDead = true;
    party[2].isDead = true;
    EXPECT_EQ(Decide(BaseInputs(), party).targetIdx, 1);
}

TEST(DcRezDecisionTest, DeadTankOutranksDeadDpsWhenNoHealerDown)
{
    auto party = BaseParty();
    party[0].isDead = true;
    party[3].isDead = true;
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.targetIdx, 0);
    EXPECT_EQ(r.rezzerIdx, 1);  // the healer raises the tank
}

TEST(DcRezDecisionTest, GroupOrderBreaksTargetTies)
{
    auto party = BaseParty();
    party[2].isDead = true;
    party[3].isDead = true;
    EXPECT_EQ(Decide(BaseInputs(), party).targetIdx, 2);
}

// ---- disable verdicts -----------------------------------------------------------

TEST(DcRezDecisionTest, FullWipeDisables)
{
    auto party = BaseParty();
    for (Member& m : party)
        m.isDead = true;
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.outcome, Outcome::Disable);
    EXPECT_EQ(r.reason, Reason::Wipe);
}

TEST(DcRezDecisionTest, NoRezClassAliveDisables)
{
    // Both rez classes are the corpses; the survivors are mage/warrior/warlock.
    auto party = BaseParty();
    party[0].isDead = true;
    party[1].isDead = true;
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.outcome, Outcome::Disable);
    EXPECT_EQ(r.reason, Reason::NoRezzer);
}

// ...but NOT while the survivors are still swinging. The sole healer dying is the
// normal shape of a hard heroic pull and the remaining four finishing the pack is a
// normal way for it to end; disabling on the spot ends a run that is being won. Two
// runs in tp-20260805-005412-1 died exactly this way, with four members alive.
TEST(DcRezDecisionTest, NoRezClassAliveHoldsWhileThePartyIsStillFighting)
{
    auto party = BaseParty();
    party[0].isDead = true;
    party[1].isDead = true;
    auto in = BaseInputs();
    in.partyEngaged = true;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::NoRezzerInFight);
    // A corpse is still named, so the hold can be announced against someone.
    EXPECT_GE(r.targetIdx, 0);
    // Nobody is elected to rez — there is nobody who can.
    EXPECT_EQ(r.rezzerIdx, -1);
}

// And the hold is only a deferral: the instant the fight ends the verdict is the
// classic disable again, so the run still terminates rather than idling to the
// no-progress watchdog.
TEST(DcRezDecisionTest, NoRezClassDisablesOnceTheFightEnds)
{
    auto party = BaseParty();
    party[0].isDead = true;
    party[1].isDead = true;
    auto in = BaseInputs();
    in.partyEngaged = true;
    EXPECT_EQ(Decide(in, party).reason, Reason::NoRezzerInFight);
    in.partyEngaged = false;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::Disable);
    EXPECT_EQ(r.reason, Reason::NoRezzer);
}

// ---- the NoRezzer floor ---------------------------------------------------------
//
// The hold above was still one tick wide, and one tick of quiet is not a fight
// ending. Three shapes, all from tp-20260808-162331-1, where 8 of 20 failures were
// this branch and every one had 2-4 members alive.

namespace
{
    // The party from the two thrown-away Kael'thas runs: sole rezzer dead, four
    // alive, nothing swinging, everyone still carrying the boss's combat flag.
    Inputs FloorInputs()
    {
        Inputs in = BaseInputs();
        in.noRezzerQuietGraceMs = 12000;
        in.noRezzerHoldMaxMs = 60000;
        in.noRezzerSinceMs = in.nowMs;
        return in;
    }

    std::vector<Member> NoRezzerParty()
    {
        auto party = BaseParty();
        party[0].isDead = true;  // the rez-class tank
        party[1].isDead = true;  // the rez-class healer
        return party;
    }
}

// Kael'thas spends 11 seconds immune, passive and summonless at 1 HP before he
// kills himself. For all 11 the party reads unengaged while still flagged by him —
// and tr-20260808-162337-13 was disabled two seconds after its tank was logged
// kiting him through gravity lapse, four members alive, three bosses down.
TEST(DcRezDecisionTest, NoRezClassHoldsWhileSurvivorsAreStillCombatFlagged)
{
    auto in = FloorInputs();
    in.partyEngaged = false;
    in.anySurvivorCombatFlagged = true;
    Result const r = Decide(in, NoRezzerParty());
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::NoRezzerInFight);
}

// Unflagged too, but only just: the silence has to LAST before it counts as the
// fight being over.
TEST(DcRezDecisionTest, NoRezClassHoldsUntilTheQuietHasHeldItsGrace)
{
    auto in = FloorInputs();
    in.noRezzerQuietSinceMs = in.nowMs - 11999;
    EXPECT_EQ(Decide(in, NoRezzerParty()).reason, Reason::NoRezzerInFight);

    in.noRezzerQuietSinceMs = in.nowMs - 12000;
    Result const r = Decide(in, NoRezzerParty());
    EXPECT_EQ(r.outcome, Outcome::Disable);
    EXPECT_EQ(r.reason, Reason::NoRezzer);
}

// A quiet clock that never started (the glue only stamps it once the party reads
// both unengaged and unflagged) must not read as "quiet for long enough".
TEST(DcRezDecisionTest, NoRezClassHoldsWhileTheQuietClockIsUnarmed)
{
    auto in = FloorInputs();
    in.noRezzerQuietSinceMs = 0;
    EXPECT_EQ(Decide(in, NoRezzerParty()).reason, Reason::NoRezzerInFight);
}

// ...and the flag hold is CAPPED, so a flag nothing ever clears degrades to the
// old verdict instead of hanging the run open forever.
TEST(DcRezDecisionTest, NoRezClassDisablesOnceTheFlagHoldHitsItsCeiling)
{
    auto in = FloorInputs();
    in.anySurvivorCombatFlagged = true;
    in.noRezzerSinceMs = in.nowMs - 59999;
    EXPECT_EQ(Decide(in, NoRezzerParty()).reason, Reason::NoRezzerInFight);

    in.noRezzerSinceMs = in.nowMs - 60000;
    Result const r = Decide(in, NoRezzerParty());
    EXPECT_EQ(r.outcome, Outcome::Disable);
    EXPECT_EQ(r.reason, Reason::NoRezzer);
}

// The ceiling outranks an active fight too — otherwise a party permanently pinned
// by something it cannot kill would hold a dead run open indefinitely.
TEST(DcRezDecisionTest, TheFlagHoldCeilingOutranksEngagement)
{
    auto in = FloorInputs();
    in.partyEngaged = true;
    in.noRezzerSinceMs = in.nowMs - 60000;
    EXPECT_EQ(Decide(in, NoRezzerParty()).reason, Reason::NoRezzer);
}

// With the floor left at its defaults (both graces 0) the branch behaves exactly
// as it did before it existed — the property every pre-floor test above relies on.
TEST(DcRezDecisionTest, TheFloorIsInertAtItsDefaults)
{
    auto in = BaseInputs();
    in.partyEngaged = false;
    EXPECT_EQ(Decide(in, NoRezzerParty()).reason, Reason::NoRezzer);
}

// A full wipe outranks the in-fight hold: with nobody alive there is no fight to
// finish, and Reason::Wipe is reached before the rezzer election either way.
TEST(DcRezDecisionTest, AFullWipeStillDisablesEvenIfFlaggedEngaged)
{
    auto party = BaseParty();
    for (auto& m : party)
        m.isDead = true;
    auto in = BaseInputs();
    in.partyEngaged = true;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::Disable);
    EXPECT_EQ(r.reason, Reason::Wipe);
}

// ---- the recovery clock ---------------------------------------------------------

TEST(DcRezDecisionTest, TimeoutExpiryDisables)
{
    auto party = BaseParty();
    party[2].isDead = true;
    Inputs in = BaseInputs();
    in.pendingSinceMs = 1000;
    in.nowMs = 1000 + in.timeoutMs;  // exactly at the budget
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::Disable);
    EXPECT_EQ(r.reason, Reason::TimedOut);
}

TEST(DcRezDecisionTest, RaidTimeoutStandsDownInsteadOfDisabling)
{
    auto party = BaseParty();
    party[2].isDead = true;
    Inputs in = BaseInputs();
    in.standDownOnTimeout = true;
    in.pendingSinceMs = 1000;
    in.nowMs = 1000 + in.timeoutMs;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::None);
    EXPECT_EQ(r.reason, Reason::StalledStandDown);
    EXPECT_EQ(r.rezzerIdx, -1);

    // Before the budget runs out the raid still holds for the raise.
    in.nowMs = 1000 + in.timeoutMs - 1;
    EXPECT_EQ(Decide(in, party).outcome, Outcome::Hold);
}

TEST(DcRezDecisionTest, RaidWipeStillWipesWithTimeoutStandDown)
{
    auto party = BaseParty();
    for (auto& m : party)
        m.isDead = true;
    Inputs in = BaseInputs();
    in.standDownOnTimeout = true;
    in.pendingSinceMs = 1000;
    in.nowMs = 1000 + in.timeoutMs;
    EXPECT_EQ(Decide(in, party).reason, Reason::Wipe);
}

TEST(DcRezDecisionTest, JustUnderTimeoutStillHolds)
{
    auto party = BaseParty();
    party[2].isDead = true;
    Inputs in = BaseInputs();
    in.pendingSinceMs = 1000;
    in.nowMs = 1000 + in.timeoutMs - 1;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::Recovering);
}

TEST(DcRezDecisionTest, CombatFreezesTheTimeout)
{
    // A mid-recovery add pull must not burn the budget: with the party (still)
    // in combat an expired clock does NOT disable.
    auto party = BaseParty();
    party[2].isDead = true;
    Inputs in = BaseInputs();
    in.pendingSinceMs = 1000;
    in.nowMs = 1000 + in.timeoutMs * 10;
    in.partyEngaged = true;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::Recovering);
}

TEST(DcRezDecisionTest, UnstampedClockNeverTimesOut)
{
    // pendingSinceMs == 0 means the glue hasn't started the clock (e.g. the
    // first out-of-combat evaluation this tick) — no timeout can fire off it.
    auto party = BaseParty();
    party[2].isDead = true;
    Inputs in = BaseInputs();
    in.pendingSinceMs = 0;
    in.nowMs = 0xFFFF0000u;
    EXPECT_EQ(Decide(in, party).outcome, Outcome::Hold);
}

TEST(DcRezDecisionTest, ClockRestampTrajectoryFreezesAcrossCombat)
{
    // Multi-eval trajectory of the glue's stamp/clear contract: clock runs out
    // of combat, combat clears it (glue passes 0 + inCombat), the post-combat
    // re-stamp starts a FRESH budget — the earlier elapsed time is forgiven.
    auto party = BaseParty();
    party[2].isDead = true;
    Inputs in = BaseInputs();

    // t=10s: recovery starts, clock stamped.
    in.pendingSinceMs = 10000;
    in.nowMs = 10000;
    EXPECT_EQ(Decide(in, party).outcome, Outcome::Hold);

    // t=80s: an add pull — glue cleared the stamp while engaged.
    in.pendingSinceMs = 0;
    in.nowMs = 80000;
    in.partyEngaged = true;
    EXPECT_EQ(Decide(in, party).outcome, Outcome::Hold);

    // t=100s: combat over, glue re-stamped. 90s elapsed since the FIRST stamp,
    // but the fresh budget holds.
    in.pendingSinceMs = 100000;
    in.nowMs = 100000 + 5000;
    in.partyEngaged = false;
    EXPECT_EQ(Decide(in, party).outcome, Outcome::Hold);

    // ...and only the fresh budget expiring disables.
    in.nowMs = 100000 + in.timeoutMs;
    EXPECT_EQ(Decide(in, party).reason, Reason::TimedOut);
}

// ---- degenerates ----------------------------------------------------------------

TEST(DcRezDecisionTest, TimeoutBeatsWaitingOnHuman)
{
    // An ignored "waiting for you to rez" prompt still disables on the clock.
    auto party = BaseParty();
    party[0].isDead = true;
    party[1].isDead = true;
    party[4].canRezClass = true;
    Inputs in = BaseInputs();
    in.pendingSinceMs = 1000;
    in.nowMs = 1000 + in.timeoutMs;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::Disable);
    EXPECT_EQ(r.reason, Reason::TimedOut);
}

TEST(DcRezDecisionTest, SoloDeadTankIsAWipe)
{
    Member solo;
    solo.canRezClass = true;
    solo.isTankRole = true;
    solo.isBot = true;
    solo.isDead = true;
    Result const r = Decide(BaseInputs(), {solo});
    EXPECT_EQ(r.outcome, Outcome::Disable);
    EXPECT_EQ(r.reason, Reason::Wipe);
}

// ---- the instance refuses the spell ----------------------------------------------
//
// Spell::CheckCast refuses every resurrect cast inside a dungeon reporting an
// encounter in progress. The Violet Hold holds that state for the entire run, so
// the elected rezzer stood over a corpse re-casting into the refusal until the 90s
// budget expired: 18 of the first 72 runs of tp-20260827-065217-2 ended as
// "Couldn't get X resurrected in time" with the party alive and the hold draining.

TEST(DcRezDecisionTest, BlockedHoldsWhileTheBlockMightStillLift)
{
    auto party = BaseParty();
    party[2].isDead = true;
    Inputs in = BaseInputs();
    in.rezBlocked = true;
    in.blockedSinceMs = in.nowMs - 5000;
    in.blockedHoldMaxMs = 20000;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::BlockedWaiting);
    // A corpse is named so the status panel has someone to name; nobody is elected,
    // because electing a rezzer is what arms the cast rung that cannot succeed.
    EXPECT_EQ(r.targetIdx, 2);
    EXPECT_EQ(r.rezzerIdx, -1);
}

TEST(DcRezDecisionTest, BlockedStandsDownOnceTheWaitRunsOut)
{
    auto party = BaseParty();
    party[2].isDead = true;
    Inputs in = BaseInputs();
    in.rezBlocked = true;
    in.blockedSinceMs = in.nowMs - 20000;
    in.blockedHoldMaxMs = 20000;
    Result const r = Decide(in, party);
    // Neither hold nor disable: the party is alive and the dungeon is winnable.
    EXPECT_EQ(r.outcome, Outcome::None);
    EXPECT_EQ(r.reason, Reason::BlockedStandDown);
}

TEST(DcRezDecisionTest, BlockedWithNoWaitConfiguredStandsDownImmediately)
{
    auto party = BaseParty();
    party[2].isDead = true;
    Inputs in = BaseInputs();
    in.rezBlocked = true;  // blockedHoldMaxMs left at 0
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::None);
    EXPECT_EQ(r.reason, Reason::BlockedStandDown);
}

// In an MC bench run, the raid tank died in the Shazzrah trash, the
// Reflections kept the encounter IN_PROGRESS and the survivors engaged, so neither
// the rez nor the 90 % wipe verdict could ever come. A raid whose owner is down
// under a block that outlives the owner window regroups at the entrance.
TEST(DcRezDecisionTest, RaidOwnerDownUnderALongBlockRegroups)
{
    auto party = BaseParty();
    for (Member& m : party)
        m.isDead = true;
    party.back().isDead = false;
    party[0].drivesRun = true;
    Inputs in = BaseInputs();
    in.nowMs = 1000000;  // a block older than BaseInputs' 100 s clock (uint32: no underflow)
    in.regroupOnWipe = true;
    in.partyEngaged = true;  // survivors still swinging at the adds
    in.rezBlocked = true;
    in.blockedSinceMs = in.nowMs - 120000;
    in.ownerDownSinceMs = in.nowMs - 120000;
    in.blockedHoldMaxMs = 20000;
    in.ownerBlockedRegroupMs = 120000;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::Regroup);
    EXPECT_EQ(r.reason, Reason::Wipe);
}

// Zul'Gurub: the tank died on High Priestess Arlokk and 18 of 20 fought on. They were
// taken to the entrance out of a fight they could still win.
TEST(DcRezDecisionTest, RaidOwnerDownLeavesARaidThatStillFightsAlone)
{
    auto party = BaseParty();
    party[0].isDead = true;
    party[0].drivesRun = true;
    Inputs in = BaseInputs();
    in.nowMs = 1000000;
    in.regroupOnWipe = true;
    in.partyEngaged = true;
    in.rezBlocked = true;
    in.blockedSinceMs = in.nowMs - 300000;
    in.ownerDownSinceMs = in.nowMs - 300000;
    in.blockedHoldMaxMs = 20000;
    in.ownerBlockedRegroupMs = 120000;
    EXPECT_EQ(Decide(in, party).outcome, Outcome::None);

    // Nobody fights any more and the instance still refuses: the entrance.
    in.partyEngaged = false;
    EXPECT_EQ(Decide(in, party).outcome, Outcome::Regroup);
}

// The same fight tick by tick. Arlokk vanishes, nobody has anything to fight, and the raid
// is not taken away: two minutes without a fight are asked for, in one piece.
TEST(DcRezDecisionTest, RaidOwnerDownAsksForTwoQuietMinutes)
{
    std::vector<Member> raid(20);
    for (Member& m : raid)
        m.isBot = true;
    raid[0].isDead = raid[1].isDead = true;
    raid[0].drivesRun = true;
    Inputs in = BaseInputs();
    in.regroupOnWipe = true;
    in.rezBlocked = true;
    in.blockedSinceMs = 1000;
    in.blockedHoldMaxMs = 20000;
    in.ownerBlockedRegroupMs = 120000;
    auto const at = [&](std::uint32_t now, bool engaged)
    {
        in.nowMs = now;
        in.partyEngaged = engaged;
        in.ownerDownSinceMs = DcRezDecision::OwnerDownSince(in.ownerDownSinceMs, now, true,
                                                            DcRezDecision::RaidFightsOn(raid, engaged));
        return Decide(in, raid).outcome;
    };
    // 18 of 20 fight, long past the window.
    EXPECT_EQ(at(400000, true), Outcome::None);
    // She vanishes for a minute, then comes back.
    EXPECT_EQ(at(400100, false), Outcome::None);
    EXPECT_EQ(at(457000, false), Outcome::None);
    EXPECT_EQ(at(457100, true), Outcome::None);
    // The fight is over and the instance still refuses.
    EXPECT_EQ(at(500000, false), Outcome::None);
    EXPECT_EQ(at(619999, false), Outcome::None);
    EXPECT_EQ(at(620000, false), Outcome::Regroup);
}

// Ten of twenty left is no longer more than half: the clock runs even while they fight.
TEST(DcRezDecisionTest, RaidOwnerDownWithHalfTheRaidLeftRegroups)
{
    std::vector<Member> raid(20);
    for (std::size_t i = 0; i < 10; ++i)
        raid[i].isDead = true;
    raid[0].drivesRun = true;
    EXPECT_FALSE(DcRezDecision::RaidFightsOn(raid, true));
    Inputs in = BaseInputs();
    in.nowMs = 1000000;
    in.regroupOnWipe = true;
    in.partyEngaged = true;
    in.rezBlocked = true;
    in.blockedSinceMs = in.nowMs - 300000;
    in.ownerBlockedRegroupMs = 120000;
    in.ownerDownSinceMs = in.nowMs - 119999;
    EXPECT_NE(Decide(in, raid).outcome, Outcome::Regroup);
    in.ownerDownSinceMs = in.nowMs - 120000;
    EXPECT_EQ(Decide(in, raid).outcome, Outcome::Regroup);
    raid[9].isDead = false;
    EXPECT_TRUE(DcRezDecision::RaidFightsOn(raid, true));
    EXPECT_NE(Decide(in, raid).outcome, Outcome::Regroup);

    // The owner is up again, or the instance allows the spell: no clock.
    EXPECT_EQ(DcRezDecision::OwnerDownSince(5000, 9000, false, false), 0u);
}

TEST(DcRezDecisionTest, RaidOwnerDownStandsDownBeforeTheOwnerWindow)
{
    auto party = BaseParty();
    party[0].isDead = true;
    party[0].drivesRun = true;
    Inputs in = BaseInputs();
    in.nowMs = 1000000;  // a block older than BaseInputs' 100 s clock (uint32: no underflow)
    in.regroupOnWipe = true;
    in.rezBlocked = true;
    in.blockedSinceMs = in.nowMs - 60000;
    in.ownerDownSinceMs = in.nowMs - 60000;
    in.blockedHoldMaxMs = 20000;
    in.ownerBlockedRegroupMs = 120000;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::None);
    EXPECT_EQ(r.reason, Reason::BlockedStandDown);
}

TEST(DcRezDecisionTest, RaidDeadNonOwnerUnderALongBlockNeverRegroups)
{
    auto party = BaseParty();
    party[2].isDead = true;  // a DPS, not the owner
    party[0].drivesRun = true;
    Inputs in = BaseInputs();
    in.nowMs = 1000000;  // a block older than BaseInputs' 100 s clock (uint32: no underflow)
    in.regroupOnWipe = true;
    in.rezBlocked = true;
    in.blockedSinceMs = in.nowMs - 300000;
    in.ownerDownSinceMs = in.nowMs - 300000;
    in.blockedHoldMaxMs = 20000;
    in.ownerBlockedRegroupMs = 120000;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::None);
    EXPECT_EQ(r.reason, Reason::BlockedStandDown);
}

TEST(DcRezDecisionTest, AnUnstampedBlockClockStillHolds)
{
    // The glue stamps the clock a tick behind the first blocked read; until it does,
    // the block is treated as brand new rather than as already expired.
    auto party = BaseParty();
    party[2].isDead = true;
    Inputs in = BaseInputs();
    in.rezBlocked = true;
    in.blockedSinceMs = 0;
    in.blockedHoldMaxMs = 20000;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::BlockedWaiting);
}

TEST(DcRezDecisionTest, BlockedOutranksTheNoRezzerDisable)
{
    // Both rez classes are down. Normally that ends the run — but while the instance
    // forbids the spell, which classes are still standing is not a fact about
    // anything, and the survivors can still finish the dungeon (99 of 100 heroic runs
    // of tp-20260826-233949-1 did, having never needed a rez at all).
    auto party = BaseParty();
    party[0].isDead = true;
    party[1].isDead = true;
    Inputs in = BaseInputs();
    in.rezBlocked = true;
    in.blockedSinceMs = in.nowMs - 30000;
    in.blockedHoldMaxMs = 20000;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::None);
    EXPECT_EQ(r.reason, Reason::BlockedStandDown);
}

TEST(DcRezDecisionTest, ABlockedFullWipeIsStillAWipe)
{
    auto party = BaseParty();
    for (Member& m : party)
        m.isDead = true;
    Inputs in = BaseInputs();
    in.rezBlocked = true;
    in.blockedSinceMs = in.nowMs - 30000;
    in.blockedHoldMaxMs = 20000;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::Disable);
    EXPECT_EQ(r.reason, Reason::Wipe);
}

TEST(DcRezDecisionTest, TheBlockedBranchIsInertWhenNothingIsBlocked)
{
    // Nothing latches: the ordinary election is unchanged the moment the block lifts.
    auto party = BaseParty();
    party[2].isDead = true;
    Inputs in = BaseInputs();
    in.rezBlocked = false;
    in.blockedSinceMs = in.nowMs - 30000;  // stale stamp the glue has yet to clear
    in.blockedHoldMaxMs = 20000;
    Result const r = Decide(in, party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::Recovering);
    EXPECT_EQ(r.rezzerIdx, 1);
}

// ---- a corpse among idle hostiles is not walked to --------------------------------
//
// tr-20260927-184653-9 (Karazhan): a healer died among the Servants' Quarters
// Shadowbats under the Maiden corridor; the second healer walked down to raise her
// and died, then the tank and the enhancement shaman walked down after them both.

TEST(DcRezDecisionTest, EveryCorpseUnsafeStandsDownShortHanded)
{
    auto party = BaseParty();
    party[1].isDead = true;          // the healer, among the bats
    party[1].corpseUnsafe = true;
    Result const r = Decide(BaseInputs(), party);
    // Neither hold (nobody walks) nor disable (the party is alive).
    EXPECT_EQ(r.outcome, Outcome::None);
    EXPECT_EQ(r.reason, Reason::UnsafeStandDown);
    EXPECT_EQ(r.rezzerIdx, -1);
    EXPECT_TRUE(r.pairs.empty());
    // Named, for the announcement.
    EXPECT_EQ(r.targetIdx, 1);
}

TEST(DcRezDecisionTest, AnUnsafeCorpseIsSkippedForASafeOne)
{
    // Healer corpse unsafe, mage corpse safe: the tank raises the mage, and the
    // healer — normally first in line — waits for a body that is safe to reach.
    auto party = BaseParty();
    party[1].isDead = true;
    party[1].corpseUnsafe = true;
    party[2].isDead = true;
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::Recovering);
    EXPECT_EQ(r.rezzerIdx, 0);
    EXPECT_EQ(r.targetIdx, 2);
    ASSERT_EQ(r.pairs.size(), 1u);
    EXPECT_EQ(r.pairs[0], std::make_pair(0, 2));
}

TEST(DcRezDecisionTest, TheCorpseComesBackIntoPlayOnceItIsSafe)
{
    // Nothing latches: the same corpse, its pack cleared, is an ordinary recovery.
    auto party = BaseParty();
    party[2].isDead = true;
    party[2].corpseUnsafe = true;
    EXPECT_EQ(Decide(BaseInputs(), party).reason, Reason::UnsafeStandDown);
    party[2].corpseUnsafe = false;
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::Recovering);
    EXPECT_EQ(r.targetIdx, 2);
}

TEST(DcRezDecisionTest, TheRunOwnersCorpseIsNeverLeftBehind)
{
    // tr-20261026-070246-317 (LBRS): the tank died mid-pull and its pack reset
    // beside the body. Standing down there parked four survivors for ten minutes:
    // the run holds on a dead owner, and nobody else leads the clear.
    auto party = BaseParty();
    party[0].isDead = true;
    party[0].corpseUnsafe = true;
    party[0].drivesRun = true;
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::Recovering);
    EXPECT_EQ(r.rezzerIdx, 1);
    EXPECT_EQ(r.targetIdx, 0);
    ASSERT_EQ(r.pairs.size(), 1u);
    EXPECT_EQ(r.pairs[0], std::make_pair(1, 0));
}

TEST(DcRezDecisionTest, AnUnsafeNonOwnerTankIsStillLeftBehind)
{
    // The exemption is the owner's, not the tank role's.
    auto party = BaseParty();
    party[0].isDead = true;
    party[0].corpseUnsafe = true;
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.outcome, Outcome::None);
    EXPECT_EQ(r.reason, Reason::UnsafeStandDown);
}

TEST(DcRezDecisionTest, AnUnsafeCorpseDoesNotSaveARunWithNoRezzer)
{
    // Both rez classes dead: the classic NoRezzer disable, unsafe or not.
    auto party = BaseParty();
    party[0].isDead = true;
    party[1].isDead = true;
    party[1].corpseUnsafe = true;
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.outcome, Outcome::Disable);
    EXPECT_EQ(r.reason, Reason::NoRezzer);
}

TEST(DcRezDecisionTest, AnUnsafeCorpseIsLeftToAHumanRezzer)
{
    // Only a human can rez: it is their walk to judge, so the hold is unchanged.
    auto party = BaseParty();
    party[0].isDead = true;
    party[1].isDead = true;
    party[1].corpseUnsafe = true;
    party[4].canRezClass = true;
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.outcome, Outcome::Hold);
    EXPECT_EQ(r.reason, Reason::WaitingOnHuman);
    EXPECT_EQ(r.rezzerIdx, 4);
}

TEST(DcRezDecisionTest, AnUnsafeFullWipeIsStillAWipe)
{
    auto party = BaseParty();
    for (Member& m : party)
    {
        m.isDead = true;
        m.corpseUnsafe = true;
    }
    Result const r = Decide(BaseInputs(), party);
    EXPECT_EQ(r.outcome, Outcome::Disable);
    EXPECT_EQ(r.reason, Reason::Wipe);
}

// tr-20261025-182032-45 (Blackfathom Deeps): the rezzer parked 17.0yd from the
// body, inside the fixed 20yd walk-in, and cast a short custom resurrect into
// SPELL_FAILED_OUT_OF_RANGE for ten minutes. The walk-in stops inside the
// spell's OWN max range, a margin short of its edge; a 30yd spell keeps 20.
TEST(DcRezDecisionTest, WalkInStopsInsideTheSpellsOwnRange)
{
    using DcRezDecision::CastRange;
    EXPECT_FLOAT_EQ(CastRange(20.0f, 30.0f), 20.0f);   // stock party rezzes
    EXPECT_FLOAT_EQ(CastRange(20.0f, 15.0f), 13.0f);   // a 15yd custom rez
    EXPECT_LT(CastRange(20.0f, 15.0f), 17.0f);          // the -45 standoff now walks
    EXPECT_FLOAT_EQ(CastRange(20.0f, 0.0f), 20.0f);    // unknown range: unchanged
    EXPECT_FLOAT_EQ(CastRange(20.0f, 4.0f), 3.0f);     // never below the floor
}

// ---- the rezzer that comes back from the entrance --------------------------------

TEST(DcRezDecisionTest, TheReturnerIsADeadBotThatCanResurrect)
{
    Member healer, paladinTank, shaman, warrior, player;
    healer.isDead = healer.canRezClass = healer.isBot = healer.isHealerRole = true;
    paladinTank.isDead = paladinTank.canRezClass = paladinTank.isBot = paladinTank.drivesRun = true;
    shaman.isDead = shaman.canRezClass = shaman.isBot = true;
    warrior.isDead = warrior.isBot = true;
    player.isDead = player.canRezClass = player.isHealerRole = true;

    EXPECT_EQ(DcRezDecision::PickReturner({ warrior, paladinTank, shaman, healer }, 1000, 0), 3);
    EXPECT_EQ(DcRezDecision::PickReturner({ warrior, paladinTank, shaman }, 1000, 0), 2);
    EXPECT_EQ(DcRezDecision::PickReturner({ warrior, paladinTank }, 1000, 0), 1);
    // A player releases on their own.
    EXPECT_EQ(DcRezDecision::PickReturner({ warrior, player }, 1000, 0), -1);
    healer.isDead = false;
    EXPECT_EQ(DcRezDecision::PickReturner({ healer, warrior }, 1000, 0), -1);
}

TEST(DcRezDecisionTest, TheReturnerDoesNotComeBackInALoop)
{
    Member healer;
    healer.isDead = healer.canRezClass = healer.isBot = healer.isHealerRole = true;
    std::uint32_t const again = DcRezDecision::kReturnAgainMs;
    EXPECT_EQ(DcRezDecision::PickReturner({ healer }, 5000 + again - 1, 5000), -1);
    EXPECT_EQ(DcRezDecision::PickReturner({ healer }, 5000 + again, 5000), 0);
}

TEST(DcRezDecisionTest, EachRaisedMemberRestartsTheClock)
{
    using DcRezDecision::RestartsClock;
    EXPECT_TRUE(RestartsClock(2, 1, false));   // one of two is up: a whole budget for the other
    EXPECT_FALSE(RestartsClock(1, 0, false));  // nobody left: the episode ends elsewhere
    EXPECT_FALSE(RestartsClock(1, 1, false));
    EXPECT_FALSE(RestartsClock(1, 2, false));  // another death is no progress
    EXPECT_FALSE(RestartsClock(9, 8, true));   // raids keep their own clocks
}

// Every bot is dead: one of them speaks for the run only when a player still
// stands who cannot raise them.
TEST(DcRezDecisionTest, OnlyAPlayerIsLeftStanding)
{
    using DcRezDecision::LeftWithoutRezzer;
    auto party = BaseParty();
    for (std::size_t i = 0; i < 4; ++i)
        party[i].isDead = true;
    EXPECT_TRUE(LeftWithoutRezzer(party));

    // The verdict it then reads: a short hold, then the run ends.
    Inputs in = BaseInputs();
    in.noRezzerQuietGraceMs = 12000;
    EXPECT_EQ(Decide(in, party).reason, Reason::NoRezzerInFight);
    in.noRezzerQuietSinceMs = in.nowMs - 12000;
    EXPECT_EQ(Decide(in, party).outcome, Outcome::Disable);
    EXPECT_EQ(Decide(in, party).reason, Reason::NoRezzer);

    party[4].canRezClass = true;  // a player healer takes their time
    EXPECT_FALSE(LeftWithoutRezzer(party));

    party[4].isDead = true;       // nobody stands
    EXPECT_FALSE(LeftWithoutRezzer(party));
    EXPECT_FALSE(LeftWithoutRezzer({}));
}

// The player fights on alone for five minutes, with a gap between two swings now
// and then: the run is not ended before the fight is over.
TEST(DcRezDecisionTest, APlayerFightingAloneIsNotCutShort)
{
    using DcRezDecision::HoldSince;
    auto party = BaseParty();
    for (std::size_t i = 0; i < 4; ++i)
        party[i].isDead = true;

    Inputs in = BaseInputs();
    in.noRezzerQuietGraceMs = 12000;
    in.noRezzerHoldMaxMs = 60000;
    std::uint32_t const start = in.nowMs, fightEnd = start + 300000;
    std::uint32_t since = start - 59000;  // the healer died well before the last bot
    std::uint32_t quiet = 0;
    auto const tick = [&](std::uint32_t now, bool engaged, bool flagged)
    {
        in.nowMs = now;
        in.partyEngaged = engaged;
        in.anySurvivorCombatFlagged = flagged;
        in.noRezzerSinceMs = since = HoldSince(since, now, true, engaged);
        in.noRezzerQuietSinceMs = quiet;
        Outcome const outcome = Decide(in, party).outcome;
        quiet = engaged || flagged ? 0 : quiet ? quiet : now;
        return outcome;
    };
    for (std::uint32_t now = start; now < fightEnd; now += 1000)
        EXPECT_EQ(tick(now, (now / 1000) % 10 != 3, true), Outcome::Hold) << now;

    // Over: the usual silence, then the run ends.
    EXPECT_EQ(tick(fightEnd, false, false), Outcome::Hold);
    EXPECT_EQ(tick(fightEnd + 11000, false, false), Outcome::Hold);
    EXPECT_EQ(tick(fightEnd + 12000, false, false), Outcome::Disable);

    // A flag that never clears after the fight still meets the ceiling.
    quiet = 0;
    since = fightEnd;
    EXPECT_EQ(tick(fightEnd + 59000, false, true), Outcome::Hold);
    EXPECT_EQ(tick(fightEnd + 60000, false, true), Outcome::Disable);

    // A living bot keeps the ceiling it had.
    EXPECT_EQ(HoldSince(1000, 90000, false, true), 1000u);
    EXPECT_EQ(HoldSince(0, 90000, true, true), 0u);
}
