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

    // Called on each look at a shut door. No wait set: the players' to open.
    Answer Ask(std::uint64_t shutDoor, std::uint32_t nowMs, std::uint32_t waitMs)
    {
        if (door != shutDoor)
            *this = DcDoorOffer{shutDoor, nowMs, nowMs};
        waiting = false;
        if (refused || !waitMs)
            return Answer::Leave;
        if (nowMs - seenMs > FORGET_MS)
            sinceMs = nowMs;
        seenMs = nowMs;
        waiting = nowMs - sinceMs < waitMs;
        return waiting ? Answer::Wait : Answer::Open;
    }

    // Said, not answered, and the party still at the door.
    bool Waiting(std::uint32_t nowMs) const { return waiting && nowMs - seenMs <= FORGET_MS; }

    // The player paused: true when that was the answer to an offer still running.
    bool Refuse(std::uint32_t nowMs)
    {
        if (!Waiting(nowMs))
            return false;
        waiting = false;
        refused = true;
        return true;
    }
};

#endif
