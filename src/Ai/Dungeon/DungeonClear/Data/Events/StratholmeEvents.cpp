/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonEventTables.h"
#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonRosterBuilders.h"

#include <cmath>
#include <list>

#include "Creature.h"
#include "GameObject.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Player.h"
#include "Playerbots.h"
#include "Ai/Dungeon/DungeonClear/Overrides/BossRosterRegistry.h"
#include "Ai/Dungeon/DungeonClear/Overrides/ObjectiveHookRegistry.h"
#include "Ai/Dungeon/DungeonClear/Util/DcTargeting.h"
#include "Ai/Dungeon/DungeonClear/DcRunState.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRun.h"
#include "Ai/Dungeon/DungeonClear/Util/DcThrottle.h"

// --- Stratholme (map 329) — live (Scarlet) side: Dathrohan -> Balnazzar -----
// The Balnazzar encounter (DBC bit 6) credits creature 10813 (Balnazzar), which
// has NO creature.sql spawn: it exists only via Grand Crusader Dathrohan's
// (10812) SmartAI, which at <=40% HP casts Balnazzar Transform and UpdateEntry's
// the SAME creature in place (10812 -> 10813, GUID preserved). BossSpawnIndex
// matches credit entries to spawns, so the spawn-less 10813 is dropped and the
// clear skips from Archivist Galford (bit 5) straight to the dead side, never
// fighting the live boss. (Same shape as Ramstein, also a spawn-less credit.)
//
// Fix: a BossRosterRegistry OBJECTIVE at Dathrohan's static spawn (bit 6, right
// after Galford), carrying anchored event 5. The objective only travels the tank
// in; an Objective completes on arrival WITHOUT engaging, so the event does the
// fighting: KillCreatureEngage(10812) seeks and pulls Dathrohan, then
// KillCreatureEngage(10813) finishes the transformed Balnazzar.
//
// Two steps, not one: a lone KillCreatureEngage(10812) would report Done the
// instant he transforms at 40% (no live 10812 remains) while Balnazzar is still
// up — the tank would latch the objective and walk off mid-fight. Step 2 holds
// until 10813 is actually dead. Non-persistent: both steps are idempotent
// kill-gates (no WaitForSpawn to false-complete across a combat gap, unlike the
// Slaughterhouse), and the whole fight is one continuous combat at a fixed spot,
// so a restart-from-0 after any combat lull just re-evaluates correctly.
//
// --- Stratholme (map 329) — the dead side / "Baron run" --------------------
// The Undead-side set-piece, verified from instance_stratholme.cpp. Two
// independent instance counters gate the whole thing; without orchestration the
// dungeon-clear tank pulls the open-air bosses but never finishes the gates and
// wedges. The five DBC bosses (Baroness, Nerub'enkan, Maleki, Ramstein, Baron)
// keep their natural anchors — we only add the bits the engage pipeline cannot
// reach on its own:
//
//   ZIGGURATS. Each of the three ziggurat bosses (Baroness 10436 / TYPE_ZIGGURAT1,
//   Nerub'enkan 10437 / TYPE_ZIGGURAT2, Maleki 10438 / TYPE_ZIGGURAT3) sits
//   OUTSIDE its ziggurat and is pulled normally. Its death sets TYPE_ZIGGURATx=1,
//   which OPENS the ziggurat door. INSIDE are Thuzadin Acolytes (10399); killing
//   them topples the Ash'ari Crystal (10415), whose SmartAI sets TYPE_ZIGGURATx=2
//   ("cleared"). The tank won't walk into the just-opened door for that trash on
//   its own — so a CONDITIONAL event per ziggurat fires the instant the door
//   opens (GetData==1) and ClearRadius-clears the chamber; it reads false again
//   at state 2 and never re-fires. With all three at 2 the core opens the
//   gauntlet + slaughter gates to the Slaughter Square.
//
//   SLAUGHTERHOUSE. The Slaughter Square holds pre-spawned abominations (Bile
//   Spewer 10416 / Venom Belcher 10417 — trash, not bosses). Killing them all
//   summons Ramstein the Gorger (10439); Ramstein's death spawns 33 Mindless
//   Undead (11030, wave 1); clearing those spawns 5 Black Guards (10394, wave 2,
//   ~20s later). The Mindless charge the party. The 5 Black Guards spawn behind
//   Ziggurat Door 04 (175405, the north door of the hall) and the instance opens
//   that door the moment they spawn (EVENT_SPAWN_BLACK_GUARD): it is THE door
//   between the hall and the Baron. The Baron door proper (175796, doors5) gates
//   nothing on this core: Baron Rivendare's SmartAI sets it open on Reset (spawn)
//   and only shuts it while he is in combat, so it already reads open when the
//   party reaches the hall. The guards walk to posts in the hall (on the Baron
//   path) and are fought there as trash. This whole chain is ONE persistent
//   anchored event (eventId 4) tied to a Slaughter-Square
//   objective anchor (BossRosterRegistry OBJ(1), ordered at key 12 so the tank
//   arrives after the ziggurats + Barthilas and before Baron). Persistent so
//   the many separate fights (each a >1s combat tick-gap that would otherwise
//   rewind the chain) don't reset progress.
//
// IMPORTANT — no instance-data gate for the slaughter phase. The instance
// exposes only TYPE_ZIGGURAT1/2/3 via GetData(); _slaughterProgress is private.
// So unlike ZulFarrak's temple (MoveToHoldUntilInstanceData) every slaughter
// gate here is a LIVE creature / GO-state read.
//
// A WaitForSpawn(wantAlive) gate is NOT safe here on its own: it passes only if
// an OUT-OF-COMBAT tick lands while the wave is alive, and the event engine is
// dormant in combat. The 33 Mindless charge the party seconds after Ramstein
// dies and hold it in combat until the last one falls, so the first tick the
// chain sees is after the wave — and a timed-out step on a required event is a
// STALL, not a skip. Five of five soak failures (sk-20261003-174711) sat on
// exactly that step for 236s with the party idle and the Black Guards already
// up or dead. So the wave-1 gate reads the side gate (opens the instant
// Ramstein dies, never closes), the wave-2 gate reads Ziggurat Door 04 (opens
// the instant the guards spawn, never closes), and the whole event completes
// the moment that door reads open (CompleteWhenGOState), whichever step it is on.
//
// It used to complete on the Baron door (175796). Baron's SmartAI opens that
// door on Reset, so on the NUC runs of 25/10 the event latched at step 0 on
// arrival ("completed at step 0: GO 175796 reads state 0", e.g.
// tr-20261025-092526-749) and the tank headed for the Baron with the
// abominations, Ramstein and both waves still pending, into the still-shut
// Ziggurat Door 04: "a closed door is blocking the path", auto-pause, and a
// stall whenever the hall chain did not finish on its own.

namespace
{
    // --- live side: Dathrohan -> Balnazzar -------------------------------
    constexpr uint32 STR_DATHROHAN = 10812;  // Grand Crusader Dathrohan (spawned)
    constexpr uint32 STR_BALNAZZAR = 10813;  // Balnazzar (UpdateEntry, no spawn)
    constexpr float STR_DATH_SEEK = 60.0f;   // engage-seek radius from the anchor
    constexpr uint32 STR_DATH_TIMEOUT = 120000;  // 2 min per phase

    // --- ziggurat acolyte chambers ---------------------------------------
    constexpr uint32 STR_ACOLYTE = 10399;  // Thuzadin Acolyte (inside; crystal-repair scan)

    // Ziggurat boss entries — used only for panel placement: each acolyte clear
    // sorts in the `dc bosses` panel just BEFORE the NEXT anchor in clear order
    // (PanelBeforeBoss), so it renders right after the boss whose death opened
    // its door instead of being dumped at the end as a generic off-path event.
    constexpr uint32 STR_NERUBENKAN = 10437;  // after Baroness's clear
    constexpr uint32 STR_MALEKI = 10438;      // after Nerub'enkan's clear

    // Mirror of instance_stratholme.cpp DataTypes (TYPE_ZIGGURAT1/2/3). The core
    // script header isn't reachable from the module, so the values are duplicated
    // here; they are stable vanilla instance-data ids.
    constexpr uint32 STR_TYPE_ZIGGURAT1 = 1;
    constexpr uint32 STR_TYPE_ZIGGURAT2 = 2;
    constexpr uint32 STR_TYPE_ZIGGURAT3 = 3;

    // Acolyte spawn-cluster centroids per ziggurat (creature.sql, map 329). Each
    // ClearRadius is anchored INSIDE the chamber; the conditional event's engage
    // pipeline drives the tank through the now-open door to clear it.
    constexpr float STR_ZIG1_X = 3847.4f, STR_ZIG1_Y = -3749.7f, STR_ZIG1_Z = 145.2f;  // Baroness
    constexpr float STR_ZIG2_X = 3838.8f, STR_ZIG2_Y = -3498.3f, STR_ZIG2_Z = 141.5f;  // Nerub'enkan
    constexpr float STR_ZIG3_X = 4059.0f, STR_ZIG3_Y = -3668.0f, STR_ZIG3_Z = 133.0f;  // Maleki

    constexpr float STR_ZIG_RADIUS = 18.0f;   // covers the inner chamber
    constexpr float STR_ZIG_ZBAND = 12.0f;    // keep the multi-level floors out
    // The chamber clear starts when its boss dies, wherever the party then is,
    // and runs through the fights on the way in. The 30s default ran out before
    // the tank ever left the trash it was fighting (tr-20261026-060602-254: the
    // first look at the step, right after a fight, found it 30.3s old).
    constexpr uint32 STR_ZIG_CLEAR_TIMEOUT = 300000;

    // --- ziggurat crystal repair -----------------------------------------
    // Every Thuzadin Acolyte's death SetData's the NEAREST live Ash'ari Crystal
    // (10415) within 200yd, and the crystal dies on that SetData whether or not
    // the instance accepts it — SetData(TYPE_ZIGGURATx, 2) only takes when the
    // state is exactly 1. Any acolyte that dies nearer another ziggurat's
    // crystal spends it — the likeliest culprit is the lone acolyte between the
    // ziggurats (3929.8,-3674.3), 118yd from crystal 1 and 128yd from crystal 3,
    // which reaches crystal 3 once crystal 1 is gone — and a crystal spent
    // against a state-0 ziggurat leaves it at 1 forever once its boss dies: both
    // Slaughter Square gates stay shut and the run pauses on a closed gate
    // (tr-20261003-200149-149; which acolyte did it was not logged). The
    // chamber clear used to latch on ClearRadius alone and hid it. So each
    // ziggurat event ends in a hook that holds until the state reads 2 and, when
    // the chamber's acolytes AND its crystal are already dead — nothing left in
    // the world can ever write the 2 — makes the crystal's own write itself.
    constexpr uint32 STR_ASHARI_CRYSTAL = 10415;
    // The crystal hovers ~50yd straight above its chamber floor; match it by
    // footprint, not 3D distance.
    constexpr float STR_CRYSTAL_XY = 10.0f;
    constexpr float STR_ZIG_SCAN = 120.0f;
    constexpr uint32 STR_ZIG_CONFIRM_TIMEOUT = 60000;

    // ObjectiveHookRegistry ids (one flat space; 41 and 44+ were free).
    constexpr uint32 STR_HOOK_ZIG1_CLEARED = 44;
    constexpr uint32 STR_HOOK_ZIG2_CLEARED = 45;
    constexpr uint32 STR_HOOK_ZIG3_CLEARED = 46;

    // --- slaughterhouse --------------------------------------------------
    constexpr uint32 STR_BILE_SPEWER = 10416;    // pre-spawned abomination
    constexpr uint32 STR_VENOM_BELCHER = 10417;  // pre-spawned abomination
    constexpr uint32 STR_RAMSTEIN = 10439;     // summoned once the abominations die
    constexpr uint32 STR_MINDLESS = 11030;     // wave 1 (33x mindless undead; documentary)
    // Active-seek radius for the abomination / Ramstein mop-up (issue #5). The
    // 13 abominations span ~68yd around the hall centre; the seek must cover the
    // whole hall from wherever the tank ended up mid-clear.
    constexpr float STR_ABOM_SEEK = 150.0f;

    // Monotonic phase doors (instance_stratholme.cpp). _slaughterProgress is NOT
    // exposed via GetData, but these doors are: each opens once and stays open, so
    // they are the bulletproof phase signal that survives the long continuous
    // combat (the event engine is dormant in combat) and bridges the multi-second
    // inter-wave lulls that would otherwise let a creature gate complete early.
    // NOT the Baron door 175796: Baron's SmartAI opens it on Reset (see header).
    constexpr uint32 STR_GO_SIDE_GATE = 175358;    // opens when Ramstein dies (wave 1)
    constexpr uint32 STR_GO_HALL_DOOR = 175405;    // Ziggurat Door 04: opens as the guards spawn
    constexpr uint32 STR_GO_OPEN = 0;              // GO_STATE_ACTIVE (open)
    // Ziggurat Door 04 (4032.9,-3388.8) sits ~26yd north of the hall centre and
    // the side gate (3960.6,-3392.9) ~75yd west of it; the default GO search is
    // only 20yd, so the waits need an explicit reach that finds them from
    // anywhere in the hall.
    constexpr float STR_DOOR_SEARCH = 120.0f;

    // Slaughterhouse-hall centre. NOT the old SlaughterPos (4032,-3378): that sits
    // at the north end RIGHT AT the still-closed Baron door (175796 @ -3364) and
    // doors4 (175405 @ -3389), so the approach hit the door and the tank deadlocked
    // ("closed door blocking path"). This centre is pulled ~37yd SOUTH into the
    // abomination field (they span Y -3380..-3444), reachable from the south
    // entrance gate (175373 @ -3469) without crossing any closed door. The radius
    // covers the whole hall; the zBand keeps the ramps/Baron landing out.
    constexpr float STR_SLAUGHTER_X = 4032.0f;
    constexpr float STR_SLAUGHTER_Y = -3415.0f;
    constexpr float STR_SLAUGHTER_Z = 118.0f;
    // Covers the whole hall with margin (farthest abomination spawn ~68yd) so a
    // patrolling straggler can't drift outside and false-complete the gate while
    // it's still alive (the undead wave spawns only once EVERY abomination dies,
    // so a missed one would deadlock the next step). Bosses (Baron) are excluded
    // from ClearRadius, and the gauntlet behind is already cleared, so a wide
    // radius is safe.
    constexpr float STR_SLAUGHTER_RADIUS = 80.0f;
    constexpr float STR_SLAUGHTER_ZBAND = 15.0f;

    // The whole slaughter chain runs minutes through continuous combat, so every
    // step gets a generous wall-clock timeout (the step timer is not paused in
    // combat — cf. ZulFarrak's 15-min wave step) to keep a long fight from
    // escalating to a stall.
    constexpr uint32 STR_PHASE_TIMEOUT = 300000;   // 5 min per phase
    constexpr uint32 STR_WAVE_GAP_TIMEOUT = 120000;  // 2 min to bridge a wave gap

    // DUE while a ziggurat boss is dead (door open, GetData==1) but the chamber
    // is not yet cleared (GetData==2). Reads false at 0 (boss still alive, door
    // shut) and at 2 (acolytes dead), so the event fires exactly in the
    // "acolytes still up" window and never re-fires — the instance state is the
    // latch, no ConditionalLatchKey needed.
    // The three chambers exist to open the Slaughter Square gate (175373,
    // CheckZiggurats). Once the party stands at that gate and it is open, a
    // chamber still at 1 has nothing left to unlock, and driving it from there
    // only stalls the run: the PC runs tr-20261025-182419-62 and -180929-35
    // reached the Slaughterhouse with 13/13 down, zig 2 still at 1, and stalled
    // on "Ziggurat 2 acolytes" 200yd from its chamber mid abomination fight.
    constexpr uint32 STR_GO_SLAUGHTER_GATE = 175373;
    constexpr float STR_SLAUGHTER_GATE_X = 4037.15f;
    constexpr float STR_SLAUGHTER_GATE_Y = -3469.15f;
    constexpr float STR_SLAUGHTER_GATE_NEAR = 120.0f;

    bool SlaughterGateOpenNearby(Player* bot)
    {
        if (bot->GetExactDist2d(STR_SLAUGHTER_GATE_X, STR_SLAUGHTER_GATE_Y) > STR_SLAUGHTER_GATE_NEAR)
            return false;
        GameObject* gate = bot->FindNearestGameObject(STR_GO_SLAUGHTER_GATE, STR_SLAUGHTER_GATE_NEAR);
        return gate && gate->GetGoState() != GO_STATE_READY;
    }

    bool ZigguratAcolytes(Player* bot, uint32 dataType)
    {
        InstanceScript* inst = DcTargeting::GetInstanceScript(bot);
        if (!inst || inst->GetData(dataType) != 1)
            return false;
        return !SlaughterGateOpenNearby(bot);
    }

    bool StrZig1(Player* bot, AiObjectContext* /*context*/)
    {
        return ZigguratAcolytes(bot, STR_TYPE_ZIGGURAT1);
    }

    bool StrZig2(Player* bot, AiObjectContext* /*context*/)
    {
        return ZigguratAcolytes(bot, STR_TYPE_ZIGGURAT2);
    }

    bool StrZig3(Player* bot, AiObjectContext* /*context*/)
    {
        return ZigguratAcolytes(bot, STR_TYPE_ZIGGURAT3);
    }

    // See the crystal-repair note above. Running while an acolyte or the crystal
    // of this chamber is still alive (the crystal will fire on the next acolyte
    // death); Done once the state is past 1.
    ObjectiveArriveResult ZigguratCleared(Player* bot, uint32 dataType,
                                          float cx, float cy, float cz)
    {
        InstanceScript* inst = DcTargeting::GetInstanceScript(bot);
        if (!bot || !inst || inst->GetData(dataType) != 1)
            return ObjectiveArriveResult::Done;

        std::list<Creature*> acolytes;
        bot->GetCreatureListWithEntryInGrid(acolytes, STR_ACOLYTE, STR_ZIG_SCAN);
        for (Creature* c : acolytes)
            if (c->IsAlive() && c->GetExactDist2d(cx, cy) <= STR_ZIG_RADIUS &&
                std::fabs(c->GetPositionZ() - cz) <= STR_ZIG_ZBAND)
                return ObjectiveArriveResult::Running;

        std::list<Creature*> crystals;
        bot->GetCreatureListWithEntryInGrid(crystals, STR_ASHARI_CRYSTAL, STR_ZIG_SCAN);
        for (Creature* c : crystals)
            if (c->IsAlive() && c->GetExactDist2d(cx, cy) <= STR_CRYSTAL_XY)
                return ObjectiveArriveResult::Running;

        LOG_WARN("playerbots.dungeonclear",
                 "[DC:{}] Stratholme ziggurat {} stuck at state 1 with its chamber clear "
                 "and its Ash'ari Crystal already spent -> SetData({}, 2)",
                 bot->GetName(), dataType, dataType);
        inst->SetData(dataType, 2);
        return ObjectiveArriveResult::Done;
    }

    // --- Timmy the Cruel (live side, Crusaders' Square) ------------------
    // Timmy (10808) is a STATIC spawn his SmartAI keeps INVISIBLE + passive
    // (faction 35) until no Crimson trash — Crimson Guardsman 10418 / Crimson
    // Conjuror 10419 / Crimson Gallant 10424 — remains within 75yd (conditions.sql
    // source_type 22, condition 29). Only then does he flip visible + hostile and
    // yell "TIMMY!". The dungeon-clear tank, walking straight to his boss anchor,
    // reached his spot before the pack was cleared and stalled on an un-engageable
    // boss (issue #5). A conditional ClearRadius — same shape as the ziggurat
    // acolyte clears — drives the tank to clear his pack first, then he activates.
    constexpr uint32 STR_TIMMY = 10808;
    constexpr uint32 STR_CRIMSON_GUARDSMAN = 10418;
    constexpr uint32 STR_CRIMSON_CONJUROR = 10419;
    constexpr uint32 STR_CRIMSON_GALLANT = 10424;
    constexpr float STR_TIMMY_X = 3651.62f;
    constexpr float STR_TIMMY_Y = -3190.08f;
    constexpr float STR_TIMMY_Z = 126.96f;
    // The test runs from TIMMY and must match his SmartAI gate: he waits at the west
    // end of the square (3612, -3190) for the whole yard, 75yd. At 40yd only one guard
    // was in reach, so with that one dead the event stood down while eleven others kept
    // him hidden, and the tank stood on an unattackable boss until the run timed out.
    constexpr float STR_TIMMY_TEST_RADIUS = 75.0f;
    // The clear runs from the MIDDLE of the square (STR_TIMMY_X/Y/Z, his old spot):
    // every guard his gate counts is within 36yd of it, the patrols beyond are not.
    constexpr float STR_TIMMY_CLEAR_RADIUS = 44.0f;
    constexpr float STR_TIMMY_ZBAND = 12.0f;
    // Only ARM the event once the tank is in Timmy's corner of the live side.
    // 60yd is well outside the boss engage range (so the pre-clear owns the
    // approach before the tank tries to pull passive Timmy) yet close enough that
    // the near edge of his pack is engage-reachable when it arms. Measured to his
    // static spawn, so it needs no loaded creature. WHY the gate exists: unlike
    // the ziggurat conditions (monotonic instance data that only turns true once
    // the tank is already at the chamber), this is a CREATURE-PRESENCE test that
    // reads true from the moment the map's grids load — i.e. with the tank still
    // at the instance entrance. A due conditional event drives immediately, and
    // the executor's ClearRadius step, evaluated from that far position, finds no
    // reachable hostile and reports Done — latching the event "complete" before
    // the tank has moved (the "Timmy room already cleared at the entrance" bug).
    // Proximity-gating the condition keeps it un-due until the tank is actually
    // there, exactly like the ziggurats.
    constexpr float STR_TIMMY_NEAR = 60.0f;

    // DUE while the tank is near Timmy AND he is still gated: any Crimson pack
    // member alive within 75yd of him. Reads false once they're cleared (he
    // activates), he's gone, or the tank is not yet in his corner — so the event
    // fires exactly in the "at Timmy, pack still up" window. The event repeats: a
    // pull that takes the tank out of the corner for a moment must not note it as
    // done with guards still standing.
    bool StrTimmyGated(Player* bot, AiObjectContext* context)
    {
        if (!bot ||
            bot->GetDistance(STR_TIMMY_X, STR_TIMMY_Y, STR_TIMMY_Z) > STR_TIMMY_NEAR)
            return false;  // not in Timmy's corner yet — don't arm from afar
        Creature* timmy = DcTargeting::FindLiveCreatureOnMap(bot, STR_TIMMY);
        if (!timmy)
            return false;  // grid not streamed in yet, or Timmy already dead
        Creature* guard = nullptr;
        for (uint32 const entry : {STR_CRIMSON_GUARDSMAN, STR_CRIMSON_CONJUROR, STR_CRIMSON_GALLANT})
            if (!guard)
                guard = timmy->FindNearestCreature(entry, STR_TIMMY_TEST_RADIUS, /*alive*/ true);
        if (!guard)
            return false;

        // Which guards he still waits for: the log is the only place that shows a
        // guard nobody can reach, or that his own test radius has changed.
        if (context && !DcRun::Of(context).Throttled(DcThrottle::TimmyGuardsLog, 10000))
        {
            std::string left;
            uint32 count = 0;
            for (uint32 const entry : {STR_CRIMSON_GUARDSMAN, STR_CRIMSON_CONJUROR, STR_CRIMSON_GALLANT})
            {
                std::list<Creature*> found;
                timmy->GetCreatureListWithEntryInGrid(found, entry, STR_TIMMY_TEST_RADIUS);
                for (Creature* c : found)
                    if (c->IsAlive())
                    {
                        ++count;
                        left += fmt::format(" {} at ({:.0f}, {:.0f}, {:.0f}), {:.1f}yd from him, {:.1f}yd from the tank;",
                                            entry, c->GetPositionX(), c->GetPositionY(), c->GetPositionZ(),
                                            timmy->GetExactDist(c), bot->GetExactDist(c));
                    }
            }
            LOG_INFO("playerbots.dungeonclear", "[DC:{}] Timmy still waits for {} guards:{}", bot->GetName(), count,
                     left);
        }
        return true;
    }
}

namespace
{
    bool StrZig1(Player* bot, AiObjectContext* context);
    bool StrZig2(Player* bot, AiObjectContext* context);
    bool StrZig3(Player* bot, AiObjectContext* context);
    bool StrTimmyGated(Player* bot, AiObjectContext* context);
}

void RegisterStratholmeEvents(std::vector<DungeonEvent>& out)
{
    // --- three ziggurat acolyte clears (conditional, fire on door-open) ----
    // ClearRadius (position-based) rather than KillCreature(10399): it drives
    // the tank into the chamber and clears whatever guards the crystal without
    // depending on the exact acolyte count, and the zBand keeps the chamber's
    // adjacent levels out of the clear. (void STR_MINDLESS — documentary: wave 1 gates on the side gate.)
    (void) STR_MINDLESS;

    // --- live side: Grand Crusader Dathrohan -> Balnazzar (anchored, id 5) --
    // Anchored at the Dathrohan objective (BossRosterRegistry OBJ(2), bit 6).
    // Step 1 seeks + engages Dathrohan; at 40% he UpdateEntry's to Balnazzar
    // (same GUID, already in combat), so no live 10812 remains -> step Done.
    // Step 2 holds until Balnazzar himself is dead, then the objective latches.
    out.push_back(EventBuilder(329, 5, "Grand Crusader Dathrohan (Balnazzar)")
                      .Anchored(6)
                      .KillCreatureEngage(STR_DATHROHAN, /*count*/ 1, STR_DATH_SEEK)
                          .Timeout(STR_DATH_TIMEOUT)
                      .KillCreatureEngage(STR_BALNAZZAR, /*count*/ 1, STR_DATH_SEEK)
                          .Timeout(STR_DATH_TIMEOUT)
                      .Build());

    // --- Timmy the Cruel pre-clear (conditional, id 6) ---------------------
    // Fires while his Crimson pack is still up within 75yd; the ClearRadius drives
    // the tank to clear it so his SmartAI flips him visible + hostile, then the
    // boss anchor engages him. See the StrTimmyGated note.
    out.push_back(EventBuilder(329, 6, "Timmy the Cruel (clear his pack)")
                      .Conditional(&StrTimmyGated)
                      .Repeatable()
                      .PanelBeforeBoss(STR_TIMMY)
                      .ClearRadius(STR_TIMMY_X, STR_TIMMY_Y, STR_TIMMY_Z,
                                   STR_TIMMY_CLEAR_RADIUS, STR_TIMMY_ZBAND)
                      .Build());

    out.push_back(EventBuilder(329, 1, "Ziggurat 1 acolytes (Baroness)")
                      .Conditional(&StrZig1)
                      .PanelBeforeBoss(STR_NERUBENKAN)
                      .ClearRadius(STR_ZIG1_X, STR_ZIG1_Y, STR_ZIG1_Z,
                                   STR_ZIG_RADIUS, STR_ZIG_ZBAND)
                          .Timeout(STR_ZIG_CLEAR_TIMEOUT)
                      .Custom(STR_HOOK_ZIG1_CLEARED)
                          .Timeout(STR_ZIG_CONFIRM_TIMEOUT)
                      .Build());

    out.push_back(EventBuilder(329, 2, "Ziggurat 2 acolytes (Nerub'enkan)")
                      .Conditional(&StrZig2)
                      .PanelBeforeBoss(STR_MALEKI)
                      .ClearRadius(STR_ZIG2_X, STR_ZIG2_Y, STR_ZIG2_Z,
                                   STR_ZIG_RADIUS, STR_ZIG_ZBAND)
                          .Timeout(STR_ZIG_CLEAR_TIMEOUT)
                      .Custom(STR_HOOK_ZIG2_CLEARED)
                          .Timeout(STR_ZIG_CONFIRM_TIMEOUT)
                      .Build());

    out.push_back(EventBuilder(329, 3, "Ziggurat 3 acolytes (Maleki)")
                      .Conditional(&StrZig3)
                      // After Maleki's clear the next anchor is the Slaughterhouse
                      // objective; sort just before it (all three ziggurats must be
                      // cleared before that gate opens).
                      .PanelBeforeBoss(BossRosterRegistry::ObjectiveEntry(1))
                      .ClearRadius(STR_ZIG3_X, STR_ZIG3_Y, STR_ZIG3_Z,
                                   STR_ZIG_RADIUS, STR_ZIG_ZBAND)
                          .Timeout(STR_ZIG_CLEAR_TIMEOUT)
                      .Custom(STR_HOOK_ZIG3_CLEARED)
                          .Timeout(STR_ZIG_CONFIRM_TIMEOUT)
                      .Build());

    // --- the slaughterhouse chain (persistent anchored, eventId 1) ---------
    // Anchored at the Slaughter-Square objective (BossRosterRegistry, OBJ(1),
    // encounterIndex 11). Boss-nav travels the tank in; the steps then run the
    // abomination -> Ramstein -> wave1 -> wave2 chain. Persistent so the kills
    // (each a >1s combat tick-gap) don't rewind the step list.
    out.push_back(EventBuilder(329, 4, "Slaughterhouse (Baron run)")
                      .Anchored(11)
                      .Persistent()
                      .CompleteWhenGOState(STR_GO_HALL_DOOR, STR_GO_OPEN, STR_DOOR_SEARCH)
                      // Ramstein's spawn script opens the hall door for a second and
                      // shuts it (smart_scripts 1043900): tr-20261027-025417-344
                      // latched the chain on that flash with Ramstein up and walked
                      // into the shut door. The side gate opens only on his death.
                      .CompleteAlsoNeedsGOState(STR_GO_SIDE_GATE, STR_GO_OPEN)
                      // 1. Clear the hall of the pre-spawned abominations (13x Bile
                      //    Spewer 10416 / Venom Belcher 10417). Ramstein is summoned
                      //    ONLY when EVERY abomination dies, so a single one left alive
                      //    wedges the run. The point-anchored ClearRadius is bot-centred
                      //    and reachability-filtered (NearestHostileNearPoint), so a few
                      //    far-corner abominations can be left behind — exactly the
                      //    "stragglers before Ramstein" report (issue #5).
                      .ClearRadius(STR_SLAUGHTER_X, STR_SLAUGHTER_Y, STR_SLAUGHTER_Z,
                                   STR_SLAUGHTER_RADIUS, STR_SLAUGHTER_ZBAND)
                          .Timeout(STR_PHASE_TIMEOUT)
                      // 1b/1c. Mop up any straggler abominations the centre clear
                      //    couldn't reach: KillCreatureEngage actively SEEKS each entry
                      //    via the engage pipeline (long-range walk-in), same fix as the
                      //    Black Guards below. Each no-ops instantly when none of its
                      //    entry is alive (the kill gate reports Done when the scan finds
                      //    nothing), so when the centre clear already took them all these
                      //    pass through in one tick. Both entries are covered because the
                      //    last-to-die (which triggers Ramstein) can be either type.
                      .KillCreatureEngage(STR_BILE_SPEWER, /*count*/ 1, STR_ABOM_SEEK)
                          .Timeout(STR_PHASE_TIMEOUT)
                      .KillCreatureEngage(STR_VENOM_BELCHER, /*count*/ 1, STR_ABOM_SEEK)
                          .Timeout(STR_PHASE_TIMEOUT)
                      // 1d. All abominations dead -> Ramstein the Gorger (10439) is now
                      //    summoned at SlaughterPos. Seek + kill him explicitly rather
                      //    than relying on the centre clear still running when he spawns
                      //    (it may have completed on the mop-up steps above). His death
                      //    starts wave 1. He has no creature.sql spawn / boss slot, so
                      //    KillCreatureEngage owns his kill-bit flip.
                      .KillCreatureEngage(STR_RAMSTEIN, /*count*/ 1, STR_ABOM_SEEK)
                          .Timeout(STR_PHASE_TIMEOUT)
                      // 2. Wave 1: Ramstein's death opens the side gate and spawns 33
                      //    Mindless Undead (11030) after a ~5s lull. Gate on the side
                      //    gate (monotonic — see the header note on why not
                      //    WaitForSpawn(Mindless)), then ClearRadius whatever of the
                      //    wave is still up — they charge the hall, so the radius +
                      //    reactive combat reap them; count-tolerant (TEMPSUMMON).
                      .WaitForGOState(STR_GO_SIDE_GATE, STR_GO_OPEN,
                                      /*timeoutMs*/ STR_WAVE_GAP_TIMEOUT,
                                      /*searchRadius*/ STR_DOOR_SEARCH)
                      .ClearRadius(STR_SLAUGHTER_X, STR_SLAUGHTER_Y, STR_SLAUGHTER_Z,
                                   STR_SLAUGHTER_RADIUS, STR_SLAUGHTER_ZBAND)
                          .Timeout(STR_PHASE_TIMEOUT)
                      // 3. Wave 2: ~20s after the last undead dies, the instance
                      //    spawns the 5 Black Guards (10394) behind Ziggurat Door 04
                      //    (175405) and opens that door in the same call: the door
                      //    between the hall and the Baron. Gate on it (monotonic, never
                      //    closes); the event-level CompleteWhenGOState above latches
                      //    the event on the same signal. The guards walk to posts in the
                      //    hall, on the Baron path, and are fought there as trash; their
                      //    deaths only open the Baron door, which Baron's SmartAI has
                      //    already opened. PHASE timeout, not the wave gap: the centre
                      //    clear above can finish before the 33 Mindless (spawned over
                      //    ~12s) reach the hall, and this wait then spans their fight.
                      .WaitForGOState(STR_GO_HALL_DOOR, STR_GO_OPEN,
                                      /*timeoutMs*/ STR_PHASE_TIMEOUT,
                                      /*searchRadius*/ STR_DOOR_SEARCH)
                      .Build());
}


void RegisterStratholmeHooks(ObjectiveHookRegistry::HookTable& out)
{
    ObjectiveHookRegistry::AddHook(out, STR_HOOK_ZIG1_CLEARED,
        [](Player* bot, AiObjectContext*, DungeonBossInfo const&)
        { return ZigguratCleared(bot, STR_TYPE_ZIGGURAT1, STR_ZIG1_X, STR_ZIG1_Y, STR_ZIG1_Z); });
    ObjectiveHookRegistry::AddHook(out, STR_HOOK_ZIG2_CLEARED,
        [](Player* bot, AiObjectContext*, DungeonBossInfo const&)
        { return ZigguratCleared(bot, STR_TYPE_ZIGGURAT2, STR_ZIG2_X, STR_ZIG2_Y, STR_ZIG2_Z); });
    ObjectiveHookRegistry::AddHook(out, STR_HOOK_ZIG3_CLEARED,
        [](Player* bot, AiObjectContext*, DungeonBossInfo const&)
        { return ZigguratCleared(bot, STR_TYPE_ZIGGURAT3, STR_ZIG3_X, STR_ZIG3_Y, STR_ZIG3_Z); });
}

// --- roster patch (relocated from BossRosterRegistry) --------------------
void RegisterStratholmeRoster(std::vector<BossRosterPatch>& t)
{
    using namespace DcRoster;

    // --- Stratholme (map 329) — the Slaughterhouse / Baron run --------
    // Ramstein the Gorger (DBC bit 11) is SUMMONED once the Slaughter
    // Square abominations die — he has no creature.sql spawn, so
    // BossSpawnIndex (which walks spawns) never lists him and the tank
    // can't anchor on him. Add ONE objective at the Slaughter Square
    // (SlaughterPos from instance_stratholme.cpp), ordered at key 12
    // (after the ziggurats + Barthilas, before Baron 13), carrying the
    // persistent slaughter event (eventId 4): clear the abominations ->
    // Ramstein -> 33 Mindless Undead -> 5 Black Guards, whose spawn opens
    // Ziggurat Door 04 (175405) between the hall and the Baron. The event's
    // KillCreatureEngage(Ramstein) flips his real bit when he dies
    // (objectives skip the completion-mask check, so the order key is a
    // pure ordering hint that can't collide).
    //
    // The three ziggurat bosses and Baron need NO remove/re-add — they have
    // static spawns and real bits and are pulled normally; their in-ziggurat
    // acolyte follow-ups are conditional events (1/2/3). They ARE reordered in
    // place (p.reorder) onto the shared 1..13 scale below.
    //
    // ORDER (issue #5). The full explicit clear path is stamped in p.reorder +
    // the objective/Barthilas orderOverrides below. The two structural fixes
    // it encodes: (a) the DBC bits put the ziggurats (Baroness 7, Nerub'enkan
    // 8, Maleki 9) BEFORE Magistrate Barthilas (10), but the dead-side path
    // runs Barthilas FIRST (he flees the entrance to warn the Baron), then the
    // ziggurats, then the slaughterhouse, then Baron; (b) the DBC lists The
    // Unforgiven / Hearthsinger Forresten first (bits 0/1), which forced a full
    // circle before the live side — they now clear after it. Every reorder
    // keeps each boss's real kill-bit (encounterIndex) untouched; only the
    // travel order moves.
    //
    // Both the live (Scarlet) and dead (Undead) sides stay in the list so
    // one run does both. Barthilas is remove+re-added (not p.reorder) because
    // his spawn coords are hand-authored to his static creature.sql spawn (he
    // relocates at run-time, but the anchor and engage pipeline handle his
    // flee); completionFrom = his own entry keeps kill-bit 10. See
    // StratholmeEvents.
    //
    // LIVE-SIDE BALNAZZAR. The Balnazzar encounter (DBC bit 6) credits
    // creature 10813 (Balnazzar), which has NO creature.sql spawn — it
    // exists only via Grand Crusader Dathrohan's (10812) on-aggro SmartAI,
    // which at <=40% HP casts Balnazzar Transform and UpdateEntry's the
    // SAME creature 10812 -> 10813. So BossSpawnIndex (which matches credit
    // entries to spawns) drops the encounter and the clear jumps straight
    // from Archivist Galford (bit 5) to the dead side — the live boss is
    // never fought. Same class as Ramstein. Fix: an OBJECTIVE at Dathrohan's
    // static spawn, ordered at key 5 (right after Galford at 4), carrying
    // event 5 (KillCreatureEngage 10812 -> 10813). Completion is the event
    // ("Balnazzar dead"), not the mask, so the objective's order key carries
    // no real kill-bit and can't collide with the real bit-6 the encounter
    // sets. See StratholmeEvents.
    {
        BossRosterPatch p;
        p.mapId = 329;
        p.remove = { 10435 };  // Barthilas — re-added below, reordered

        // Full explicit clear-path order (issue #5). orderOverride keys on a
        // contiguous 1..13 scale shared with the two objectives + Barthilas; each
        // auto-derived boss keeps its real DBC kill-bit (encounterIndex) untouched,
        // so completion detection is unaffected — only the travel order moves. The
        // two moved bosses are The Unforgiven (10516) and Hearthsinger Forresten
        // (10558): the DBC lists them first (bits 0/1, ahead of Timmy's 2), which
        // sent the tank on a full circle to Unforgiven -> Hearthsinger -> Timmy
        // before it ever reached the live side. They now clear AFTER the live side
        // (keys 6/7), on the way to the dead side.
        //
        //   1  Timmy the Cruel        (10808, DBC bit 2)  — first, live side
        //   2  Malor the Zealous      (11032, bit 4)
        //   3  Cannon Master Willey   (10997, bit 3)
        //   4  Archivist Galford      (10811, bit 5)
        //   5  Dathrohan/Balnazzar    (OBJ(2), event 5)   — live-side final
        //   6  The Unforgiven         (10516, bit 0)      — moved here
        //   7  Hearthsinger Forresten (10558, bit 1)      — moved here
        //   8  Magistrate Barthilas   (10435, bit 10)     — dead side begins
        //   9  Baroness Anastari      (10436, bit 7)
        //   10 Nerub'enkan            (10437, bit 8)
        //   11 Maleki the Pallid      (10438, bit 9)
        //   12 Slaughterhouse         (OBJ(1), event 4)
        //   13 Baron Rivendare        (10440, bit 12)
        p.reorder = {
            { 10808, 1 },   // Timmy the Cruel
            { 11032, 2 },   // Malor the Zealous     — before the Cannon Master
            { 10997, 3 },   // Cannon Master Willey
            { 10811, 4 },   // Archivist Galford
            { 10516, 6 },   // The Unforgiven         — after the live side
            { 10558, 7 },   // Hearthsinger Forresten — after the live side
            { 10436, 9 },   // Baroness Anastari
            { 10437, 10 },  // Nerub'enkan
            { 10438, 11 },  // Maleki the Pallid
            { 10440, 13 },  // Baron Rivendare
        };

        p.add = {
            MakeBoss(10435, 329, "Magistrate Barthilas",
                     3663.23f, -3619.14f, 137.98f,
                     /*completionFrom*/ 10435, /*orderOverride*/ 8),
            // Grand Crusader Dathrohan -> Balnazzar (live side). Objective
            // at his static spawn (creature.sql, map 329); event 5 seeks +
            // engages him and finishes the transformed Balnazzar. orderOverride
            // 5 = live-side final, just after Galford (4). See the LIVE-SIDE
            // BALNAZZAR note.
            MakeObjective(OBJ(2), /*encounterIndex*/ 6, 329,
                          "Grand Crusader Dathrohan",
                          3415.8f, -3044.5f, 136.8f, /*arriveRadius*/ 30.0f,
                          /*gateEntry*/ 0, /*hook*/ 0, /*eventId*/ 5,
                          /*orderOverride*/ 5),
            // Anchor pulled ~37yd SOUTH of SlaughterPos into the abomination
            // hall: SlaughterPos (4032,-3378) sits at the still-closed Baron
            // door (175796 @ -3364), so the approach hit the door and stalled
            // ("closed door blocking path"). This spot is in the open hall,
            // reachable from the south entrance gate without crossing a closed
            // door; the event's ClearRadius (r80) covers the whole hall.
            // arriveRadius 40, not 30: the route in from the gauntlet wedges the
            // tank around x 4061-4064, 30.0-30.5yd from this point, and three
            // runs of 26/10 (tr-20261026-024152-160, -034605-211, -060716-268)
            // sat there ten minutes, 13/13 down, never "arrived".
            // orderOverride 12 = after the ziggurats (11), before Baron (13).
            MakeObjective(OBJ(1), /*encounterIndex*/ 11, 329,
                          "Slaughterhouse (Baron run)",
                          4032.0f, -3415.0f, 118.0f, /*arriveRadius*/ 40.0f,
                          /*gateEntry*/ 0, /*hook*/ 0, /*eventId*/ 4,
                          /*orderOverride*/ 12),
        };
        t.push_back(std::move(p));
    }
}
