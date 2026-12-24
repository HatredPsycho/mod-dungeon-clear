/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonEventTables.h"
#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonRosterBuilders.h"

#include <cmath>
#include <optional>

#include "GameObject.h"
#include "Log.h"
#include "Player.h"
#include "Playerbots.h"
#include "Ai/Dungeon/DungeonClear/Action/DcActionShared.h"
#include "Ai/Dungeon/DungeonClear/Data/DcRareBosses.h"
#include "Ai/Dungeon/DungeonClear/DcValueKeys.h"
#include "Ai/Dungeon/DungeonClear/Overrides/ObjectiveHookRegistry.h"
#include "Ai/Dungeon/DungeonClear/Util/DcStatusPublisher.h"
#include "Ai/Dungeon/DungeonClear/Util/DcTargeting.h"

// --- Ragefire Chasm (map 389) ------------------------------------------------
//
// Authored from the world database, not yet validated live.
//
// Four bosses have a spawn. The fifth, ZELEMAR THE WRATHFUL (17830), comes when
// somebody clicks the Blood Filled Orb (GO 182024): no item, no quest, on every
// difficulty. He appears beside it, cannot be hit for 3 s, then goes for the
// nearest player. He is optional (DungeonClear.SummonZelemar).
//
// The orb serves once, then it is gone until the instance resets. After a wipe he
// waits at his place, summoned without a despawn timer, and the clear takes him as
// any other boss. Without him and without the orb nobody can call him: skipped.
//
// ORDER: right after Jergosh, whose place on CoA is 3 yards from the orb.
// Bazzalan, one floor above, comes last.
//
// COMPLETION: with no spawn he is in no difficulty's base list. His number, 5, is
// credited on Heroic and Mythic; Normal has no credit row for him, so there his own
// kill answers (DcTargeting::BossKillSeen).

namespace
{
    constexpr uint32 kMapId = 389;

    constexpr uint32 kZelemar = DcRareBosses::ZELEMAR;
    constexpr uint32 kBazzalan = 11519;

    constexpr uint32 kEncounterZelemar = 5;
    // Jergosh is encounter 2, Bazzalan 3.
    constexpr int32 kOrderZelemar = 3;
    constexpr int32 kOrderBazzalan = 4;

    constexpr uint32 kBloodFilledOrb = 182024;
    constexpr float kOrbX = -370.1f, kOrbY = 162.5f, kOrbZ = -21.1f;
    constexpr float kOrbUseRange = 30.0f;
    constexpr float kOrbSearch = 35.0f;
    // Bazzalan's ledge is 29yd above.
    constexpr float kOrbFloorBand = 8.0f;
    constexpr float kOrbHoldRadius = 20.0f;
    // Four of the Searing Blade stand 12 to 18yd from it.
    constexpr float kOrbClearRadius = 25.0f;
    constexpr uint32 kOrbClearMs = 180000;
    constexpr uint32 kOrbUseMs = 30000;
    constexpr uint32 kZelemarComesMs = 10000;

    constexpr uint32 kEventTouchOrb = 1;
    constexpr uint32 HOOK_ORB_THERE = 71;
    constexpr uint32 HOOK_ZELEMAR_CAME = 72;

    // Only when he is the boss the clear is on: dead or skipped, he is left alone.
    std::optional<DungeonBossInfo> ZelemarNext(AiObjectContext* context)
    {
        std::optional<DungeonBossInfo> next =
            context->GetValue<std::optional<DungeonBossInfo>>(DcKey::NextDungeonBoss)->Get();
        if (next && next->entry != kZelemar)
            next.reset();
        return next;
    }

    bool OrbDue(Player* bot, AiObjectContext* context)
    {
        return std::fabs(bot->GetPositionZ() - kOrbZ) <= kOrbFloorBand &&
               bot->GetExactDist2d(kOrbX, kOrbY) <= kOrbUseRange && ZelemarNext(context) &&
               !DcTargeting::FindLiveCreatureOnMap(bot, kZelemar);
    }

    // Nobody calls him any more: the event repeats until he is dead, so the clear
    // would stay here. It goes on to the next boss.
    ObjectiveArriveResult ZelemarCame(Player* bot, AiObjectContext* context, DungeonBossInfo const& /*info*/)
    {
        PlayerbotAI* const botAI = GET_PLAYERBOT_AI(bot);
        std::optional<DungeonBossInfo> const zelemar = ZelemarNext(context);
        if (!botAI || !zelemar || DcTargeting::FindLiveCreatureOnMap(bot, kZelemar))
            return ObjectiveArriveResult::Done;

        LOG_INFO("playerbots.dungeonclear", "[DC:{}] the Blood Filled Orb called nobody -> skipping Zelemar",
                 bot->GetName());
        DcStatusPublisher::SendAddonMessage(
            botAI, "CHAT\tThe Blood Filled Orb calls nobody. I go on without " + zelemar->name + ".");
        DcActionShared::SkipBoss(botAI, *zelemar);
        return ObjectiveArriveResult::Done;
    }

    // The orb was used and he is gone: no need to clear the place for him.
    ObjectiveArriveResult OrbThere(Player* bot, AiObjectContext* context, DungeonBossInfo const& info)
    {
        GameObject const* orb = bot->FindNearestGameObject(kBloodFilledOrb, kOrbSearch, /*onlySpawned*/ true);
        return orb ? ObjectiveArriveResult::Done : ZelemarCame(bot, context, info);
    }
}

void RegisterRagefireChasmEvents(std::vector<DungeonEvent>& out)
{
    // TOUCH THE ORB: see that it is there, clear around it, one click, then see that he came. REPEATABLE so
    // it stays pending, which keeps the not-spawned stall off his anchor.
    out.push_back(EventBuilder(kMapId, kEventTouchOrb, "Touch the Blood Filled Orb")
                      .Conditional(&OrbDue)
                      .Repeatable()
                      .PanelBeforeBoss(kZelemar)
                      .SummonHoldRadius(kOrbHoldRadius)
                      .Custom(HOOK_ORB_THERE)
                      .ClearRadius(kOrbX, kOrbY, kOrbZ, kOrbClearRadius, kOrbFloorBand)
                          .Timeout(kOrbClearMs).ContinueOnTimeout()
                      .UseGO(kBloodFilledOrb, kOrbSearch).OnlyIfSpawned().StartsEncounter()
                          .Timeout(kOrbUseMs).ContinueOnTimeout()
                      .WaitForSpawn(kZelemar, true, kZelemarComesMs).ContinueOnTimeout()
                      .Custom(HOOK_ZELEMAR_CAME)
                      .Build());
}

void RegisterRagefireChasmHooks(ObjectiveHookRegistry::HookTable& out)
{
    ObjectiveHookRegistry::AddHook(out, HOOK_ZELEMAR_CAME, &ZelemarCame);
    ObjectiveHookRegistry::AddHook(out, HOOK_ORB_THERE, &OrbThere);
}

void RegisterRagefireChasmRoster(std::vector<BossRosterPatch>& t)
{
    using namespace DcRoster;

    for (DcDifficultyGate const gate : {DcDifficultyGate::NormalOnly, DcDifficultyGate::HeroicOnly})
    {
        BossRosterPatch p;
        p.mapId = kMapId;
        p.gate = gate;
        p.add.push_back(MakeBossWithBit(kZelemar, kMapId, "Zelemar the Wrathful", kOrbX, kOrbY, kOrbZ,
                                        kEncounterZelemar, kOrderZelemar));
        p.add.back().sharedIndex = gate == DcDifficultyGate::NormalOnly;  // his number says nothing there
        p.reorder = {{kBazzalan, kOrderBazzalan}};
        t.push_back(std::move(p));
    }
}
