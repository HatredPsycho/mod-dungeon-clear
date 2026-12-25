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
#include <vector>

#include "CharacterCache.h"
#include "CombatManager.h"
#include "Creature.h"
#include "Group.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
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
#include "Ai/Dungeon/DungeonClear/Util/DcCombatFlag.h"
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

    // The first member flagged in combat, players included.
    Player* MemberInCombat(Player* bot)
    {
        if (bot->IsInCombat())
            return bot;
        if (Group* const group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* const member = ref->GetSource();
                    DcPartyState::SameInstance(member, bot) && member->IsInCombat())
                    return member;
        return nullptr;
    }

    void LogFlag(Player* bot, DcRunState& run, Player* member, Creature* boss, DcBossImpasse::Flag flag)
    {
        if (run.Throttled(DcThrottle::BossClockLog, 30000))
            return;
        std::string with = "nothing";
        for (auto const& [guid, ref] : member->GetCombatManager().GetPvECombatRefs())
            if (Unit* const other = ref->GetOther(member))
            {
                with = other->GetName();
                break;
            }
        char const* const what = flag == DcBossImpasse::Flag::Fight      ? "reset"
                                 : flag == DcBossImpasse::Flag::Leftover ? "goes on, no fight"
                                                                         : "waits";
        LOG_INFO("playerbots.dungeonclear", "[DC:{}] impasse clock at {} {}: {} in combat with {}", bot->GetName(),
                 boss->GetName(), what, member->GetName(), with);
    }

    DcBossImpasse::Sample Look(Player* bot, AiObjectContext* context, DcRunState& run,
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
        Player* const flagged = MemberInCombat(bot);
        in.partyFights = flagged != nullptr;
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
        // Asked every time: the question counts how long the flag has had no fight behind it.
        bool const leftover = DcCombatFlag::IsPhantomFlag(bot, context);
        DcBossImpasse::Flag const flag = DcBossImpasse::ReadFlag(
            flagged != nullptr, DcCombatFlag::AnyPartyEngagement(bot), leftover, in.targetFights);
        in.partyFights = flag == DcBossImpasse::Flag::Fight;
        if (flagged && !in.targetFights && DcTickMemoAccess::AtBossEngage(bot, context, next))
            LogFlag(bot, run, flagged, boss, flag);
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
        // The same two questions the at-boss trigger asks before it lets the tank attack.
        float const bossX = boss->GetPositionX();
        float const bossY = boss->GetPositionY();
        float const bossZ = boss->GetPositionZ();
        facts.doorShut = DcBossImpasse::DoorHoldsTheTank(
            DcEngageGeometry::ClosedDoorBetween(bot, bossX, bossY, bossZ),
            DcEngageGeometry::OnlyEventGatesBetween(bot, bossX, bossY, bossZ));
        in.busy = DcBossImpasse::Busy(facts) || flag == DcBossImpasse::Flag::Unsure;
        return in;
    }

    // Every creature the group fights, pets of players apart.
    std::vector<DcBossImpasse::Enemy> Enemies(Player* bot)
    {
        std::unordered_map<ObjectGuid, uint32> health;
        auto const add = [&health](Player* member)
        {
            for (auto const& [guid, ref] : member->GetCombatManager().GetPvECombatRefs())
                if (Unit* const other = ref->GetOther(member); other && !other->IsControlledByPlayer())
                    health[guid] = other->GetHealth();
        };
        add(bot);
        if (Group* const group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* const member = ref->GetSource();
                    member && member != bot && DcPartyState::SameInstance(member, bot))
                    add(member);
        std::vector<DcBossImpasse::Enemy> enemies;
        enemies.reserve(health.size());
        for (auto const& [guid, value] : health)
            enemies.push_back({guid.GetRawValue(), value});
        return enemies;
    }

    // One of the group is a player who is offline.
    bool PlayerMayReturn(Player* bot)
    {
        Group* const group = bot->GetGroup();
        if (!group)
            return false;
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
            if (!ObjectAccessor::FindConnectedPlayer(slot.guid) &&
                !sPlayerbotAIConfig.IsInRandomAccountList(sCharacterCache->GetCharacterAccountIdByGuid(slot.guid)))
                return true;
        return false;
    }

    // Whole sentences: DcChatText.h finds the players' language by them.
    std::string Said(DcBossImpasse::Why why, std::string const& name, uint32 tries, uint32 minutes)
    {
        switch (why)
        {
            case DcBossImpasse::Why::NotAttackable:
                return name + " can't be attacked: something still hides or protects this boss. Paused \xE2\x80\x94 Resume to try again, or say 'dc skip'.";
            case DcBossImpasse::Why::KeepsLeaving:
                return name + " keeps leaving the fight unharmed (" + std::to_string(tries) + " tries). Paused \xE2\x80\x94 Resume to try again, or say 'dc skip'.";
            case DcBossImpasse::Why::StartsOver:
                return "The fight at " + name + " keeps starting over and gets nowhere (" + std::to_string(tries) + " tries). Paused \xE2\x80\x94 Resume to try again, or say 'dc skip'.";
            case DcBossImpasse::Why::StandsStill:
                return "The fight with " + name + " is not progressing: no enemy in it has lost ground for " + std::to_string(minutes) + " min. Paused \xE2\x80\x94 Resume to try again, or say 'dc skip'.";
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
        if (ownerAI->GetRealPlayersInGroup().empty() && !PlayerMayReturn(bot))
            return;
        DcRunState& run = DcRun::Of(context);
        run.keptInstance = bot->GetInstanceId();
        run.keptPullSetting = pullSetting;
        run.keptFastPulls = fastPulls;
    }

    void WhilePaused(PlayerbotAI* ownerAI, DcRunState& run, uint32 now)
    {
        Player* const bot = ownerAI->GetBot();
        DcBossImpasse::Players players;
        players.here = !ownerAI->GetRealPlayersInGroup().empty();
        players.asked = run.heldByPlayer;
        if (players.here)
            run.impasseAwaySinceMs = 0;
        else
        {
            if (!run.impasseAwaySinceMs)
                run.impasseAwaySinceMs = now;
            players.mayReturn = PlayerMayReturn(bot);
            players.awayMs = getMSTimeDiff(run.impasseAwaySinceMs, now);
        }
        uint32 const graceMs = DcBossImpasse::ReconnectMs(
            DcSettings::GetUInt(bot, "BossImpasseGraceSeconds") * IN_MILLISECONDS, run.heldByPlayer);
        uint32 const giveUpMs = DcSettings::GetUInt(bot, "BossImpasseGiveUpMinutes") * MINUTE * IN_MILLISECONDS;
        switch (DcBossImpasse::WhilePaused(getMSTimeDiff(run.impasseSinceMs, now), run.impasseReminders, players,
                                           giveUpMs, graceMs))
        {
            case DcBossImpasse::Then::Remind:
                ++run.impasseReminders;
                DcStatusPublisher::SendAddonMessage(ownerAI, "CHAT\t" + run.impasseSaid);
                break;
            case DcBossImpasse::Then::End:
                if (!run.impasseAt)
                {
                    LOG_INFO("playerbots.dungeonclear", "[DC:{}] paused by a player, none is left", bot->GetName());
                    End(ownerAI, "Dungeon clear disabled.");
                    break;
                }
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
        it->second.deaths.Add(dead->GetSpawnId(), getMSTime(), dead->GetRespawnDelay());
}

void DcBossImpasseWatch::Tick(PlayerbotAI* ownerAI)
{
    Player* const bot = ownerAI ? ownerAI->GetBot() : nullptr;
    if (!bot || !bot->IsInWorld())
        return;
    AiObjectContext* const context = ownerAI->GetAiObjectContext();
    DcRunState& run = DcRun::Of(context);
    if (!run.enabled || !DcBossImpasse::LooksAfter(run.paused, run.impasseAt != 0, run.heldByPlayer))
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
    uint32 const fightMinutes = DcSettings::GetUInt(bot, "BossImpasseFightMinutes");
    if (!limits.tries && !limits.waitMs && !fightMinutes)
    {
        run.bossImpasse = {};
        run.bossFight = {};
        return;
    }

    std::optional<DungeonBossInfo> const next =
        context->GetValue<std::optional<DungeonBossInfo>>(DcKey::NextDungeonBoss)->Get();
    DcBossImpasse::Sample in;
    DcBossImpasse::Deaths const deaths = DeathsIn(bot->GetInstanceId(), now);
    if (next && next->mapId == bot->GetMapId())
        in = Look(bot, context, run, *next, deaths);
    in.now = now;

    DcBossImpasse::Why why = DcBossImpasse::Observe(run.bossImpasse, in, limits);
    bool const bossFight = in.target && !in.objective && in.targetFights && in.partyFights;
    if (DcBossImpasse::FightStandsStill(run.bossFight, now, bossFight ? in.target : 0, in.progress + deaths.total,
                                        bossFight && fightMinutes ? Enemies(bot) : std::vector<DcBossImpasse::Enemy>{},
                                        fightMinutes * MINUTE * IN_MILLISECONDS))
        why = DcBossImpasse::Why::StandsStill;
    if (why == DcBossImpasse::Why::Nothing)
        return;

    std::string const said = Said(why, next->name, run.bossImpasse.tries, fightMinutes);
    std::string const cause = said.substr(0, said.rfind(" Paused "));
    LOG_INFO("playerbots.dungeonclear", "[DC:{}] boss impasse at {} ({} tries, {}s waited): {}", bot->GetName(),
             next->name, run.bossImpasse.tries, run.bossImpasse.waitedMs / IN_MILLISECONDS, cause);
    if (ownerAI->GetRealPlayersInGroup().empty() && !PlayerMayReturn(bot))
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
    if (!bot->IsInCombat())
    {
        bot->GetMotionMaster()->Clear();
        bot->StopMovingOnCurrentPos();
    }
    DcStatusPublisher::SendAddonMessage(ownerAI, "CHAT\t" + run.impasseSaid);
    DcActionShared::RefreshStatus(ownerAI);
}
