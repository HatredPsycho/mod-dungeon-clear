/*
 * mod-dungeon-clear — DcBossImpasseWatch.cpp
 */

#include "DcBossImpasseWatch.h"

#include <optional>
#include <string>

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

    // The boss is somebody else's for now: an event brings or holds him, or the
    // player moves the tank himself.
    bool OthersOwnHim(Player* bot, AiObjectContext* context, DungeonBossInfo const& boss)
    {
        return DcHandsOn::Drives(bot) || DungeonEventExecutor::IsPersistentAnchoredEventActive(context) ||
               DungeonEventExecutor::FindDueConditionalEvent(bot, context, bot->GetMapId()) ||
               DcTargeting::HasPendingSummonEvent(bot, context, boss.entry) ||
               DcTargeting::IsHoldingForSummonEvent(bot, context, boss) || DcBlackwingLair::EggRunHoldsTheRaid(bot);
    }

    // The tank waits for something that ends by itself or has its own limit.
    bool HasReasonToWait(Player* bot, AiObjectContext* context, DcRunState const& run, DungeonBossInfo const& boss)
    {
        DcPullContext const& pull = context->GetValue<DcPullContext&>(DcKey::PullContext)->Get();
        auto const muster = static_cast<DcRaidMusterDecision::Phase>(run.musterPhase);
        return pull.phase != DcPullPhase::Idle || pull.decision == DcPullDecisionCode::PatrolHold ||
               muster == DcRaidMusterDecision::Phase::Resting || muster == DcRaidMusterDecision::Phase::Rebuffing ||
               !context->GetValue<std::string&>(DcKey::StallReason)->Get().empty() ||
               DcRezRecovery::IsPending(bot) || DcTargeting::IsRoomClearActive(bot, context) ||
               DcPartyState::IsAnyPartyMemberLooting(bot) || !DcTickMemoAccess::BetweenPullsReady(bot, context, false) ||
               DcEngageGeometry::ClosedDoorBetween(bot, boss.x, boss.y, boss.z);
    }
}

void DcBossImpasseWatch::Tick(PlayerbotAI* ownerAI)
{
    Player* const bot = ownerAI ? ownerAI->GetBot() : nullptr;
    if (!bot || !bot->IsInWorld())
        return;
    AiObjectContext* const context = ownerAI->GetAiObjectContext();
    DcRunState& run = DcRun::Of(context);
    if (!run.enabled || run.paused)
        return;
    uint32 const now = getMSTime();
    if (run.bossImpasseMs && getMSTimeDiff(run.bossImpasseMs, now) < SAMPLE_MS)
        return;
    run.bossImpasseMs = now;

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
    Creature* const boss = next && next->kind == DungeonAnchorKind::Boss && next->mapId == bot->GetMapId()
                               ? DcTargeting::GetLiveBoss(bot, context, next->entry)
                               : nullptr;

    DcBossImpasse::Sample in;
    in.now = now;
    in.eventSeq = run.eventProgressSeq;
    if (boss && boss->IsAlive() && bot->IsAlive() && !OthersOwnHim(bot, context, *next))
    {
        in.boss = next->entry;
        in.partyFights = PartyFights(bot);
        in.bossFights = boss->IsInCombat();
        in.attackable = bot->IsValidAttackTarget(boss);
        in.bossHealthPct = boss->GetHealthPct();
        in.atBoss = !in.partyFights && DcTickMemoAccess::AtBossEngage(bot, context, *next);
        in.busy = in.atBoss && HasReasonToWait(bot, context, run, *next);
    }

    DcBossImpasse::Why const why = DcBossImpasse::Observe(run.bossImpasse, in, limits);
    if (why == DcBossImpasse::Why::Nothing)
        return;

    std::string said;
    switch (why)
    {
        case DcBossImpasse::Why::NotAttackable:
            said = next->name + " can't be attacked: something still hides or protects this boss. Paused "
                                "\xE2\x80\x94 Resume to try again, or say 'dc skip'.";
            break;
        case DcBossImpasse::Why::KeepsLeaving:
            said = next->name + " keeps leaving the fight unharmed (" + std::to_string(run.bossImpasse.tries) +
                   " tries). Paused \xE2\x80\x94 Resume to try again, or say 'dc skip'.";
            break;
        default:
            said = "I can't get the fight with " + next->name +
                   " started. Paused \xE2\x80\x94 Resume to try again, or say 'dc skip'.";
            break;
    }
    LOG_INFO("playerbots.dungeonclear", "[DC:{}] boss impasse at {} ({} tries, {}s waited): {}", bot->GetName(),
             next->name, run.bossImpasse.tries, run.bossImpasse.waitedMs / IN_MILLISECONDS, said);

    // The same hold as Wait at Boss: the players' Resume lifts it, no door does.
    run.OnResume();
    run.paused = true;
    run.pauseReason = "stuck at " + next->name;
    run.impasseBoss = next->entry;
    run.impasseSaid = said;
    context->GetValue<DcPullContext&>(DcKey::PullContext)->Get().Reset();
    bot->GetMotionMaster()->Clear();
    bot->StopMovingOnCurrentPos();
    DcStatusPublisher::SendAddonMessage(ownerAI, "CHAT\t" + said);
    DcActionShared::RefreshStatus(ownerAI);
}
