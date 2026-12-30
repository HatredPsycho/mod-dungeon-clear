/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_DCEMBRYOWAVESDECISION_H
#define _PLAYERBOT_DCEMBRYOWAVESDECISION_H

#include <cmath>

#include "Define.h"

// PURE kernel for Road to De Other Side's Chimeric Embryo (map 937): the poison
// waves of his egg phase. Every number below is read off the boss script
// (boss_coa_chimeric_embryo, CoAOtherSideEmbryo.cpp) and the CoA spell data.
//
// THE MECHANIC. Under 50% health (and again 60s after he lands, twice at most)
// the Embryo takes off over the arena middle and summons a Poison Zone helper
// (162739) there with the green circle visual (256875, a dummy: it does not
// hurt). Seven seconds later two more 162739 appear on a 14.5yd orbit around
// the middle, and at nine seconds each one gets 256874, a periodic trigger of
// Poison Wave (256877) every 500ms, and starts circling the middle at 3.75yd/s.
// The wave's target filter (spell_coa_embryo_runover) hits a player inside an
// ellipse around the moving helper: 6.5yd ahead, 4.5yd behind, 4.5yd to either
// side, within 4yd of height. A hit is shadow damage and a knockback away from
// the helper, often into the other wave. The phase ends at 47s, when the
// circle and both waves despawn.
//
// THE RULE. The waves sweep a band from 10yd (orbit minus half-width) to 19yd
// around the middle, and never reach inside it. So while the circle is up,
// every member stands inside it: a member further than HOLD from the middle
// walks to AIM on its own side. The waves only start moving two seconds after
// they appear, nine after the circle, which is time enough to cross the band
// once. Nothing in the phase can be attacked (the boss and the eggs are
// non-attackable), so holding the middle costs nothing.
namespace DcEmbryoWaves
{
    constexpr uint32 MAP_ID = 937;
    constexpr uint32 NPC_POISON_ZONE = 162739;
    constexpr uint32 SPELL_POISON_CIRCLE = 256875;

    // ArenaMiddle in the boss script, the centre of the circle and the orbit.
    constexpr float ARENA_X = 304.429f;
    constexpr float ARENA_Y = -206.081f;
    constexpr float ARENA_Z = 341.841f;

    // The waves, as the script defines them.
    constexpr float ORBIT_RADIUS = 14.5f;
    constexpr float BLOB_AHEAD = 6.5f;
    constexpr float BLOB_BEHIND = 4.5f;
    constexpr float BLOB_SIDE = 4.5f;
    constexpr float WAVE_Z = 4.0f;
    // The orbit is a 24-point spline, so between two points the helper cuts
    // inside the circle: 14.5 * cos(7.5deg) = 14.38yd.
    constexpr float ORBIT_CHORD_RADIUS = 14.376f;
    // Closest any wave comes to the middle.
    constexpr float SWEEP_INNER = ORBIT_CHORD_RADIUS - BLOB_SIDE;

    // A member past HOLD walks back to AIM; the gap is the hysteresis.
    constexpr float HOLD = 8.0f;
    constexpr float AIM = 5.0f;
    // A walk in flight ends inside this.
    constexpr float ARRIVE = AIM + 1.0f;

    static_assert(HOLD < SWEEP_INNER, "the hold radius must stay inside the band the waves sweep");
    static_assert(ARRIVE < HOLD, "a walk must end inside the hold radius");

    // The script's own hit test (OnBlob): the target relative to a helper at
    // (bx, by) facing `facing`.
    inline bool OnWave(float bx, float by, float facing, float px, float py)
    {
        float const dx = px - bx;
        float const dy = py - by;
        float const dist = std::hypot(dx, dy);
        float const off = std::atan2(dy, dx) - facing;
        float const along = dist * std::cos(off);
        float const across = dist * std::sin(off);
        float const centre = (BLOB_AHEAD - BLOB_BEHIND) / 2.0f;
        float const halfAlong = (BLOB_AHEAD + BLOB_BEHIND) / 2.0f;
        float const a = (along - centre) / halfAlong;
        float const b = across / BLOB_SIDE;
        return a * a + b * b <= 1.0f;
    }

    struct Verdict
    {
        bool walk = false;   // walk to (x, y)
        float x = 0.0f;
        float y = 0.0f;
    };

    // `walking`: the member is already on its way in (stored latch). It keeps
    // walking until ARRIVE; a member at rest starts only past HOLD. The aim is
    // on the member's own side of the middle, so it crosses the band once, by
    // the shortest way.
    inline Verdict Decide(float botX, float botY, float midX, float midY, bool walking)
    {
        Verdict v;
        float const d = std::hypot(botX - midX, botY - midY);
        if (d <= (walking ? ARRIVE : HOLD) || d <= 0.01f)
            return v;
        v.walk = true;
        v.x = midX + (botX - midX) / d * AIM;
        v.y = midY + (botY - midY) / d * AIM;
        return v;
    }
}

#endif  // _PLAYERBOT_DCEMBRYOWAVESDECISION_H
