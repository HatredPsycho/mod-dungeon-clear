/*
 * mod-dungeon-clear — DcBlockWatch.cpp
 */

#include "DcBlockWatch.h"

#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "GameObject.h"
#include "Group.h"
#include "Map.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "Timer.h"

#include "Ai/Dungeon/DungeonClear/Action/DcActionShared.h"
#include "Ai/Dungeon/DungeonClear/Data/DungeonBossInfo.h"
#include "Ai/Dungeon/DungeonClear/Data/DungeonWingRegistry.h"
#include "Ai/Dungeon/DungeonClear/DcRunState.h"
#include "Ai/Dungeon/DungeonClear/DcValueKeys.h"
#include "Ai/Dungeon/DungeonClear/Settings/DcSettings.h"
#include "Ai/Dungeon/DungeonClear/Util/DcBlockNotice.h"
#include "Ai/Dungeon/DungeonClear/Util/DcBossOrdering.h"
#include "Ai/Dungeon/DungeonClear/Util/DcDoorIndex.h"
#include "Ai/Dungeon/DungeonClear/Util/DcEngageGeometry.h"
#include "Ai/Dungeon/DungeonClear/Util/DcHandsOn.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPartyState.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRezRecovery.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRun.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRunWing.h"
#include "Ai/Dungeon/DungeonClear/Util/DcSmartRest.h"
#include "Ai/Dungeon/DungeonClear/Util/DcStatusPublisher.h"
#include "Ai/Dungeon/DungeonClear/Util/DungeonEventExecutor.h"
#include "Ai/Dungeon/DungeonClear/Value/NextDungeonBossValue.h"

namespace
{
    // How near a boss a door may stand to be his: the ones that open on a death are
    // a few yards behind the boss, or at the end of his room.
    constexpr float BOSS_DOOR_RANGE = 60.0f;
    constexpr float BOSS_DOOR_FLOOR = 15.0f;  // above or below him by more: the door of another floor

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

    bool PlayerIsHere(PlayerbotAI* ownerAI)
    {
        for (Player* const player : ownerAI->GetRealPlayersInGroup())
            if (DcPartyState::SameInstance(player, ownerAI->GetBot()))
                return true;
        return false;
    }

    // A shut door near him that nobody opens by hand: his death may be what opens
    // the way to the others.
    bool MayOpenTheWay(Player* bot, DungeonBossInfo const& boss)
    {
        Map* const map = bot->GetMap();
        for (ObjectGuid const guid : DcDoorIndex::Get(map))
        {
            GameObject* const door = map->GetGameObject(guid);
            if (DcEngageGeometry::IsDoorClosed(door) && door->GetExactDist(boss.x, boss.y, boss.z) <= BOSS_DOOR_RANGE &&
                std::fabs(door->GetPositionZ() - boss.z) <= BOSS_DOOR_FLOOR &&
                !DcActionShared::CanOpenDoorByHand(bot, door))
                return true;
        }
        return false;
    }

    // Whether the run may leave this boss for the next one. Never the boss the
    // dungeon ends on, nor the last one left: the run would end as cleared
    // without it.
    bool MayGiveUpOn(PlayerbotAI* ownerAI, DcRunState const& run, DungeonBossInfo const& boss)
    {
        Player* const bot = ownerAI->GetBot();
        AiObjectContext* const context = ownerAI->GetAiObjectContext();
        if (boss.kind != DungeonAnchorKind::Boss || !PlayerIsHere(ownerAI))
            return false;
        if (DungeonWing const* wing = DcRunWing::Resolve(bot); wing && wing->terminalBossEntry == boss.entry)
            return false;
        std::vector<DungeonBossInfo> const left = NextDungeonBossValue::Remaining(bot, context);
        return DcBossOrdering::AnotherBossFollows(left, boss) && DcBlockNotice::MayGiveUp(run.giveUps, left.size()) &&
               !DungeonEventExecutor::FindDueConditionalEvent(bot, context, bot->GetMapId()) &&
               !MayOpenTheWay(bot, boss);
    }
}

void DcBlockWatch::Tick(PlayerbotAI* ownerAI)
{
    Player* const bot = ownerAI ? ownerAI->GetBot() : nullptr;
    if (!bot || !bot->IsInWorld() || ownerAI->GetRealPlayersInGroup().empty())
        return;
    AiObjectContext* const context = ownerAI->GetAiObjectContext();
    DcRunState& run = DcRun::Of(context);
    if (!run.enabled)
        return;
    uint32 const moveOnMs = DcSettings::GetUInt(bot, "UnreachableBossTimeout") * IN_MILLISECONDS;
    // Off: no reminder either.
    if (!moveOnMs)
    {
        run.blockNotice = {};
        return;
    }

    DcBlockNotice::Sample in;
    in.now = getMSTime();
    std::string why;
    std::optional<DungeonBossInfo> next;

    if (run.paused)
    {
        // A pause the player asked for needs no reminder; one at a door does, and
        // so does one at a boss nothing came of.
        in.blocked = !run.pausedDoor.IsEmpty() || run.impasseBoss;
        in.what = run.impasseBoss;
        why = run.impasseBoss ? run.impasseSaid : "Still waiting: " + run.pauseReason + ".";
    }
    else if (bot->IsAlive() && !PartyFights(bot) && !DcRezRecovery::IsPending(bot))
    {
        DcPartyState::SpreadGate const gate = DcPartyState::GetSpreadGate(bot, context);
        DcPartyState::RestGate const rest = DcPartyState::GetRestGate(bot, context);
        std::string const& stall = context->GetValue<std::string&>(DcKey::StallReason)->Get();
        if (Player* const missing = DcPartyState::FarthestMissing(bot, gate))
        {
            in.blocked = true;
            why = "Waiting for " + missing->GetName() + ", " +
                  std::to_string(std::lround(bot->GetDistance(missing))) + " yards away.";
        }
        // Eating and drinking end by themselves, and the tank tries again after.
        else if (!stall.empty() && !DcSmartRest::IsLatched(bot) &&
                 DcPartyState::IsPartyReady(bot, rest.minHp, rest.minMp, gate.maxSpread, gate.anchor,
                                            gate.maxTankGap))
        {
            in.blocked = true;
            why = stall;
            next = context->GetValue<std::optional<DungeonBossInfo>>(DcKey::NextDungeonBoss)->Get();
            if (next)
            {
                in.what = next->entry;
                in.moveOnMs = DcBlockNotice::DelayFor(run.stallCanMoveOn && MayGiveUpOn(ownerAI, run, *next),
                                                      DcHandsOn::Drives(bot), moveOnMs);
            }
        }
    }

    switch (DcBlockNotice::Observe(run.blockNotice, in))
    {
        case DcBlockNotice::Say::Nothing:
            break;
        case DcBlockNotice::Say::Remind:
            DcStatusPublisher::SendAddonMessage(ownerAI, "CHAT\t" + why);
            break;
        case DcBlockNotice::Say::WarnMoveOn:
            DcStatusPublisher::SendAddonMessage(
                ownerAI, "CHAT\tI still can't reach " + next->name + ". I'll go on to the next boss in " +
                             std::to_string((in.moveOnMs - in.moveOnMs / 2) / IN_MILLISECONDS) +
                             " seconds; say 'dc pause' to stay.");
            break;
        case DcBlockNotice::Say::MoveOn:
            LOG_INFO("playerbots.dungeonclear", "[DC:{}] {} given up after {}s: {}", bot->GetName(), next->name,
                     in.moveOnMs / IN_MILLISECONDS, why);
            DcActionShared::SkipBoss(ownerAI, *next);
            run.givenUp.insert(next->entry);
            run.giveUps = {true, NextDungeonBossValue::Remaining(bot, context).size()};
            break;
    }
}
