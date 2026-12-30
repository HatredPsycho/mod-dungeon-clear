/*
 * mod-dungeon-clear — DcBlockNotice.h
 *
 * When to speak about a run that is standing still, and when to stop waiting for
 * a boss nobody can reach. Pure (no core types), unit tested in
 * t/TestDcBlockNotice.cpp; DcBlockWatch feeds it.
 */

#ifndef _DC_BLOCK_NOTICE_H
#define _DC_BLOCK_NOTICE_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace DcBlockNotice
{
    // A block that lifts for less than this is the same block: "stuck near X"
    // clears and comes back while the tank tries its way out.
    inline constexpr std::uint32_t GAP_MS = 10000;
    inline constexpr std::uint32_t REMIND_MS = 60000;

    struct Clock
    {
        bool running = false;
        bool warned = false;        // "moving on soon" was said
        bool leaving = false;       // the delay before moving on is counting
        std::uint32_t what = 0;     // boss entry, or 0 for a wait on the party
        std::uint32_t sinceMs = 0;
        std::uint32_t seenMs = 0;
        std::uint32_t saidMs = 0;
    };

    struct Sample
    {
        bool blocked = false;
        std::uint32_t what = 0;
        std::uint32_t moveOnMs = 0;  // 0: this block is the player's to lift
        std::uint32_t now = 0;
    };

    // The delay for this block: none while a player moves the tank himself (DcHandsOn). What would free it waits for
    // him to let go, and the delay starts then.
    inline std::uint32_t DelayFor(bool mayGiveUp, bool playerMoves, std::uint32_t moveOnMs)
    {
        return mayGiveUp && !playerMoves ? moveOnMs : 0;
    }

    enum class Say
    {
        Nothing,
        Remind,
        WarnMoveOn,  // half of the delay is spent
        MoveOn,
    };

    inline Say Observe(Clock& clock, Sample const& in)
    {
        bool const stale = clock.running && in.now - clock.seenMs >= GAP_MS;
        if (!in.blocked)
        {
            if (stale)
                clock = Clock{};
            return Say::Nothing;
        }
        if (!clock.running || stale || clock.what != in.what)
        {
            // The block itself was announced where it was found.
            clock = Clock{true, false, in.moveOnMs != 0, in.what, in.now, in.now, in.now};
            return Say::Nothing;
        }

        clock.seenMs = in.now;
        // The time spent on a door or an event the player had to deal with is not
        // time spent trying to reach the boss.
        if (in.moveOnMs && !clock.leaving)
        {
            clock.sinceMs = in.now;
            clock.warned = false;
        }
        clock.leaving = in.moveOnMs != 0;
        std::uint32_t const elapsed = in.now - clock.sinceMs;
        if (in.moveOnMs && elapsed >= in.moveOnMs)
        {
            clock = Clock{};
            return Say::MoveOn;
        }
        if (in.moveOnMs && !clock.warned && elapsed >= in.moveOnMs / 2)
        {
            clock.warned = true;
            clock.saidMs = in.now;
            return Say::WarnMoveOn;
        }
        if (in.now - clock.saidMs >= REMIND_MS)
        {
            clock.saidMs = in.now;
            return Say::Remind;
        }
        return Say::Nothing;
    }

    // One boss given up on, then no other until something gets done: when the
    // way itself is shut, every boss behind it looks unreachable in turn.
    struct GiveUps
    {
        bool spent = false;
        std::size_t left = 0;  // anchors left to do right after it
    };

    inline bool MayGiveUp(GiveUps const& ups, std::size_t left) { return !ups.spent || left != ups.left; }

    // What the party was told, by subject: the boss for a stall about one, the
    // text itself for the others. Two rungs of the ladder word the same stall
    // differently in one tick, so "the last thing said" does not tell a repeat.
    struct Said
    {
        std::string about;
        std::uint32_t seenMs = 0;
    };

    // True when `about` is news: not brought up for `quietMs`. DcBlockWatch
    // repeats what lasts.
    inline bool IsNews(std::vector<Said>& said, std::string const& about, std::uint32_t now, std::uint32_t quietMs)
    {
        said.erase(std::remove_if(said.begin(), said.end(),
                                  [&](Said const& one) { return now - one.seenMs >= quietMs; }),
                   said.end());
        for (Said& one : said)
            if (one.about == about)
            {
                one.seenMs = now;
                return false;
            }
        said.push_back({about, now});
        return true;
    }
}

#endif
