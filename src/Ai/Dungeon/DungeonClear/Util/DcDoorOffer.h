/*
 * mod-dungeon-clear — DcDoorOffer.h
 *
 * A door that only its event opens, when that event never started. Bots alone
 * open it at once. With a player in the party it may be theirs to do, so the tank
 * says what it is about to do, waits, and leaves the door shut if they pause.
 * Pure (no core types), unit tested in t/TestDcDoorOffer.cpp.
 */

#ifndef _DC_DOOR_OFFER_H
#define _DC_DOOR_OFFER_H

#include <cstdint>
#include <limits>

struct DcDoorOffer
{
    enum class Answer : std::uint8_t
    {
        Leave,  // the players open it themselves
        Wait,   // said, and still time to refuse
        Open,
    };

    // Away from the door for this long, the wait starts over.
    static constexpr std::uint32_t FORGET_MS = 10000;

    std::uint64_t door = 0;
    std::uint32_t sinceMs = 0;
    std::uint32_t seenMs = 0;
    bool refused = false;
    bool waiting = false;  // the last answer was Wait: there is something to refuse
    std::uint32_t openingSinceMs = 0;  // set by Opening, 0 = not on its way
    std::uint32_t boss = 0;  // the one the tank was on its way to
    std::uint32_t waitForMs = 0;  // how long, as last asked
    float nearest = std::numeric_limits<float>::max();  // how close WalkingUp has come

    // Called on each look at a shut door. No wait set: the players' to open.
    Answer Ask(std::uint64_t shutDoor, std::uint32_t nowMs, std::uint32_t waitMs, std::uint32_t toBoss = 0)
    {
        if (door != shutDoor)
            *this = DcDoorOffer{shutDoor, nowMs, nowMs};
        boss = toBoss;
        waiting = false;
        if (refused || !waitMs)
            return Answer::Leave;
        if (nowMs - seenMs > FORGET_MS)
        {
            sinceMs = nowMs;
            nearest = std::numeric_limits<float>::max();
        }
        waitForMs = waitMs;
        seenMs = nowMs;
        waiting = nowMs - sinceMs < waitMs;
        return waiting ? Answer::Wait : Answer::Open;
    }

    // Said from further off (a walk-in blocked for a moment): the wait goes on while
    // the tank comes closer to the door, `distance` by its route. Not when it is
    // stuck on the way: the offer lapses, and it is free again.
    static constexpr std::uint32_t WALK_MS = 30000;  // at most, past the wait itself
    static constexpr float WALK_STEP = 0.5f;

    void WalkingUp(std::uint64_t shutDoor, std::uint32_t nowMs, float distance)
    {
        if (door != shutDoor || !waiting || nowMs - seenMs > FORGET_MS)
            return;
        if (distance >= nearest || distance > nearest - WALK_STEP || nowMs - sinceMs >= waitForMs + WALK_MS)
            return;
        nearest = distance;
        seenMs = nowMs;
    }

    // On its way after what opens it was used, and not open yet: the Seal of
    // Khaz'Mul takes 27 seconds.
    static constexpr std::uint32_t OPENING_MS = 40000;

    // Called on each look at the shut door from then on.
    void Opening(std::uint64_t shutDoor, std::uint32_t nowMs, std::uint32_t toBoss = 0)
    {
        if (door != shutDoor)
            *this = DcDoorOffer{shutDoor, nowMs, nowMs};
        boss = toBoss;
        waiting = false;
        if (!openingSinceMs)
            openingSinceMs = nowMs ? nowMs : 1;
        seenMs = nowMs;
    }

    // Whether the tank stays where it is. No path knows a shut door, so a tank that
    // walks on to the boss, or after the nearest hostile, goes through it, where no
    // player can follow.
    bool HoldsTheTank(bool doorShut, std::uint32_t nowMs) const
    {
        if (!doorShut || nowMs - seenMs > FORGET_MS)
            return false;
        return waiting || (openingSinceMs && nowMs - openingSinceMs < OPENING_MS);
    }

    // Whether that door is still what blocks the way, whatever the route says: it is
    // rebuilt every 15 seconds while the tank stands there, and a new one can miss
    // the door. Lost for FORGET_MS, the wait would start over. Not once the tank is
    // sent to another boss.
    bool StillBlocks(bool doorShut, std::uint32_t nowMs, std::uint32_t nextBoss) const
    {
        return nextBoss == boss && HoldsTheTank(doorShut, nowMs);
    }

    // The player paused: true when that was the answer to an offer still running.
    bool Refuse(std::uint32_t nowMs)
    {
        if (!waiting || nowMs - seenMs > FORGET_MS)
            return false;
        waiting = false;
        refused = true;
        return true;
    }
};

#endif
