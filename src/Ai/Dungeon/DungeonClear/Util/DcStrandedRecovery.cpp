/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "DcStrandedRecovery.h"
#include "Ai/Dungeon/DungeonClear/DcApproachState.h"

#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonEventTables.h"
#include "Ai/Dungeon/DungeonClear/Data/DungeonBossInfo.h"
#include "Ai/Dungeon/DungeonClear/DcPullContext.h"
#include "Ai/Dungeon/DungeonClear/DcValueKeys.h"
#include "Ai/Dungeon/DungeonClear/Settings/DcSettings.h"
#include "Ai/Dungeon/DungeonClear/Util/DcBossStandDown.h"
#include "Ai/Dungeon/DungeonClear/Util/DcCombatFlag.h"
#include "Ai/Dungeon/DungeonClear/Util/DcLeaderSignal.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPartyState.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPlayerbotCompat.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPullPlanner.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRezRecovery.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRun.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRunProgress.h"
#include "Ai/Dungeon/DungeonClear/Util/DcStatusPublisher.h"
#include "Ai/Dungeon/DungeonClear/Util/DcStrandedDecision.h"
#include "Ai/Dungeon/DungeonClear/Util/DcTargeting.h"
#include "Ai/Dungeon/DungeonClear/Util/LongRangePathfinder.h"
#include "Ai/Dungeon/DungeonClear/Util/NavmeshSnap.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "AiObjectContext.h"
#include "Creature.h"
#include "GridTerrainData.h"
#include "Group.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "Timer.h"

#include <mutex>
#include <unordered_map>

namespace
{
    // Walk the leader's same-map group into kernel rows and report whether the
    // party is FIGHTING. Recover re-walks the live group itself, so a plain value
    // snapshot is all the kernel needs here.
    //
    // Engagement, NOT the combat flag. This failsafe exists for exactly one
    // situation — a member stuck out of range forever while the tank waits on it —
    // and the raw flag disabled it in the one case that produced that situation
    // most reliably: a hostile area aura flags the whole party in with nothing
    // aggroed, so `partyEngaged` read true every tick, which both re-armed the
    // progress clock and made Decide() early-out. The failsafe could never fire
    // (Arcatraz heroic, tr-20260801-194932-20: followers parked 30yd back for 15
    // minutes, run killed by the no-progress watchdog). A real fight still blocks
    // the teleport and still counts as progress — that is what engagement means.
    // In contact with lava or slime (the liquids that burn), as the core's own
    // environmental-damage update reads it (Player::UpdateUnderwaterState).
    bool InMagma(Player const* p)
    {
        LiquidData const& liquid = p->GetLiquidData();
        return (liquid.Flags & (MAP_LIQUID_TYPE_MAGMA | MAP_LIQUID_TYPE_SLIME)) != 0 &&
               (liquid.Status & MAP_LIQUID_STATUS_IN_CONTACT) != 0;
    }

    constexpr float REZZER_AT_BODY = 30.0f;

    bool StandsByABody(Player* member)
    {
        Group* group = member->GetGroup();
        for (GroupReference* ref = group ? group->GetFirstMember() : nullptr; ref; ref = ref->next())
            if (Player* dead = ref->GetSource(); dead && dead->isDead() && dead->FindMap() == member->FindMap() &&
                                                 member->IsWithinDistInMap(dead, REZZER_AT_BODY) &&
                                                 member->IsWithinLOSInMap(dead))
                return true;
        return false;
    }

    // Stamps the steps of the bot on its way to a body. Not in a raid: several walk
    // at a time there, and half of the budget is their only grace.
    void NoteRezzerStep(Player* member, DcRunState& run)
    {
        if (member->GetMap()->IsRaid() || !DcRezRecovery::IsElectedRezzer(member))
            return;
        if (!DcStrandedDecision::RezzerGotOn(run.rezzerMovedMs != 0,
                                             member->GetExactDist(run.rezzerX, run.rezzerY, run.rezzerZ),
                                             StandsByABody(member)))
            return;
        run.rezzerX = member->GetPositionX();
        run.rezzerY = member->GetPositionY();
        run.rezzerZ = member->GetPositionZ();
        run.rezzerMovedMs = std::max<uint32>(getMSTime(), 1);
    }

    // DcStrandedDecision::SparesRezzer for one member.
    bool WalksToBody(Player* member, Player* anchor, DcRunState const& run)
    {
        if (!DcRezRecovery::IsElectedRezzer(member))
            return false;
        DcStrandedDecision::RezzerDoing doing;
        doing.casting = member->IsNonMeleeSpellCast(false);
        doing.sitting = member->IsSitState();
        doing.atBody = StandsByABody(member);
        doing.msSinceStep = getMSTimeDiff(run.rezzerMovedMs, getMSTime());
        return DcStrandedDecision::SparesRezzer(
            true, anchor->isDead(), run.rezPendingSinceMs, getMSTime(),
            DcSettings::GetUInt(member, "PostCombatRezTimeoutSecs") * 1000, run.rezzerHauledForMs,
            DcStrandedDecision::RezzerBusy(doing));
    }

    void BuildSnapshot(Player* anchor, Position const* camp, DcRunState& run,
                       std::vector<DcStrandedDecision::Member>& out, bool& partyEngaged)
    {
        partyEngaged = DcCombatFlag::AnyPartyEngagement(anchor);

        Group* group = anchor->GetGroup();
        if (!group)
            return;

        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (!member || !member->IsInWorld())
                continue;
            // A rider is never rescued (see Recover), so it is never a stray
            // either — otherwise Decide would ask for a rescue Recover refuses,
            // and ask again every tick.
            if (member != anchor && member->GetVehicle())
                continue;

            DcStrandedDecision::Member m;
            m.isBot = !DcPlayerbotCompat::IsHumanControlled(member);
            m.isAlive = member->IsAlive();
            m.onMap = member->FindMap() == anchor->FindMap();
            m.isTank = member == anchor;
            m.distToTank = anchor->GetDistance(member);
            m.distToGate = camp ? member->GetDistance(*camp) : -1.0f;
            m.inMagma = InMagma(member);
            NoteRezzerStep(member, run);
            m.walksToBody = m.isBot && m.isAlive && m.onMap && member != anchor && WalksToBody(member, anchor, run);
            out.push_back(m);
        }
    }

    // Fan the strays out a little around the tank so they don't stack on
    // one point, and drop any stale follow spline that would otherwise drag
    // them straight back toward wherever they were stuck.
    // In a fight they land behind the tank, out of what it faces.
    void BringTo(Player* leader, Player* member, uint32 moved, bool behind = false)
    {
        float const angle = behind ? DcStrandedDecision::BehindAngle(leader->GetOrientation(), moved)
                                   : leader->GetOrientation() + static_cast<float>(moved) * 0.7f;
        float const off = 1.5f + 0.5f * static_cast<float>(moved);
        float x = leader->GetPositionX() + std::cos(angle) * off;
        float y = leader->GetPositionY() + std::sin(angle) * off;
        float z = leader->GetPositionZ();
        if (behind)
        {
            // A tank with its back to a wall or a ledge has no ground there: onto it then.
            NavmeshSnap::Result const snap = NavmeshSnap::Snap(leader, x, y, z, /*maxRadius*/ 2.0f);
            bool const ground = snap.ok && std::hypot(snap.x - x, snap.y - y) < 1.0f && std::fabs(snap.z - z) < 2.0f &&
                                leader->IsWithinLOS(snap.x, snap.y, snap.z + leader->GetCollisionHeight());
            x = ground ? snap.x : leader->GetPositionX();
            y = ground ? snap.y : leader->GetPositionY();
            z = ground ? snap.z : z;
        }
        member->GetMotionMaster()->Clear();
        member->NearTeleportTo(x, y, z, member->GetOrientation(), /*casting*/ false, /*vehicle*/ false,
                               /*withPet*/ true);
    }

    // The navmesh itself does not join the two places. A way that is only long,
    // partial or behind a door is a way.
    bool NoWayBetween(Player* member, Player* leader)
    {
        Map* const map = member->GetMap();
        dtNavMesh const* const mesh = map->GetMapCollisionData().GetMMapData().GetNavMesh();
        return mesh && LongRangePathfinder::BuildCoreFromMesh(
                           mesh, map->GetId(), member->GetPositionX(), member->GetPositionY(), member->GetPositionZ(),
                           leader->GetPositionX(), leader->GetPositionY(), leader->GetPositionZ()).meshCut;
    }

    // Who runs this failsafe's tick, whose run state it reads, and the point the
    // strays are gathered on. One resolver so Evaluate and Recover can never
    // disagree about any of the three.
    //
    // HEALTHY RUN: the elected leader tank, gathering on itself. Byte-for-byte the
    // old behaviour.
    //
    // TANK DEAD: FindLeaderTank elects only among ALIVE tank bots, so in a 5-man it
    // returns nullptr the instant the tank dies — and this failsafe, gated on
    // IsDungeonClearLeader, switched itself off in the one state it exists for.
    // Gundrak tp-20260830-231921-1: five runs wiped on Slad'ran, the survivors sat
    // 122yd from the corpse for ten minutes each, and every one died to the 600s
    // no-progress watchdog with the rescue never once evaluated. FindTerminalDriver
    // is the module's existing answer to the same shape (see its header) and is
    // reused verbatim here, so every member computes the same driver and exactly
    // one fires.
    //
    // The anchor is then the run OWNER'S CORPSE, not the driver. That is the whole
    // point: the survivors' only way out is a rez, a rez is cast at the body, and a
    // rescue that gathers them anywhere else leaves the run exactly as stuck. It
    // also means the driver may be a stray itself — the sole survivor 122yd out is
    // both — so Recover moves the anchor's group, never "everyone but me".
    // The rescue's out-of-range threshold, matched to the gate the tank's
    // advance is ACTUALLY enforcing rather than to the raw setting. See
    // DcStrandedDecision::RescueSpread for the dead band this closes and why the
    // tank-anchored test is load-bearing. Resolved once per tick by Evaluate and
    // again by Recover; both go through this one body so they can never disagree
    // about who is stranded.
    //
    // A CAMP-anchored gate adds its own origin and radius alongside: the member
    // the gate is waiting on is the one past its spread of the camp, wherever the
    // tank stands (DcStrandedDecision::IsStranded).
    struct RescueBounds
    {
        float maxSpread = 0.0f;             // past this from the tank: stranded
        Position const* camp = nullptr;     // a camp-anchored gate's origin; nullptr = tank-anchored
        float campSpread = 0.0f;            // ...and its radius
    };

    RescueBounds ResolveRescueBounds(Player* bot)
    {
        DcPartyState::SpreadGate const gate = DcPartyState::LeaderGate(bot);
        RescueBounds b;
        b.maxSpread = DcStrandedDecision::RescueSpread(
            DcSettings::GetFloat(bot, "PartyMaxSpread"), gate.maxSpread,
            /*gateIsTankAnchored*/ gate.anchor == nullptr);
        if (gate.anchor)
        {
            b.camp = gate.anchor;
            b.campSpread = gate.maxSpread;
        }
        return b;
    }

    struct Driver
    {
        Player* clockOwner = nullptr;  // whose tick runs this
        Player* runOwner   = nullptr;  // whose DcRunState IS this run
        Player* anchor     = nullptr;  // where the strays are gathered
    };

    Driver ResolveDriver(Player* bot)
    {
        Driver d;
        if (!bot)
            return d;

        d.runOwner = DcLeaderSignal::FindRunOwner(bot);
        if (!d.runOwner)
            return d;

        if (Player* leader = DcLeaderSignal::FindLeaderTank(bot))
        {
            d.clockOwner = leader;
            d.anchor = leader;
            return d;
        }

        d.clockOwner = DcLeaderSignal::FindTerminalDriver(bot);
        d.anchor = d.runOwner;
        return d;
    }
}

namespace DcStrandedRecovery
{
    bool Enabled(Player* bot)
    {
        return DcSettings::GetBool(bot, "StrandedRecovery");
    }

    bool Evaluate(Player* bot)
    {
        if (!bot || bot->isDead())
            return false;

        // Single clock owner, alive tank or dead one (see ResolveDriver). A no-op
        // on every other bot.
        Driver const driver = ResolveDriver(bot);
        if (!driver.runOwner || !driver.anchor || driver.clockOwner != bot)
            return false;

        PlayerbotAI* leaderAI = GET_PLAYERBOT_AI(driver.runOwner);
        if (!leaderAI)
            return false;

        DcRunState& run = DcRun::Of(leaderAI);
        if (!run.enabled || !Enabled(bot))
            return false;

        uint32 const now = getMSTime();

        // A pause is an intentional hold, not a stall: keep the clock fresh so a
        // long Wait-at-Boss / door pause never makes the run look frozen on resume.
        if (run.paused)
        {
            DcRunProgress::Stamp(run.progress, now);
            return false;
        }

        // Raid boss stand-down: a live encounter is the playerbots strategy's
        // fight — a rescue teleport mid-encounter would yank fighters out of
        // position (and engagement alone can't be trusted through submerge /
        // phase-flip signal gaps). Same clock treatment as a pause, so the
        // failsafe re-arms clean when the fight ends.
        if (DcBossStandDown::IsRaidStandDown(bot))
        {
            DcRunProgress::Stamp(run.progress, now);
            return false;
        }

        // Karazhan's chess game: ten minutes with no kill, no anchor and the raid
        // parked on a sideline far from the tank is the game, not a strand — and a
        // rescue teleport would pull controllers off their pieces. Stamped, so the
        // failsafe re-arms clean when the game ends.
        if (DcKarazhan::ChessIsOn(bot))
        {
            DcRunProgress::Stamp(run.progress, now);
            return false;
        }

        RescueBounds const bounds = ResolveRescueBounds(bot);
        std::vector<DcStrandedDecision::Member> members;
        bool partyEngaged = false;
        BuildSnapshot(driver.anchor, bounds.camp, run, members, partyEngaged);

        // A FIGHT re-arms the clock wholesale — a fight is progress, so neither a
        // long boss fight nor a between-pulls skirmish ever burns the budget. A
        // bare combat FLAG with nothing fighting is not progress and must not
        // re-arm it; see BuildSnapshot. Otherwise fall to the closing-distance /
        // encounter detector.
        bool const progressed =
            partyEngaged || DcRunProgress::Detect(driver.runOwner, leaderAI, run.progress);
        if (progressed || run.progress.stampMs == 0)
            DcRunProgress::Stamp(run.progress, now);

        DcStrandedDecision::Inputs in;
        in.enabled = true;
        in.nowMs = now;
        in.lastProgressMs = run.progress.stampMs;
        in.noProgressTimeoutMs = DcSettings::GetUInt(bot, "StrandedRecoveryNoProgressSecs") * 1000;

        // A tank that keeps pulling keeps the clock fresh, yet its party can be
        // stuck all the same: members pinned at a camp they cannot path to, the
        // tank yielding "Waiting on X (out of range)" between its pulls (played
        // in Gnomeregan: three bots on a gantry for minutes). Waiting
        // that long between pulls, out of a fight, counts as no progress. The wait
        // has its own, shorter clock: in 437 successful test runs
        // nearly a third of all "Waiting on X (out of range)" time was waits that
        // ran the full 60s into this rescue.
        {
            uint32 const waitTimeoutMs =
                std::min(DcSettings::GetUInt(bot, "StrandedRecoveryWaitSecs") * 1000,
                         in.noProgressTimeoutMs);
            DcApproachState const& appr =
                leaderAI->GetAiObjectContext()->GetValue<DcApproachState&>(DcKey::ApproachState)->Get();
            // Bots tick on the map threads, several instances at once.
            static std::mutex notReadyMutex;
            static std::unordered_map<ObjectGuid, uint32> notReadySince;
            std::lock_guard<std::mutex> lock(notReadyMutex);
            ObjectGuid const owner = driver.runOwner->GetGUID();
            if (appr.partyNotReadyTicks == 0 || partyEngaged)
                notReadySince.erase(owner);
            else if (auto [it, fresh] = notReadySince.emplace(owner, now);
                     !fresh && now - it->second >= waitTimeoutMs)
                in.lastProgressMs = now - in.noProgressTimeoutMs - 1;
        }
        in.partyEngaged = partyEngaged;
        in.maxSpread = bounds.maxSpread;
        in.gateSpread = bounds.campSpread;
        in.anchorInMagma = InMagma(driver.anchor);

        return DcStrandedDecision::Decide(in, members).recover;
    }

    // The tank fights a boss of this run, the next one or another: what pulls it down to
    // a boss before that boss's turn leaves the others upstairs just the same.
    static bool FightsARunBoss(Player* tank, AiObjectContext* context)
    {
        for (auto const& [guid, ref] : tank->GetCombatManager().GetPvECombatRefs())
        {
            Unit const* const other = ref->GetOther(tank);
            Creature const* const boss = other ? other->ToCreature() : nullptr;
            if (boss && boss->IsAlive() && DcTargeting::IsDungeonBossEntry(context, boss->GetEntry()))
                return true;
        }
        return false;
    }

    void TickBossFight(PlayerbotAI* ownerAI)
    {
        Player* const tank = ownerAI ? ownerAI->GetBot() : nullptr;
        if (!tank || !tank->IsInWorld() || !tank->GetMap()->IsDungeon())
            return;
        AiObjectContext* const context = ownerAI->GetAiObjectContext();
        DcRunState& run = DcRun::Of(context);
        uint32 const now = std::max<uint32>(getMSTime(), 1);
        Group* const group = tank->GetGroup();
        bool fights = false;
        if (group && run.enabled && !run.paused && tank->IsAlive() && Enabled(tank))
        {
            if (FightsARunBoss(tank, context))
                run.bossFightSeenMs = now;
            // The party of a pull waits at its camp, wherever that is.
            DcPullContext const& pull = context->GetValue<DcPullContext&>(DcKey::PullContext)->Get();
            fights = run.bossFightSeenMs &&
                     getMSTimeDiff(run.bossFightSeenMs, now) < DcStrandedDecision::kFightBreakMs &&
                     !DcLeaderSignal::IsPullPhaseHolding(static_cast<uint32>(pull.phase));
        }
        if (!fights)
        {
            run.otherFloorSinceMs.clear();
            return;
        }

        uint32 moved = 0;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* const member = ref->GetSource();
            if (!member || member == tank)
                continue;
            DcStrandedDecision::OtherFloor m;
            m.raid = tank->GetMap()->IsRaid();
            m.bossFight = true;
            m.isBot = !DcPlayerbotCompat::IsHumanControlled(member);
            m.isAlive = member->IsAlive();
            m.onMap = member->IsInWorld() && member->FindMap() == tank->FindMap();
            m.busy = member->GetVehicle() || member->IsFalling() || tank->GetVehicle() || tank->IsFalling() ||
                     DcRezRecovery::IsElectedRezzer(member);
            m.dz = member->GetPositionZ() - tank->GetPositionZ();
            if (!DcStrandedDecision::OnOtherFloor(m))
            {
                run.otherFloorSinceMs.erase(member->GetGUID());
                continue;
            }
            uint32& since = run.otherFloorSinceMs.try_emplace(member->GetGUID(), now).first->second;
            if (!DcStrandedDecision::DueFromOtherFloor(since, now, member->IsInCombat()))
                continue;
            since = now;  // a member with a way is asked about again later, not every tick
            if (!NoWayBetween(member, tank))
                continue;
            BringTo(tank, member, moved, /*behind*/ true);
            ++moved;
            LOG_INFO("playerbots.dungeonclear", "[DC:{}] rescue: {} brought to the tank, no path, dz {:.0f}",
                     tank->GetName(), member->GetName(), m.dz);
        }
        if (moved == 0)
            return;

        // A camp left on the floor they came from would call them back to it, as in
        // Recover. The tank's own trail leads up there too, so the camp comes to the
        // tank. No pull is under way here (see `fights`).
        DcPullContext& pull = context->GetValue<DcPullContext&>(DcKey::PullContext)->Get();
        if (pull.HasCamp())
        {
            pull.camp = tank->GetPosition();
            pull.laneOk = false;
        }
    }

    void Recover(Player* bot)
    {
        if (!bot || bot->isDead())
            return;

        Driver const driver = ResolveDriver(bot);
        if (!driver.runOwner || !driver.anchor || driver.clockOwner != bot)
            return;

        Player* const leader = driver.anchor;
        PlayerbotAI* leaderAI = GET_PLAYERBOT_AI(driver.runOwner);
        if (!leaderAI)
            return;
        Group* group = leader->GetGroup();
        if (!group)
            return;

        DcRunState& run = DcRun::Of(leaderAI);
        RescueBounds const bounds = ResolveRescueBounds(bot);

        uint32 moved = 0;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            // Never the anchor itself. When the tank is alive that is the old
            // `member == leader` skip; when it is a corpse the anchor is already
            // where everyone is being sent, and the DRIVER is not excluded — it is
            // routinely one of the strays.
            if (!member || member == leader)
                continue;
            if (!member->IsInWorld() || !member->IsAlive())
                continue;                       // dead members are the rez recovery's job
            if (member->FindMap() != leader->FindMap())
                continue;
            if (DcPlayerbotCompat::IsHumanControlled(member))  // bots only, never a player's own character
                continue;
            // Never a rider. NearTeleportTo ejects a passenger and leaves the
            // vehicle where it stood — on Trial of the Champion that is a horse at
            // the arena wall and a lance-armed bot on foot in the middle of a
            // joust, which is a strand this recovery would be CAUSING.
            if (member->GetVehicle())
                continue;
            float const strandedDist = leader->GetDistance(member);
            float const campDist = bounds.camp ? member->GetDistance(*bounds.camp) : -1.0f;
            // Lava: lifted whatever the distance (see DcStrandedDecision::Decide),
            // never onto a tank that stands in it too.
            bool const lava = InMagma(member) && !InMagma(leader);
            if (!lava && !DcStrandedDecision::IsStranded(strandedDist, campDist, bounds.maxSpread,
                                                         bounds.campSpread))
                continue;                       // in range — not stranded
            if (!lava && WalksToBody(member, leader, run))
                continue;                       // on its way to a body
            if (DcRezRecovery::IsElectedRezzer(member))
                run.rezzerHauledForMs = run.rezPendingSinceMs;

            BringTo(leader, member, moved);
            ++moved;

            LOG_INFO("playerbots.dungeonclear",
                     "[DC:{}] stranded-recovery: {} {} ({:.0f}yd from the tank / {:.0f}; "
                     "{:.0f}yd from the camp / {:.0f}) -> teleported to the {}",
                     leader->GetName(), member->GetName(),
                     lava ? "standing in lava" : "out of range past the no-progress timeout",
                     strandedDist, bounds.maxSpread,
                     campDist, bounds.campSpread,
                     leader->isDead() ? "tank's corpse (driver " + bot->GetName() + ")"
                                      : "tank");
        }

        if (moved == 0)
            return;

        // Make the rescue STICK. In pull mode the followers are pinned by
        // hold-at-camp, so the moment they land next to the tank they walk right
        // back to the camp — and if that camp is what stranded them (stale behind a
        // driver that isn't advance, or on ground they can't path back onto) the
        // teleport is undone within seconds and the same freeze repeats every
        // timeout, forever. Observed live in heroic Old Hillsbrad: five rescues, all
        // reversed. Re-anchor the camp onto walked ground behind the tank, unless a
        // pull maneuver is in flight (there the camp is the drag destination and
        // must not move under the tank's feet).
        //
        // "In flight" means a HOLDING phase (Forming/Advancing/Returning) — the legs
        // where the party is pinned passive and the tank is hauling a pack home. It
        // does NOT mean Engage: by then the drag is over and the party has been
        // released, so the camp is free to move. The first cut of this guard tested
        // `phase == Idle`, which skipped the re-anchor for the whole Engage phase —
        // and a phase orphaned at Engage is exactly the state that strands a party
        // (heroic Old Hillsbrad tr-20260801-174432-3: nine rescues, every one of
        // them reversed because this block never ran). A failsafe must not stand
        // down in the state it exists for.
        AiObjectContext* ctx = leaderAI->GetAiObjectContext();
        DcPullContext& pull = ctx->GetValue<DcPullContext&>(DcKey::PullContext)->Get();
        if (!DcLeaderSignal::IsPullPhaseHolding(static_cast<uint32>(pull.phase)) &&
            pull.HasCamp())
        {
            float const setback = DcSettings::GetFloat(bot, "PullSetback");
            float const maxDrag = DcSettings::GetFloat(bot, "PullMaxDrag");
            std::optional<Position> const trail =
                DcPullPlanner::ComputeTrailCamp(leaderAI, setback, maxDrag);
            // The members were just landed on the tank: a trail camp past the
            // gate's spread of it re-strands them all (see TrailCampHoldsTheRescue).
            bool const keepTrail =
                trail && DcStrandedDecision::TrailCampHoldsTheRescue(
                             leader->GetExactDist(*trail), bounds.campSpread);
            pull.camp = keepTrail ? *trail : leader->GetPosition();
            // A room-clear lane republishes its own camp every tick it is walked
            // (DcPullActions, "PublishCamp(pull.laneCamp"), so the re-anchor lasted
            // one tick and the party was recalled to the stranding camp again:
            // seven rescues in a row on the Emperor's balcony lane
            // (tr-20261019-183728-12). The lane is spent; keep laneTarget so the
            // cache resolves this pack to "close on it the old way" instead of
            // measuring the same lane again.
            pull.laneOk = false;
            LOG_INFO("playerbots.dungeonclear",
                     "[DC:{}] stranded-recovery: camp re-anchored to ({:.1f},{:.1f},{:.1f}) so "
                     "the rescued members aren't sent back to the old one",
                     leader->GetName(), pull.camp.GetPositionX(), pull.camp.GetPositionY(),
                     pull.camp.GetPositionZ());
        }

        // Re-arm the clock: the strays are back at the tank but nothing else has
        // changed, so without this the very next tick would read as stale again and
        // re-fire. Give the run a fresh window for follow-tank + advance to resume
        // real progress. Re-seed the closing-distance mark from the tank's current
        // spot too, so a re-measure isn't fooled by the old best.
        DcRunProgress::Stamp(run.progress, getMSTime());
        run.progress.bestDist = -1.0f;

        DcStatusPublisher::SendAddonMessage(
            leaderAI,
            "CHAT\tRescued " + std::to_string(moved) +
                (moved == 1 ? " stuck party member." : " stuck party members."));
    }
}
