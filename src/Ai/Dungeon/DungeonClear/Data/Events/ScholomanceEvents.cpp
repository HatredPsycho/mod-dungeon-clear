/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonEventTables.h"
#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonRosterBuilders.h"
#include "Ai/Dungeon/DungeonClear/Data/DungeonBossInfo.h"
#include "Ai/Dungeon/DungeonClear/DcValueKeys.h"
#include "Ai/Dungeon/DungeonClear/Util/DcTargeting.h"
#include "Ai/Dungeon/DungeonClear/Util/DcTickMemo.h"
#include "AiObjectContext.h"
#include "Creature.h"
#include "GameObject.h"
#include "Player.h"

#include <cmath>
#include <optional>

// --- Scholomance (map 289) — Marduk & Vectus ROOM-AGGRO PRE-CLEAR ----------
// Marduk Blackpool (10433) and Vectus (10432) are a linked pair (pulling either
// pulls both, see their SmartAI) collapsed into ONE boss anchored on Vectus by
// BossRosterRegistry (map 289). They sit in a chamber of ~32 Scholomance
// Students; though they do not pre-aggro, an AoE that wakes one wakes the pair
// while the room is still up. Re-use the shared room-aggro pre-clear model
// (condition 3 — DUE while DungeonClearRoomTrashValue still has room trash, with
// the RoomAggroRegistry geometry around the LIVE boss minus the boss aggro
// sphere / unreachable / door-blocked): the lone KillCreature(0 = room-trash
// mode) step gates the boss pull until the students are cleared, and
// DcRunEventAction drives the engage (nearest room trash first). Required (hold
// the pull until clear or the value gives up) and NEVER latched — the same row
// re-fires for the merged boss. Both 10432 and 10433 are in RoomAggroRegistry so
// the tracked boss's keep-away sphere protects the close trash and Marduk (off
// the roster) is excluded from being chased as a faction-15 student.

// --- Scholomance (map 289) — KIRTONOS THE HERALD, summoned at the brazier --
// Kirtonos (10506) has a real DungeonEncounter row (bit 8, kill credit on his
// entry) but no creature spawn, so the derived roster never lists him. He is
// summoned by the Brazier of the Herald (GO 175564, type 1, on the porch):
// its SmartAI sets instance data 0 (DATA_KIRTONOS_THE_HERALD) to IN_PROGRESS
// when the brazier is activated, and the instance script then summons him at
// KirtonosSpawn, closes the porch gate (175570) and flies him in. The core
// removes the brazier lock (Data1 = 0, no Blood of Innocents needed), so one
// click is enough. He lands, turns aggressive about 12s later and walks to
// the brazier, so a party standing at the brazier is what he engages. Until
// then he is airborne and NON_ATTACKABLE, and the event keeps the tank on the
// brazier: chasing him in flight sends it after a point snapped onto the floor
// below, 25yd under the party that he then lands on.
// A wipe makes him evade: the script despawns him, reopens the gate and
// resets the brazier, and a second click only summons while the instance
// state is NOT_STARTED, so a repeated click is harmless.
namespace
{
    constexpr uint32 kScholoMap = 289;
    constexpr uint32 kKirtonos = 10506;
    constexpr uint32 kKirtonosBit = 8;
    constexpr uint32 kBrazierOfTheHerald = 175564;
    // Brazier spawn (gameobject guid 43208).
    constexpr float kBrazierX = 325.12f, kBrazierY = 93.64f, kBrazierZ = 101.64f;
    constexpr float kBrazierUseRange = 25.0f;
    constexpr float kBrazierFloorBand = 6.0f;
    constexpr float kBrazierSearch = 30.0f;
    // Pull stand-down around the brazier while the party waits for him.
    constexpr float kBrazierHoldRadius = 15.0f;
    constexpr uint32 kEventLightBrazier = 2;

    bool KirtonosBrazierDue(Player* bot, AiObjectContext* /*context*/)
    {
        if (DcTargeting::CompletedEncounterMask(bot) & (1u << kKirtonosBit))
            return false;
        // Once he is up the event only holds the tank there until he has landed.
        // The click itself does not repeat: the lit brazier completes the step.
        Creature* kirtonos = DcTargeting::FindLiveCreatureOnMap(bot, kKirtonos);
        if (kirtonos && !kirtonos->HasUnitFlag(UNIT_FLAG_NON_ATTACKABLE))
            return false;
        GameObject* brazier = bot->FindNearestGameObject(kBrazierOfTheHerald, 200.0f);
        if (!brazier)
            return false;
        // Same floor only: the hall below the porch is within range too.
        return std::fabs(bot->GetPositionZ() - brazier->GetPositionZ()) <= kBrazierFloorBand &&
               bot->IsWithinDist(brazier, kBrazierUseRange);
    }

    // JANDICE BAROV'S ROOM has no other way in than through the floor above it. The
    // navmesh walks across that floor and has no link down, so the tank reached the
    // middle, was sent straight at her and fell in alone, while the others waited
    // for a route: they came down late, or never. The whole party goes down at once
    // instead. No ground down there is out of both her reach and her students': the
    // tank lands in front of her, on the side away from them, and the bots behind it.
    constexpr uint32 kJandice = 10503;
    constexpr uint32 kEventDropToJandice = 3;
    constexpr float kFloorX = 267.9f, kFloorY = 73.7f, kFloorZ = 110.0f;
    constexpr float kRoomX = 268.2f, kRoomY = 70.2f, kRoomZ = 95.9f;
    constexpr float kFacingHer = 1.571f;
    // Short of the floor above her: the trash up there still has to be pulled.
    constexpr float kJandiceHoldRadius = 10.0f;
    constexpr float kFloorReach = 6.0f;

    bool JandiceDropDue(Player* bot, AiObjectContext* context)
    {
        if (bot->GetExactDist(kFloorX, kFloorY, kFloorZ) > kFloorReach)
            return false;
        std::optional<DungeonBossInfo> const next =
            context->GetValue<std::optional<DungeonBossInfo>>(DcKey::NextDungeonBoss)->Get();
        if (!next || next->entry != kJandice)
            return false;
        // Gathered, rested and done looting: nobody comes back up.
        return DcTickMemoAccess::BetweenPullsReady(bot, context, /*requireNoLoot*/ true);
    }
}

void RegisterScholomanceEvents(std::vector<DungeonEvent>& out)
{
    // LIGHT THE BRAZIER — one click. REPEATABLE so the event stays pending
    // (which keeps the not-spawned stall off his anchor) until he is dead, and
    // so a wipe can light it again once the script resets it. PanelBeforeBoss
    // folds the row into Kirtonos's and holds the dynamic pull while the tank
    // waits on the porch.
    out.push_back(EventBuilder(kScholoMap, kEventLightBrazier, "Light the Brazier of the Herald")
                      .Conditional(&KirtonosBrazierDue)
                      .Repeatable()
                      .PanelBeforeBoss(kKirtonos)
                      .SummonHoldRadius(kBrazierHoldRadius)
                      .UseGO(kBrazierOfTheHerald, kBrazierSearch).StartsEncounter()
                      .Build());

    // REPEATABLE: after a wipe the party walks back to the floor above.
    out.push_back(EventBuilder(kScholoMap, kEventDropToJandice, "Drop into Jandice Barov's room")
                      .Conditional(&JandiceDropDue)
                      .Repeatable()
                      .PanelBeforeBoss(kJandice)
                      .SummonHoldRadius(kJandiceHoldRadius)
                      .TeleportParty(kFloorX, kFloorY, kFloorZ, kRoomX, kRoomY, kRoomZ, kFloorReach)
                      .LandFacing(kFacingHer)
                      .Build());

    out.push_back(EventBuilder(289, 1, "Clear the room (Marduk & Vectus)")
                      .Conditional(&DcRoomAggroPreClearCondition)
                      .KillCreature(/*room trash*/ 0)
                      .Build());
}

// --- roster patch (relocated from BossRosterRegistry) --------------------
void RegisterScholomanceRoster(std::vector<BossRosterPatch>& t)
{
    using namespace DcRoster;

    // --- Scholomance (map 289) — Marduk & Vectus, one merged boss ---
    // Marduk Blackpool (10433) and Vectus (10432) are two separate
    // DungeonEncounters that share one room ~18yd apart and are wired
    // together in SmartAI: each "On Aggro -> Set Data 3" and "On Data Set
    // 3 -> Attack Start", so pulling EITHER pulls BOTH. They do not
    // pre-aggro, but they stand in a chamber of ~32 Scholomance Students;
    // engaging them before the room is clear (or AoE-waking one while
    // clearing) drags the whole pile in.
    //
    // Collapse the pair into ONE boss, mirroring SM Cathedral
    // (Mograine/Whitemane): drop BOTH derived entries and re-add a single
    // "Marduk & Vectus" anchored on VECTUS's spawn (the boss nearest the
    // student cluster — the close trash at ~14yd then falls inside the
    // tracked boss's keep-away sphere and is left "coming with the boss").
    // The merged boss re-uses Vectus's real entry (10432) so the engage
    // pipeline drives a real creature, and inherits Vectus's own kill-bit
    // via inheritCompletionFrom (resolved from the base list before the
    // remove). Killing the linked pair flips that bit -> encounter done.
    // Marduk stays in RoomAggroRegistry (partner exclusion) but off the
    // roster, so the tank never routes to him separately. The room-aggro
    // pre-clear event (ScholomanceEvents.cpp, condition 3) clears the
    // students first.
    {
        BossRosterPatch p;
        p.mapId = 289;
        // Kirtonos is removed and re-added on the brazier so the patch holds
        // whether or not the derived list carries him (it does not: no spawn).
        p.remove = { 10432, 10433, kKirtonos };
        p.add = {
            MakeBoss(10432, 289, "Marduk & Vectus",
                     143.5f, 99.1f, 104.7f, /*completionFrom*/ 10432),
            MakeBossWithBit(kKirtonos, kScholoMap, "Kirtonos the Herald",
                            kBrazierX, kBrazierY, kBrazierZ, kKirtonosBit),
        };
        t.push_back(std::move(p));
    }
}
