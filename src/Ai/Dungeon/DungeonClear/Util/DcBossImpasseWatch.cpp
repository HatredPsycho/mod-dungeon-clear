/*
 * mod-dungeon-clear — DcBossImpasseWatch.cpp
 */

#include "DcBossImpasseWatch.h"

#include <atomic>
#include <bit>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "Creature.h"
#include "Group.h"
#include "Map.h"
#include "MotionMaster.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "Timer.h"

#include "Ai/Dungeon/DungeonClear/Action/DcActionShared.h"
#include "Ai/Dungeon/DungeonClear/Data/DungeonBossInfo.h"
#include "Ai/Dungeon/DungeonClear/Data/DungeonEventRegistry.h"
#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonEventTables.h"
#include "Ai/Dungeon/DungeonClear/DcPullContext.h"
#include "Ai/Dungeon/DungeonClear/DcRunState.h"
#include "Ai/Dungeon/DungeonClear/DcValueKeys.h"
#include "Ai/Dungeon/DungeonClear/Settings/DcSettings.h"
#include "Ai/Dungeon/DungeonClear/Util/DcBossImpasse.h"
#include "Ai/Dungeon/DungeonClear/Util/DcEngageGeometry.h"
#include "Ai/Dungeon/DungeonClear/Util/DcHandsOn.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPartyState.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRaidMusterDecision.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRezRecovery.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRun.h"
#include "Ai/Dungeon/DungeonClear/Util/DcStatusPublisher.h"
#include "Ai/Dungeon/DungeonClear/Util/DcTargeting.h"
#include "Ai/Dungeon/DungeonClear/Util/DcTickMemo.h"
#include "Ai/Dungeon/DungeonClear/Util/DungeonEventExecutor.h"

namespace
{
    constexpr uint32 SAMPLE_MS = 1000;
    constexpr float EVENT_GATE_RANGE = 60.0f;  // where the tank waits for the event that opens a boss

    // The deaths in the instances a run is watched in. Maps update in parallel.
    constexpr uint32 FORGET_INSTANCE_MS = 1800000;

    struct Watched
    {
        DcBossImpasse::Deaths deaths;
        uint32 seenMs = 0;
    };

    std::mutex g_mutex;
    std::unordered_map<uint32, Watched> g_instances;
    std::atomic<bool> g_watching{false};

    // The counts so far; from here on the deaths in this instance are kept.
    DcBossImpasse::Deaths DeathsIn(uint32 instanceId, uint32 now)
    {
        std::lock_guard<std::mutex> const lock(g_mutex);
        if (!g_instances.contains(instanceId))
            std::erase_if(g_instances, [now](auto const& entry)
                          { return getMSTimeDiff(entry.second.seenMs, now) > FORGET_INSTANCE_MS; });
        Watched& watched = g_instances[instanceId];
        watched.seenMs = now;
        g_watching = true;
        DcBossImpasse::Deaths counts;
        counts.fresh = watched.deaths.fresh;
        counts.total = watched.deaths.total;
        counts.repeats = watched.deaths.repeats;
        return counts;
    }

    bool PartyFights(Player* bot)
    {
        if (bot->IsInCombat())
            return true;
        if (Group* const group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* const member = ref->GetSource();
                    DcPartyState::SameInstance(member, bot) && member->IsInCombat())
                    return true;
        return false;
    }

    DcBossImpasse::Sample Look(Player* bot, AiObjectContext* context, DcRunState const& run,
                               DungeonBossInfo const& next, DcBossImpasse::Deaths const& deaths)
    {
        DcBossImpasse::Sample in;
        in.objective = next.kind == DungeonAnchorKind::Objective;
        in.progress = run.eventProgressSeq;
        Creature* const boss = in.objective ? nullptr : DcTargeting::GetLiveBoss(bot, context, next.entry);
        DungeonEvent const* const due = DungeonEventExecutor::FindDueConditionalEvent(bot, context, bot->GetMapId());

        DcBossImpasse::Facts facts;
        facts.alive = in.objective || (boss && boss->IsAlive());
        facts.leaderAlive = bot->IsAlive();
        facts.playerDrives = DcHandsOn::Drives(bot);
        facts.eventRuns = DcBossImpasse::EventHasTheRun(due != nullptr, due ? due->panelGatesBossEntry : 0, next.entry);
        facts.encounterDriver = DcBlackwingLair::EggRunHoldsTheRaid(bot);
        if (!DcBossImpasse::Judged(facts))
            return in;

        in.target = next.entry;
        in.partyFights = PartyFights(bot);
        if (in.objective)
        {
            in.deaths = deaths.total;
            in.repeats = deaths.repeats;
            in.progress += deaths.fresh + std::popcount(DcTargeting::CompletedEncounterMask(bot)) +
                           context->GetValue<std::unordered_set<uint32>&>(DcKey::ClearedAnchors)->Get().size();
            in.targetFights = in.partyFights;
            in.atTarget = !in.partyFights && DungeonEventExecutor::ObjectiveArrived(bot, context, next);
            return in;
        }

        in.targetFights = boss->IsInCombat();
        in.attackable = bot->IsValidAttackTarget(boss);
        in.healthPct = boss->GetHealthPct();
        if (in.partyFights)
            return in;

        DcPullContext const& pull = context->GetValue<DcPullContext&>(DcKey::PullContext)->Get();
        facts.pullRuns = pull.phase != DcPullPhase::Idle;
        facts.roomClear = DcTargeting::IsRoomClearActive(bot, context);
        // Trash hooked beside him while the room is cleared is not a pull of the boss.
        in.atTarget = !facts.roomClear &&
                      (pull.bossPullback || (facts.pullRuns && pull.decisionTarget == boss->GetGUID()) ||
                       DcTickMemoAccess::AtBossEngage(bot, context, next) ||
                       (due && !bot->isMoving() && bot->GetExactDist(boss) <= EVENT_GATE_RANGE));
        if (!in.atTarget)
            return in;

        auto const muster = static_cast<DcRaidMusterDecision::Phase>(run.musterPhase);
        facts.patrolHold = pull.decision == DcPullDecisionCode::PatrolHold;
        facts.muster = muster == DcRaidMusterDecision::Phase::Resting ||
                       muster == DcRaidMusterDecision::Phase::Rebuffing;
        facts.stalled = !context->GetValue<std::string&>(DcKey::StallReason)->Get().empty();
        facts.rezPending = DcRezRecovery::IsPending(bot);
        facts.looting = DcPartyState::IsAnyPartyMemberLooting(bot);
        facts.partyNotReady = !DcTickMemoAccess::BetweenPullsReady(bot, context, false);
        facts.doorShut = DcEngageGeometry::ClosedDoorBetween(bot, next.x, next.y, next.z);
        in.busy = DcBossImpasse::Busy(facts);
        return in;
    }

    // Whole sentences: DcChatText.h finds the players' language by them.
    std::string Said(DcBossImpasse::Why why, std::string const& name, uint32 tries)
    {
        switch (why)
        {
            case DcBossImpasse::Why::NotAttackable:
                return name + " can't be attacked: something still hides or protects this boss. Paused \xE2\x80\x94 Resume to try again, or say 'dc skip'.";
            case DcBossImpasse::Why::KeepsLeaving:
                return name + " keeps leaving the fight unharmed (" + std::to_string(tries) + " tries). Paused \xE2\x80\x94 Resume to try again, or say 'dc skip'.";
            case DcBossImpasse::Why::StartsOver:
                return "The fight at " + name + " keeps starting over and gets nowhere (" + std::to_string(tries) + " tries). Paused \xE2\x80\x94 Resume to try again, or say 'dc skip'.";
            default:
                return "I can't get the fight with " + name + " started. Paused \xE2\x80\x94 Resume to try again, or say 'dc skip'.";
        }
    }

    // Nobody answers: the run is over. `dc on` takes it up where it stood.
    void End(PlayerbotAI* ownerAI, std::string const& reason)
    {
        Player* const bot = ownerAI->GetBot();
        AiObjectContext* const context = ownerAI->GetAiObjectContext();
        LOG_INFO("playerbots.dungeonclear", "[DC:{}] boss impasse ends the run: {}", bot->GetName(), reason);
        uint32 const pullSetting = context->GetValue<uint32>(DcKey::PullSetting)->Get();
        bool const fastPulls = DcRun::Of(context).fastPulls;
        DcActionShared::DisableDungeonClear(ownerAI, reason);
        if (ownerAI->GetRealPlayersInGroup().empty())
            return;
        DcRunState& run = DcRun::Of(context);
        run.keptInstance = bot->GetInstanceId();
        run.keptPullSetting = pullSetting;
        run.keptFastPulls = fastPulls;
    }

    void WhilePaused(PlayerbotAI* ownerAI, DcRunState& run, uint32 now)
    {
        Player* const bot = ownerAI->GetBot();
        bool const player = !ownerAI->GetRealPlayersInGroup().empty();
        uint32 const giveUpMs = DcSettings::GetUInt(bot, "BossImpasseGiveUpMinutes") * MINUTE * IN_MILLISECONDS;
        switch (DcBossImpasse::WhilePaused(getMSTimeDiff(run.impasseSinceMs, now), run.impasseReminders, player,
                                           giveUpMs))
        {
            case DcBossImpasse::Then::Remind:
                ++run.impasseReminders;
                DcStatusPublisher::SendAddonMessage(ownerAI, "CHAT\t" + run.impasseSaid);
                break;
            case DcBossImpasse::Then::End:
                End(ownerAI, "Still stuck at " + run.impasseName + " and nobody answered \xE2\x80\x94 dungeon clear disabled. Type 'dc on' when ready to resume.");
                break;
            default:
                break;
        }
    }
}

void DcBossImpasseWatch::NoteDeath(Unit* unit)
{
    if (!g_watching.load(std::memory_order_relaxed))
        return;
    Creature const* const dead = unit ? unit->ToCreature() : nullptr;
    if (!dead || !dead->GetMap()->IsDungeon() || dead->IsCritter() || dead->IsControlledByPlayer())
        return;
    std::lock_guard<std::mutex> const lock(g_mutex);
    if (auto const it = g_instances.find(dead->GetInstanceId()); it != g_instances.end())
        it->second.deaths.Add(dead->GetSpawnId());
}

void DcBossImpasseWatch::Tick(PlayerbotAI* ownerAI)
{
    Player* const bot = ownerAI ? ownerAI->GetBot() : nullptr;
    if (!bot || !bot->IsInWorld())
        return;
    AiObjectContext* const context = ownerAI->GetAiObjectContext();
    DcRunState& run = DcRun::Of(context);
    if (!run.enabled || (run.paused && !run.impasseAt))
        return;
    uint32 const now = getMSTime();
    if (run.bossImpasseMs && getMSTimeDiff(run.bossImpasseMs, now) < SAMPLE_MS)
        return;
    run.bossImpasseMs = now;
    if (run.paused)
    {
        WhilePaused(ownerAI, run, now);
        return;
    }

    DcBossImpasse::Limits limits;
    limits.tries = DcSettings::GetUInt(bot, "BossImpasseTries");
    limits.waitMs = DcSettings::GetUInt(bot, "BossImpasseSeconds") * IN_MILLISECONDS;
    if (!limits.tries && !limits.waitMs)
    {
        run.bossImpasse = {};
        return;
    }

    std::optional<DungeonBossInfo> const next =
        context->GetValue<std::optional<DungeonBossInfo>>(DcKey::NextDungeonBoss)->Get();
    DcBossImpasse::Sample in;
    DcBossImpasse::Deaths const deaths = DeathsIn(bot->GetInstanceId(), now);
    if (next && next->mapId == bot->GetMapId())
        in = Look(bot, context, run, *next, deaths);
    in.now = now;

    DcBossImpasse::Why const why = DcBossImpasse::Observe(run.bossImpasse, in, limits);
    if (why == DcBossImpasse::Why::Nothing)
        return;

    std::string const said = Said(why, next->name, run.bossImpasse.tries);
    std::string const cause = said.substr(0, said.rfind(" Paused "));
    LOG_INFO("playerbots.dungeonclear", "[DC:{}] boss impasse at {} ({} tries, {}s waited): {}", bot->GetName(),
             next->name, run.bossImpasse.tries, run.bossImpasse.waitedMs / IN_MILLISECONDS, cause);
    if (ownerAI->GetRealPlayersInGroup().empty())
    {
        End(ownerAI, cause);
        return;
    }

    // The same hold as Wait at Boss: the players' Resume lifts it, no door does.
    run.OnResume();
    run.paused = true;
    run.pauseReason = "stuck at " + next->name;
    run.impasseAt = next->entry;
    run.impasseName = next->name;
    run.impasseSaid = said;
    run.impasseSinceMs = now;
    context->GetValue<DcPullContext&>(DcKey::PullContext)->Get().Reset();
    bot->GetMotionMaster()->Clear();
    bot->StopMovingOnCurrentPos();
    DcStatusPublisher::SendAddonMessage(ownerAI, "CHAT\t" + run.impasseSaid);
    DcActionShared::RefreshStatus(ownerAI);
}
