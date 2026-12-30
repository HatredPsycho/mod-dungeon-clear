/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_DCSTAYRETURN_H
#define _PLAYERBOT_DCSTAYRETURN_H

// A healer held at camp during a pull is pinned with the stock "stay" strategy
// (DcFollowerLifecycle::ApplyFollowerPassive) so no stock mover walks it past the
// tank. That strategy also carries the stock "return to stay position" trigger,
// which fires whenever a saved stay point is set and more than followDistance away.
// Dungeon Clear never saves one, but a player's own "stay" order does — so a healer
// told to stay somewhere earlier was walked from camp back to that old point (up to
// ReactDistance, 150yd) in the middle of the pull, leaving the tank unhealed.
//
// During the hold the return is blocked by the multiplier. The saved point itself
// is left untouched: it is the player's order, and it takes effect again as soon as
// the hold is released.
namespace DcStayReturn
{
    inline constexpr char const* kActionName = "return to stay position";

    // Would the stock return walk the bot now? Mirrors ReturnToStayPositionTrigger
    // (a saved point beyond followDistance), with the camp hold on top.
    inline bool ReturnAllowed(bool healerHeld, bool stayPointSet, float distToStayPoint, float followDistance)
    {
        if (healerHeld)
            return false;
        return stayPointSet && distToStayPoint > followDistance;
    }
}

#endif
