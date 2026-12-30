/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "Log.h"

#include <cmath>
#include <list>

#include "Creature.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "Timer.h"

#include "Ai/Dungeon/DungeonClear/Action/DungeonClearActions.h"
#include "Ai/Dungeon/DungeonClear/DcRunState.h"
#include "Ai/Dungeon/DungeonClear/DcValueKeys.h"
#include "Ai/Dungeon/DungeonClear/Trigger/DungeonClearTriggers.h"
#include "Ai/Dungeon/DungeonClear/Util/DcEmbryoWavesDecision.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPlayerLed.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPlayerLedDecision.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRun.h"
#include "Ai/Dungeon/DungeonClear/Util/DcThrottle.h"

// Road to De Other Side's Chimeric Embryo — the PER-BOT half of "stand inside
// the green circle while the poison waves circle it". The rule is DcEmbryoWaves
// (Util/DcEmbryoWavesDecision.h); this feeds it a live bot and walks the bot in.
//
// A RUNG, NOT A WORLD TICK, for the Iron Hall's reason: the movers that leave a
// bot in the band (the follow, the regroup, the heal reposition, stock reach)
// are actions in the two engines, so the walk in has to outrank them there.
namespace
{
    namespace E = DcEmbryoWaves;

    // How far around the bot to look for the circle helper: the arena is ~25yd
    // across, the helper sits at its middle.
    constexpr float CIRCLE_SCAN = 60.0f;

    struct RingView
    {
        E::Verdict verdict{};
        bool fresh = false;   // the walk began this evaluation
        float dist = 0.0f;
        float z = 0.0f;
    };

    // The egg phase is on while the circle helper is up: the script summons it
    // when the phase starts and despawns it, with both waves, when it ends.
    Creature* FindCircle(Player* bot)
    {
        std::list<Creature*> helpers;
        bot->GetCreatureListWithEntryInGrid(helpers, E::NPC_POISON_ZONE, CIRCLE_SCAN);
        for (Creature* helper : helpers)
            if (helper->IsAlive() && helper->HasAura(E::SPELL_POISON_CIRCLE) &&
                std::fabs(helper->GetPositionZ() - bot->GetPositionZ()) < E::WAVE_Z + 4.0f)
                return helper;
        return nullptr;
    }

    // Resolves the rung and STORES THE LATCH, so the trigger and the action agree.
    RingView Probe(Player* bot, PlayerbotAI* botAI)
    {
        RingView v;
        if (!bot || !botAI || bot->isDead() || bot->GetMapId() != E::MAP_ID)
            return v;

        DcRunState& st = DcRun::Of(botAI);
        // A running clear only (a paused or finished one hands the bot back).
        Player* tank = botAI->GetAiObjectContext()->GetValue<Player*>(DcKey::PartyTank)->Get();
        // Player-led: the Main Tank plays the phase himself, and the bot tanks
        // are his off-tanks, held where his orders put them.
        if (!tank || !DcPlayerLedDecision::MemberRungApplies(DcPlayerLed::IsHumanTank(tank), PlayerbotAI::IsTank(bot)))
        {
            st.embryoRingMs = 0;
            return v;
        }

        Creature* circle = FindCircle(bot);
        if (!circle)
        {
            st.embryoRingMs = 0;
            return v;
        }

        v.verdict = E::Decide(bot->GetPositionX(), bot->GetPositionY(), circle->GetPositionX(),
                              circle->GetPositionY(), st.embryoRingMs != 0);
        if (!v.verdict.walk)
        {
            st.embryoRingMs = 0;
            return v;
        }
        v.fresh = st.embryoRingMs == 0;
        if (v.fresh)
            st.embryoRingMs = getMSTime() ? getMSTime() : 1u;
        v.dist = bot->GetExactDist2d(circle);
        v.z = circle->GetPositionZ();
        return v;
    }
}

bool DungeonClearEmbryoWavesTrigger::IsActive()
{
    // Map first: registered in both engines on every bot, and everywhere outside
    // Road to De Other Side it must cost one integer compare.
    if (!bot || bot->isDead() || bot->GetMapId() != DcEmbryoWaves::MAP_ID)
        return false;

    if (bot->HasUnitState(UNIT_STATE_STUNNED | UNIT_STATE_FLEEING |
                          UNIT_STATE_CONFUSED | UNIT_STATE_ROOT))
        return false;

    return Probe(bot, botAI).verdict.walk;
}

bool DungeonClearEmbryoWavesAction::Execute(Event /*event*/)
{
    if (!bot || !botAI)
        return false;

    RingView const v = Probe(bot, botAI);
    if (!v.verdict.walk)
        return false;  // raced clear between the trigger and here

    // CLAIM the tick while the walk is in flight: handing it to the engine is
    // how stock MoveChase turns the bot round halfway, in the band.
    DcRunState& st = DcRun::Of(botAI);
    if (st.ThrottledIssue(DcThrottle::EmbryoWavesIssue, v.verdict.x, v.verdict.y, v.z,
                          /*epsilon*/ 1.0f, /*windowMs*/ 500) &&
        bot->isMoving())
        return true;

    if (!DcMoveTo(bot->GetMapId(), v.verdict.x, v.verdict.y, v.z, /*idle*/ false,
                  /*react*/ false, /*normal_only*/ false, /*exact_waypoint*/ false,
                  MovementPriority::MOVEMENT_COMBAT))
    {
        st.embryoRingMs = 0;
        return false;
    }

    if (v.fresh)
        LOG_DEBUG("playerbots.dungeonclear",
                  "[DC:{}] Chimeric Embryo — poison waves up, {:.1f}yd from the middle, walking inside the "
                  "circle to ({:.1f}, {:.1f})",
                  bot->GetName(), v.dist, v.verdict.x, v.verdict.y);
    return true;
}
