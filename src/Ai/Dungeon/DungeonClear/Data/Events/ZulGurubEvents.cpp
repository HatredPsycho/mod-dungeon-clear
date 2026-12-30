/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonEventTables.h"
#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonRosterBuilders.h"

#include <cmath>
#include <optional>

#include "GameObject.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Player.h"
#include "Playerbots.h"
#include "SharedDefines.h"
#include "Ai/Dungeon/DungeonClear/Action/DcActionShared.h"
#include "Ai/Dungeon/DungeonClear/Data/DcRareBosses.h"
#include "Ai/Dungeon/DungeonClear/DcValueKeys.h"
#include "Ai/Dungeon/DungeonClear/Overrides/ObjectiveHookRegistry.h"
#include "Ai/Dungeon/DungeonClear/Util/DcStatusPublisher.h"
#include "Ai/Dungeon/DungeonClear/Util/DcTargeting.h"

// --- Zul'Gurub (map 309) -----------------------------------------------------
//
// AUTHORED FROM THE CORE SCRIPTS (boss_arlokk.cpp, instance_zulgurub.cpp,
// zulgurub.h) and the world DB spawn rows; not yet validated live.
//
// Seven bosses auto-derive from BossSpawnIndex (kill-credit rows + creature
// spawns): Venoxis, Jeklik, Mar'li, Mandokir, Thekal, Jin'do, Hakkar.
//
//   * HIGH PRIESTESS JEKLIK (14517) is re-anchored on a floor camp below her
//     cave ledge, keeping her own kill-bit, and BossPullbackRegistry has the
//     tank force her into combat from there. She waits passive on a ledge with
//     no navigable route, so the ordinary engage never lands (see her row).
//
// Three encounters have no creature spawn row and are therefore silently absent:
//
//   * HIGH PRIESTESS ARLOKK (14515). Summoned by clicking the Gong of Bethekk
//     (GO 180526, go_gong_of_bethekk::OnGossipHello) at PosSummonArlokk; she then
//     walks to the gong. One of the five priests, so she belongs on the clear.
//     This patch adds her: a boss anchor ON the gong (the RFD Tuten'kash shape)
//     plus a repeatable event that rings it. The gong script refuses while she is
//     already within 25yd, and flags itself NOT_SELECTABLE once rung and again
//     when the instance loads with her DONE, which is what the condition reads.
//   * GRI'LEK (15082), the Edge of Madness. On CoA the Brazier of Madness (GO
//     180327) has no lock and always calls him: one click, no Gurubashi Mojo
//     Madness, and the other three never come. He is optional
//     (DungeonClear.SummonGrilek) and does nothing for Hakkar, so he goes where
//     the way passes, between Thekal and Mandokir. The brazier serves once: after
//     a wipe he is at his place again without it (ResetEncounter, boss_grilek_coa).
//   * GAHZ'RANKA (15114) needs a Mudskunk Lure fished up at the Pool of Muckrot.
//     Optional, and bots cannot farm the lure: off the roster.
//
// COMPLETION of these two reads the instance boss-state slot (DATA_ARLOKK = 3,
// DATA_EDGE_OF_MADNESS = 9), the slot BossAI writes on their death, rather than a DBC bit: the slots are pinned by
// zulgurub.h, the DBC bit numbers are not pinned anywhere in this module (same
// call as Molten Core's Majordomo / Ragnaros).
//
// ORDER: Hakkar last. He gains one Hakkar Power (24692: more damage, health and
// size) and one Aspect spell for each of the five priests still alive
// (boss_hakkar.cpp). The CoA DBC numbers him 5, before Mandokir and Jin'do, who
// give him nothing: his key is set past every encounter, and Arlokk, who has no
// row of her own here, gets hers from that DBC, 3. On CoA the five priests come
// first, then Mandokir and Jin'do; with other DBC numbers those two may come
// earlier, never after Hakkar.

namespace
{
    constexpr uint32 kMapId = 309;

    constexpr uint32 kArlokk = 14515;
    constexpr uint32 kJeklik = 14517;
    constexpr uint32 kHakkar = 14834;

    // Clear order, see ORDER above.
    constexpr int32 kOrderArlokk = 3;
    constexpr int32 kOrderGrilek = 5;  // Hakkar's number, free since he comes last
    constexpr int32 kOrderHakkar = 10;

    // Jeklik's pull-back camp; must match her BossPullbackRegistry row.
    constexpr float kJeklikCampX = -12286.9f, kJeklikCampY = -1384.0f, kJeklikCampZ = 132.9f;
    constexpr uint32 kGongOfBethekk = 180526;

    // zulgurub.h boss-state slot.
    constexpr int32 kSlotArlokk = 3;  // DATA_ARLOKK
    constexpr int32 kSlotGrilek = 9;  // DATA_EDGE_OF_MADNESS

    // Gong of Bethekk spawn (gameobject guid 28667).
    constexpr float kGongX = -11569.2f, kGongY = -1627.87f, kGongZ = 41.2767f;

    // The click reaches this far; matches the RFD gong's ring range.
    constexpr float kGongRingRange = 30.0f;
    constexpr float kGongSearch = 35.0f;

    // Pull stand-down radius around the gong and around Arlokk once she is up.
    // The default 80yd holds the pull off ~58 elites (the Zulian Panther pens,
    // Hakkari Shadow Hunters, the Blood Drinkers and Berserker on the way in), so
    // the tank would walk into them instead of pulling them. 20yd covers the gong
    // platform and her home point (PosMoveOnSpawn, 7yd from the gong).
    constexpr float kGongHoldRadius = 20.0f;

    constexpr uint32 kEventRingGong = 1;

    constexpr uint32 kGrilek = DcRareBosses::GRILEK;
    constexpr uint32 kBrazierOfMadness = 180327;
    constexpr float kBrazierX = -11887.1f, kBrazierY = -1889.8f, kBrazierZ = 63.5f;
    constexpr float kBrazierUseRange = 30.0f;
    constexpr float kBrazierSearch = 35.0f;
    constexpr float kBrazierFloorBand = 8.0f;
    constexpr float kBrazierHoldRadius = 20.0f;
    // The Mad Servants stand around the brazier; he comes 22yd from it.
    constexpr float kBrazierClearRadius = 25.0f;
    constexpr uint32 kBrazierClearMs = 180000;
    constexpr uint32 kGrilekComesMs = 10000;

    constexpr uint32 kEventLightBrazier = 2;
    constexpr uint32 HOOK_GRILEK_CAME = 70;

    bool ArlokkGongDue(Player* bot, AiObjectContext* /*context*/)
    {
        if (DcTargeting::FindLiveCreatureOnMap(bot, kArlokk))
            return false;
        InstanceScript* inst = DcTargeting::GetInstanceScript(bot);
        if (inst && inst->GetBossState(kSlotArlokk) == DONE)
            return false;
        GameObject* gong = bot->FindNearestGameObject(kGongOfBethekk, 200.0f);
        if (!gong || gong->HasGameObjectFlag(GO_FLAG_NOT_SELECTABLE))
            return false;
        return bot->IsWithinDist(gong, kGongRingRange);
    }

    // Only when he is the boss the clear is on: skipped, he is left alone.
    std::optional<DungeonBossInfo> GrilekNext(AiObjectContext* context)
    {
        std::optional<DungeonBossInfo> next =
            context->GetValue<std::optional<DungeonBossInfo>>(DcKey::NextDungeonBoss)->Get();
        if (next && next->entry != kGrilek)
            next.reset();
        return next;
    }

    bool GrilekBrazierDue(Player* bot, AiObjectContext* context)
    {
        if (std::fabs(bot->GetPositionZ() - kBrazierZ) > kBrazierFloorBand ||
            bot->GetExactDist2d(kBrazierX, kBrazierY) > kBrazierUseRange || !GrilekNext(context))
            return false;
        InstanceScript* inst = DcTargeting::GetInstanceScript(bot);
        return !(inst && inst->GetBossState(kSlotGrilek) == DONE) && !DcTargeting::FindLiveCreatureOnMap(bot, kGrilek);
    }

    // The brazier was lit and he had his time to come. The event repeats until he is
    // dead, so without him the clear would stay here: it goes on to the next boss.
    ObjectiveArriveResult GrilekCame(Player* bot, AiObjectContext* context, DungeonBossInfo const& /*info*/)
    {
        PlayerbotAI* const botAI = GET_PLAYERBOT_AI(bot);
        std::optional<DungeonBossInfo> const grilek = GrilekNext(context);
        if (!botAI || !grilek || DcTargeting::FindLiveCreatureOnMap(bot, kGrilek))
            return ObjectiveArriveResult::Done;

        LOG_INFO("playerbots.dungeonclear", "[DC:{}] the Brazier of Madness called nobody -> skipping Gri'lek",
                 bot->GetName());
        DcStatusPublisher::SendAddonMessage(
            botAI, "CHAT\tThe Brazier of Madness calls nobody. I go on without " + grilek->name + ".");
        DcActionShared::SkipBoss(botAI, *grilek);
        return ObjectiveArriveResult::Done;
    }
}

void RegisterZulGurubEvents(std::vector<DungeonEvent>& out)
{
    // RING THE GONG — one click. REPEATABLE so the event stays pending (which
    // keeps the not-spawned stall off Arlokk's anchor) until she is dead, and so a
    // wipe can ring it again once the gong resets. PanelBeforeBoss folds the row
    // into Arlokk's and holds the dynamic pull off while the tank parks on the
    // gong, but only within kGongHoldRadius so the trash around it is pulled
    // first.
    //
    // She spawns 62yd east (PosSummonArlokk) and runs to her home beside the gong.
    // Reaching it unengaged despawns her and re-enables the gong
    // (boss_arlokk JustReachedHome), so the tank waiting on the gong is what makes
    // her aggro on the way in.
    out.push_back(EventBuilder(kMapId, kEventRingGong, "Ring the Gong of Bethekk")
                      .Conditional(&ArlokkGongDue)
                      .Repeatable()
                      .PanelBeforeBoss(kArlokk)
                      .SummonHoldRadius(kGongHoldRadius)
                      .UseGO(kGongOfBethekk, kGongSearch).StartsEncounter()
                      .Build());

    // LIGHT THE BRAZIER — clear around it, one click, then see that he came.
    // REPEATABLE for the same reasons as the gong.
    out.push_back(EventBuilder(kMapId, kEventLightBrazier, "Light the Brazier of Madness")
                      .Conditional(&GrilekBrazierDue)
                      .Repeatable()
                      .PanelBeforeBoss(kGrilek)
                      .SummonHoldRadius(kBrazierHoldRadius)
                      .ClearRadius(kBrazierX, kBrazierY, kBrazierZ, kBrazierClearRadius, kBrazierFloorBand)
                          .Timeout(kBrazierClearMs).ContinueOnTimeout()
                      .UseGO(kBrazierOfMadness, kBrazierSearch).StartsEncounter()
                      .WaitForSpawn(kGrilek, true, kGrilekComesMs).ContinueOnTimeout()
                      .Custom(HOOK_GRILEK_CAME)
                      .Build());
}

void RegisterZulGurubHooks(ObjectiveHookRegistry::HookTable& out)
{
    ObjectiveHookRegistry::AddHook(out, HOOK_GRILEK_CAME, &GrilekCame);
}

void RegisterZulGurubRoster(std::vector<BossRosterPatch>& t)
{
    using namespace DcRoster;

    BossRosterPatch p;
    p.mapId = kMapId;
    p.remove = { kJeklik };
    p.add.push_back(MakeBoss(kJeklik, kMapId, "High Priestess Jeklik",
                             kJeklikCampX, kJeklikCampY, kJeklikCampZ,
                             /*completionFrom*/ kJeklik));
    p.add.push_back(MakeBoss(kArlokk, kMapId, "High Priestess Arlokk",
                             kGongX, kGongY, kGongZ, /*completionFrom*/ 0,
                             kOrderArlokk, kSlotArlokk));
    p.add.push_back(MakeBoss(kGrilek, kMapId, "Gri'lek",
                             kBrazierX, kBrazierY, kBrazierZ, /*completionFrom*/ 0,
                             kOrderGrilek, kSlotGrilek));
    p.reorder = {{kHakkar, kOrderHakkar}};
    t.push_back(std::move(p));
}
