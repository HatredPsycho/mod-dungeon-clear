/*
 * mod-dungeon-clear — DcBlockWatch.cpp
 */

#include "DcBlockWatch.h"

#include <cmath>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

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
#include "Ai/Dungeon/DungeonClear/Util/DcPartyState.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRezRecovery.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRun.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRunWing.h"
#include "Ai/Dungeon/DungeonClear/Util/DcSmartRest.h"
#include "Ai/Dungeon/DungeonClear/Util/DcStatusPublisher.h"
#include "Ai/Dungeon/DungeonClear/Util/DcTargeting.h"

namespace
{
    // The boss the dungeon ends on is never given up on, nor the last one left:
    // the run would end as cleared without it.
    bool AnotherBossFollows(Player* bot, AiObjectContext* context, DungeonBossInfo const& next)
    {
        if (DungeonWing const* wing = DcRunWing::Resolve(bot); wing && wing->terminalBossEntry == next.entry)
            return false;
        auto const& bosses = context->GetValue<std::vector<DungeonBossInfo>>(DcKey::DungeonBosses)->Get();
        auto const& skipped = context->GetValue<std::unordered_set<uint32>&>(DcKey::Skipped)->Get();
        uint32 const killed = DcTargeting::CompletedEncounterMask(bot);
        bool after = false;
        for (DungeonBossInfo const& info : bosses)
        {
            if (info.entry == next.entry)
            {
                after = true;
                continue;
            }
            bool const dead = info.encounterIndex < 32 && (killed & (1u << info.encounterIndex));
            if (after && info.kind == DungeonAnchorKind::Boss && !info.skipByDesign && !dead &&
                !skipped.count(info.entry))
                return true;
        }
        return false;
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

    DcBlockNotice::Sample in;
    in.now = getMSTime();
    std::string why;
    std::optional<DungeonBossInfo> next;

    if (run.paused)
    {
        // A pause the player asked for needs no reminder; one at a door does.
        in.blocked = !run.pausedDoor.IsEmpty();
        why = "Still waiting: " + run.pauseReason + ".";
    }
    else if (bot->IsAlive() && !bot->IsInCombat() && !DcRezRecovery::IsPending(bot))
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
                if (run.stallCanMoveOn && next->kind == DungeonAnchorKind::Boss &&
                    AnotherBossFollows(bot, context, *next))
                    in.moveOnMs = DcSettings::GetUInt(bot, "UnreachableBossTimeout") * IN_MILLISECONDS;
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
            break;
    }
}
