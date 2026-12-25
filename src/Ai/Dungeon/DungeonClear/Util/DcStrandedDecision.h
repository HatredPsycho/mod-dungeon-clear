/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_DCSTRANDEDDECISION_H
#define _PLAYERBOT_DCSTRANDEDDECISION_H

#include <cstdint>
#include <vector>

// Pure decision kernel for the stranded-member recovery failsafe. The dominant
// way a run stalls now is a party member falling THROUGH the world geometry (or
// wedging somewhere the navmesh can't recover from): it drifts out of range, the
// between-pulls spread gate then holds the tank forever waiting for it to catch
// up, and the whole run freezes with nothing to do about it. Follow-tank keeps
// re-issuing a path that can never close the gap, so the deadlock is permanent.
//
// This kernel answers, from the run's no-progress clock plus a plain snapshot of
// each same-map member's distance to the tank: should the leader teleport the
// stuck member(s) to itself right now, and which members?
//
// Two guards, in order:
//   1. The run must have shown NO sign of progress for noProgressTimeoutMs. The
//      GLUE (DcStrandedRecovery) owns that clock on DcRunState::progressMs,
//      re-stamping it on any sign of life (a boss/objective completed, the tank
//      closing on the next anchor); a FIGHT re-arms it too, so a legitimately
//      slow pull or a long fight never trips the failsafe. The kernel only
//      compares. "Fight" is engagement (a victim / attackers), never the bare
//      combat flag — a hostile area aura sets that flag with nothing aggroed, and
//      keying on it made this failsafe permanently inert exactly when the run
//      needed it (see DcCombatFlag).
//   2. At least one BOT member must be stranded beyond maxSpread of the tank.
//      That threshold is NOT simply PartyMaxSpread: the glue passes whatever the
//      tank's advance gate is really enforcing (see RescueSpread below), because
//      a rescue looser than the gate it exists to unblock is a permanent stall.
//      A camp-anchored gate adds its own test beside it — past the gate's spread
//      of the CAMP (see IsStranded). A human is never relocated (player agency); dead members are the rez
//      recovery's job.
//
// Extracted engine-free so it is unit-testable in isolation, mirroring
// DcRezDecision / DcSmartRestDecision. Header-only; nothing here touches a
// Player/Unit/context, so no game headers are needed.

namespace DcStrandedDecision
{
    // The distance past which this failsafe calls a member STRANDED.
    //
    // This used to be PartyMaxSpread alone, and that opened a DEAD BAND against
    // the gate the rescue exists to unblock. GetSpreadGate does not always
    // enforce the setting: on a SEALED-ENCOUNTER final approach it overrides it
    // with the row's musterSpread (10yd on all three rows) measured against the
    // TANK, because the boss's room locks the instant the fight starts and the
    // party has to cross the threshold with the tank. A straggler in
    // (musterSpread, PartyMaxSpread] then fails the advance gate while sitting
    // inside the rescue's own threshold: the tank yields "party not ready — out
    // of range" forever and the rescue never looks at it.
    //
    // Live (tr-20260831-164201-61, Gundrak heroic): nine of ten objectives done,
    // party healthy and out of combat, healer 24.5yd from the tank on Gal'darah's
    // approach. Gate 10 (SealedEncounterRegistry row 604/29306), setting 25 —
    // 10 < 24.5 <= 25. 3174 consecutive party-not-ready yields, ~300/minute for
    // ten minutes, then the 600s no-progress watchdog killed a run that was one
    // boss from finishing.
    //
    // MIN, never max, and only when the gate is TANK-ANCHORED. Taking the min
    // means this can only ever become STRICTER than the old behaviour, never
    // laxer: a waived gate (100000 while a pull maneuver holds) and the ordinary
    // tank-anchored gate (== the setting) both leave it exactly where it was.
    // And the anchor test is load-bearing, not tidy — in pull mode the gate is
    // measured from the CAMP while this rescue measures from the TANK, so
    // borrowing that radius would compare a distance to one origin against a
    // radius sized for another and could yank a member who is correctly set at
    // its camp. Same lesson as the party-gate ring: match the ORIGIN and the
    // RADIUS, or match neither.
    inline float RescueSpread(float partySpread, float leaderGateSpread, bool gateIsTankAnchored)
    {
        if (!gateIsTankAnchored || leaderGateSpread <= 0.0f)
            return partySpread;
        return leaderGateSpread < partySpread ? leaderGateSpread : partySpread;
    }

    // One same-map group member, snapshotted by the glue.
    struct Member
    {
        bool  isBot = false;       // has a PlayerbotAI to drive (only bots teleport)
        bool  isAlive = false;     // dead members belong to the rez recovery, not here
        bool  onMap = false;       // same map/instance as the tank
        bool  isTank = false;      // the reference we teleport TO; never itself moved
        float distToTank = 0.0f;   // tank->GetDistance(member)
        float distToGate = -1.0f;  // member->GetDistance(camp) when the gate is camp-anchored; < 0 = n/a
        bool  inMagma = false;     // standing in lava/slime (MAP_LIQUID_TYPE_MAGMA|SLIME, in contact)
        bool  walksToBody = false; // on its way to raise somebody: see SparesRezzer
    };

    struct Inputs
    {
        bool          enabled = true;             // DungeonClear.StrandedRecovery
        std::uint32_t nowMs = 0;
        std::uint32_t lastProgressMs = 0;         // clock; 0 = unarmed (no verdict yet)
        std::uint32_t noProgressTimeoutMs = 60000;   // StrandedRecoveryNoProgressSecs * 1000
        bool          partyEngaged = false;      // a real fight (not the bare flag)
        float         maxSpread = 25.0f;          // out-of-range threshold; see RescueSpread
        float         gateSpread = 0.0f;          // camp-anchored gate's own spread; 0 = no camp test
        bool          anchorInMagma = false;      // the tank itself stands in lava: no safe landing
    };

    struct Result
    {
        bool             recover = false;   // teleport the strays this tick
        std::vector<int> strandedIdx;       // members to teleport (indices into the snapshot)
    };

    // One member's stranded test, shared by Decide and the glue's Recover so the
    // two can never disagree about who is stranded.
    //
    // Two origins, each with its OWN radius — never one origin's distance against
    // the other's radius (see RescueSpread). Past maxSpread of the tank is the
    // original test. Past gateSpread of the CAMP is the camp-anchored gate's own
    // test, mirrored: in pull mode the advance gate holds the tank until every
    // member is within its spread of the camp, so a member out past that but still
    // inside maxSpread of the tank failed the gate forever while this rescue read
    // it as in range. Live (sk-20261019-003633, Emperor's throne room, three runs):
    // the camp 14yd from the tank — far too close for the stale-camp fallback —
    // and the member 29.6-40yd from it but 14-23yd from the tank, its walk back to
    // the camp refused (no route off a balcony) or latched RAN AWAY; the tank held
    // "Waiting on Zesh (out of range)" until the 900s watchdog. The teleport lands
    // the member at the tank, which a live camp keeps within its standoff of the
    // camp, and Recover then re-anchors the camp onto walked ground.
    inline bool IsStranded(float distToTank, float distToGate, float maxSpread, float gateSpread)
    {
        if (distToTank > maxSpread)
            return true;
        return gateSpread > 0.0f && distToGate >= 0.0f && distToGate > gateSpread;
    }

    // What the bot elected to raise a dead member is up to. Its steps are measured,
    // not its distance to the body: the way to another floor often leads away from it.
    struct RezzerDoing
    {
        bool casting = false;
        bool sitting = false;                  // drinks for the mana of the spell
        bool atBody = false;                   // near a body and in sight of it
        std::uint32_t msSinceStep = 0;         // since it last got 5 yards further
    };
    constexpr std::uint32_t kRezzerStuckMs = 10000;

    inline bool RezzerBusy(RezzerDoing const& d)
    {
        return d.casting || d.sitting || d.atBody || d.msSinceStep < kRezzerStuckMs;
    }

    // Whether its place and time are taken down anew. By a body they always are: the
    // seconds it stood there casting are not held against its walk to the next one.
    inline bool RezzerGotOn(bool everSeen, float distToLast, bool atBody)
    {
        return !everSeen || atBody || distToLast >= 5.0f;
    }

    // The bot elected to raise a dead member is out of range on purpose: it walks to
    // the body. The party waits for it, so the wait clock is already spent, and every
    // step past maxSpread brought it back to the tank at once: nine times in a row in
    // Lower Blackrock Spire, a body one floor above the tank, until the recovery
    // timed out and ended the run with four members alive.
    //
    // It is left alone for the first half of the recovery's budget, and after it for
    // as long as it is `busy` (see RezzerBusy). Only a rezzer stuck on its way is
    // brought back, ONCE for each body, and has what is left to walk from the tank.
    // `hauledForMs` is the recovery (its
    // pendingSinceMs) it was last brought back in. With the tank dead the strays are
    // gathered at its body, which only helps: no exception there.
    inline bool SparesRezzer(bool elected, bool anchorDead, std::uint32_t pendingSinceMs, std::uint32_t nowMs,
                             std::uint32_t budgetMs, std::uint32_t hauledForMs, bool busy)
    {
        if (!elected || anchorDead)
            return false;
        if (busy || pendingSinceMs == 0 || hauledForMs == pendingSinceMs)
            return true;
        return nowMs - pendingSinceMs < budgetMs / 2;
    }

    // Recover's camp re-anchor: may the TRAIL camp (PullSetback behind the tank on
    // walked ground) take the camp, or must the camp go on the tank itself?
    //
    // The rescued members land on the tank, and the camp-anchored gate then
    // measures them from the new camp with its own spread. A trail camp farther
    // from the tank than that spread re-strands every one of them on the spot, by
    // construction: they read "out of range" of a camp they were just carried away
    // from, and if they cannot walk back to it the next rescue does the same
    // thing again. Live (tr-20261025-184547-139 and -190908-154, Lower Blackrock
    // Spire, the ramp down to War Master Voone): the trail camp landed 25-30yd up
    // the ramp, 13-16yd above the tank, against a spread of 25 — "0yd from the
    // tank / 25; 25-30yd from the camp / 25", rescue after rescue, the tank
    // holding "Waiting on X (out of range)" until the 600s watchdog.
    //
    // So the trail camp is kept only when it sits inside the gate spread of the
    // tank, less the fan-out the teleport spreads the members over (kRescueFanOut).
    // No camp gate (gateSpread <= 0) means no camp test to fail: keep the trail.
    constexpr float kRescueFanOut = 4.0f;

    inline bool TrailCampHoldsTheRescue(float trailToTank, float gateSpread)
    {
        if (gateSpread <= 0.0f)
            return true;
        return trailToTank + kRescueFanOut <= gateSpread;
    }

    // The tank fights a boss in a room no walk leads to, and a bot stayed on the floor
    // above (Scholomance: the tank drops through the floor to Jandice Barov, and the
    // others stand 14 yards over it for the rest of the run). The two tests above never
    // see it: it is well inside maxSpread, and every new fight restarts the clock.
    struct OtherFloor
    {
        bool raid = false;        // places its people on several floors on purpose
        bool bossFight = false;   // the tank fights the boss it came for, a short break included
        bool isBot = false;       // never a player's character
        bool isAlive = false;
        bool onMap = false;
        bool busy = false;        // rides, falls, or is to raise a dead member
        float dz = 0.0f;          // height between the member and the tank
    };
    constexpr float kOtherFloorDz = 8.0f;
    constexpr std::uint32_t kOtherFloorMs = 15000;
    // Such a boss may vanish or reset for a moment: the fight is still on.
    constexpr std::uint32_t kFightBreakMs = 10000;

    constexpr bool OnOtherFloor(OtherFloor const& m)
    {
        return !m.raid && m.bossFight && m.isBot && m.isAlive && m.onMap && !m.busy &&
               (m.dz >= kOtherFloorDz || m.dz <= -kOtherFloorDz);
    }

    // Did a member make the drop to a landing? Near it is not enough: the lip of a
    // short drop is just as near, a floor higher.
    constexpr bool IsAcross(float distToLanding, float dz, float reach)
    {
        return distToLanding <= reach && dz < kOtherFloorDz;
    }

    // Where the idx-th bot lands around a tank that faces `facing`: straight behind
    // it, then to one side and the other, never past its shoulders in a party of five.
    constexpr float BehindAngle(float facing, std::uint32_t idx)
    {
        float const side = 0.7f * static_cast<float>((idx + 1) / 2);
        return facing + 3.14159265f + (idx % 2 ? side : -side);
    }

    // `sinceMs` is when OnOtherFloor began to hold for this member, 0 = it does not.
    // True: ask the navmesh now, and bring the member over if no way joins the two.
    constexpr bool DueFromOtherFloor(std::uint32_t sinceMs, std::uint32_t nowMs, bool inCombat)
    {
        return sinceMs != 0 && !inCombat && nowMs - sinceMs >= kOtherFloorMs;
    }

    // The verdict. Returns recover=false (no strays) whenever the feature is off,
    // the party is in combat, the clock is unarmed / disabled, or the no-progress
    // window has not elapsed. See the header comment for the two guards.
    inline Result Decide(Inputs const& in, std::vector<Member> const& members)
    {
        Result r;

        if (!in.enabled || in.partyEngaged)
            return r;

        // LAVA FIRST, with no clock. A bot standing in lava out of a fight dies in
        // seconds, so the no-progress window below would only ever see its corpse.
        // The usual case is a member resurrected where it died: Taragaman's
        // Uppercut throws people into the Ragefire pit, the rez raises them in the
        // lava, they die again before walking out, and the run disables itself on
        // "keeps dying again after each resurrection" (4 of 20
        // Ragefire test runs). Lift them onto the tank instead. Never when the tank is in it too:
        // there is no safe ground to land on.
        if (!in.anchorInMagma)
        {
            for (std::size_t i = 0; i < members.size(); ++i)
            {
                Member const& m = members[i];
                if (!m.isTank && m.isBot && m.isAlive && m.onMap && m.inMagma)
                    r.strandedIdx.push_back(static_cast<int>(i));
            }
            if (!r.strandedIdx.empty())
            {
                r.recover = true;
                return r;
            }
        }

        // Clock must be armed (a run underway) and the timeout enabled.
        if (in.lastProgressMs == 0 || in.noProgressTimeoutMs == 0)
            return r;

        // Wrap-safe elapsed compare (matches the getMSTimeDiff the glue passes in
        // via nowMs - lastProgressMs on the same monotonic clock).
        if (in.nowMs - in.lastProgressMs < in.noProgressTimeoutMs)
            return r;

        for (std::size_t i = 0; i < members.size(); ++i)
        {
            Member const& m = members[i];
            if (m.isTank || !m.isBot || !m.isAlive || !m.onMap || m.walksToBody)
                continue;
            if (IsStranded(m.distToTank, m.distToGate, in.maxSpread, in.gateSpread))
                r.strandedIdx.push_back(static_cast<int>(i));
        }
        r.recover = !r.strandedIdx.empty();
        return r;
    }
}

#endif  // _PLAYERBOT_DCSTRANDEDDECISION_H
