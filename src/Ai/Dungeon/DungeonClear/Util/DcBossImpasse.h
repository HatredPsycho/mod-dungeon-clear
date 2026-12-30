/*
 * mod-dungeon-clear — DcBossImpasse.h
 *
 * When a run that stands at a boss or an objective without getting anywhere has
 * to say so and stop. The other stalls are declared by the rung that failed; this
 * one is for the silent case, where each rung waits for another one. Pure (no core
 * types), unit tested in t/TestDcBossImpasse.cpp; DcBossImpasseWatch feeds it.
 */

#ifndef _DC_BOSS_IMPASSE_H
#define _DC_BOSS_IMPASSE_H

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace DcBossImpasse
{
    // Two fights closer than this are one try: a boss that leaves combat may be
    // tagged again at once.
    inline constexpr std::uint32_t TRY_GAP_MS = 5000;
    // A failed try this old says nothing about the present any more.
    inline constexpr std::uint32_t TRY_FORGET_MS = 600000;
    // Longer without a sample than this, only this much is counted.
    inline constexpr std::uint32_t MAX_STEP_MS = 2000;

    // A boss who is hit without fighting back heals between two blows, so the same blow
    // would be progress for ever. Out of a fight only this much below his lowest is.
    inline constexpr float IDLE_LOSS_PCT = 3.0f;

    struct Limits
    {
        std::uint32_t tries = 0;   // fights with him that never hurt him; 0 = no limit
        std::uint32_t waitMs = 0;  // time at him without a fight; 0 = no limit
    };

    // What the world says, one flag for each reason not to count.
    struct Facts
    {
        // The target is not ours to judge: the clock starts again.
        bool alive = false;           // the boss stands, or the objective is not done
        bool leaderAlive = false;
        bool playerDrives = false;    // the player moves the tank
        bool eventRuns = false;       // an event is due that does not hold this very boss back
        bool encounterDriver = false; // a driver of its own holds the raid (Razorgore's eggs)

        // The tank waits for something that ends by itself or has its own limit.
        bool pullRuns = false;
        bool patrolHold = false;
        bool muster = false;
        bool stalled = false;         // said already, by the rung that failed
        bool rezPending = false;
        bool looting = false;
        bool partyNotReady = false;
        bool doorShut = false;
        bool roomClear = false;
    };

    constexpr bool Judged(Facts const& f)
    {
        return f.alive && f.leaderAlive && !f.playerDrives && !f.eventRuns && !f.encounterDriver;
    }

    constexpr bool Busy(Facts const& f)
    {
        return f.pullRuns || f.patrolHold || f.muster || f.stalled || f.rezPending || f.looting || f.partyNotReady ||
               f.doorShut || f.roomClear;
    }

    // A shut door is waited for. Not one the tank attacks through, like the cells beside
    // Rethilgore: nobody opens it, and the time spent at the boss behind it counts.
    constexpr bool DoorHoldsTheTank(bool shut, bool attacksThrough)
    {
        return shut && !attacksThrough;
    }

    // What a member flagged in combat means for the clock.
    enum class Flag
    {
        None,
        Unsure,    // nobody fights, but not for long enough to be sure: the clock waits
        Leftover,  // no fight behind it: the tank goes on at the boss, and so does the clock
        Fight,     // the clock starts again
    };

    // `leftover` is DcCombatFlag::IsPhantomFlag, true only after a few seconds without a
    // fight. A flag that drops and comes back asks for those seconds anew every time, so
    // they must not count as a fight: the clock would start again with each of them.
    constexpr Flag ReadFlag(bool flagged, bool engaged, bool leftover, bool bossFights)
    {
        if (!flagged)
            return Flag::None;
        if (engaged || bossFights)
            return Flag::Fight;
        return leftover ? Flag::Leftover : Flag::Unsure;
    }

    // A due event has the run, except the one that opens the very boss the run is
    // after: when nobody gets on with that one, he is what the run is stuck at.
    constexpr bool EventHasTheRun(bool due, std::uint32_t gatesBoss, std::uint32_t target)
    {
        return due && gatesBoss != target;
    }

    // Who died in the instance. A spawn dead again before its own respawn time was
    // raised by the event starting over, which is no progress. One that came back in
    // its own time says nothing either way. The dead of a wave are summoned: no spawn
    // id, always new.
    struct Deaths
    {
        struct Spawn
        {
            std::uint32_t lastMs = 0;
            std::uint32_t raised = 0;
        };

        std::uint32_t fresh = 0;    // died for the first time
        std::uint32_t total = 0;
        std::uint32_t repeats = 0;  // how often the spawn raised the most was raised
        std::unordered_map<std::uint32_t, Spawn> bySpawn;

        void Add(std::uint32_t spawnId, std::uint32_t nowMs, std::uint32_t respawnSecs)
        {
            ++total;
            if (!spawnId)
            {
                ++fresh;
                return;
            }
            auto const [it, first] = bySpawn.try_emplace(spawnId);
            Spawn& spawn = it->second;
            if (first)
                ++fresh;
            else if (std::uint64_t(nowMs - spawn.lastMs) < std::uint64_t(respawnSecs) * 1000)
                repeats = std::max(repeats, ++spawn.raised);
            spawn.lastMs = nowMs;
        }
    };

    struct Sample
    {
        std::uint32_t now = 0;
        std::uint32_t target = 0;    // the boss or objective the run is after; 0 = none, or not ours to judge
        std::uint32_t progress = 0;  // anything that changes when the run gets on
        bool atTarget = false;       // the tank is where the fight starts from, or pulls the boss
        bool busy = false;
        bool partyFights = false;
        bool targetFights = false;   // for an objective: the party does
        bool attackable = true;
        bool objective = false;      // only its fights are counted: a scripted wait has its own limit
        std::uint32_t deaths = 0;    // at an objective, a fight that killed is no failed try...
        std::uint32_t repeats = 0;   // ...but the event starting over is one
        float healthPct = 100.0f;
    };

    struct Clock
    {
        std::uint32_t target = 0;
        std::uint32_t progress = 0;
        std::uint32_t lastMs = 0;
        std::uint32_t waitedMs = 0;
        std::uint32_t tries = 0;
        std::uint32_t lastTryMs = 0;
        std::uint32_t deaths = 0;
        std::uint32_t repeats = 0;
        float healthPct = 100.0f;
        float idleLowPct = 100.0f;  // his lowest that counted, while he fights nobody
        bool wasAt = false;     // where the tank was before the fight
        bool fighting = false;  // a fight that started from there
        bool seen = false;      // he fought at the last sample
        bool hurt = false;      // the fight in hand took health off him
    };

    enum class Why
    {
        Nothing,
        NotAttackable,  // something still protects or hides him
        KeepsLeaving,   // every fight ended before he lost any health
        NoPull,         // he can be attacked, and nobody does
        StartsOver,     // the fights of an objective end without bringing it on
        StandsStill,    // the fight goes on, and no enemy in it ever gets lower
    };

    inline Why Observe(Clock& clock, Sample const& in, Limits const& limits)
    {
        bool const same = in.target && clock.target == in.target;
        bool const lower = in.healthPct < (same ? clock.healthPct : 100.0f);
        bool const hurt = lower && (!same || in.targetFights || in.healthPct <= clock.idleLowPct - IDLE_LOSS_PCT);
        if (!same || clock.progress != in.progress || hurt)
        {
            Clock const before = clock;
            clock = Clock{};
            clock.target = in.target;
            clock.progress = in.progress;
            clock.lastMs = in.now;
            clock.healthPct = in.healthPct;
            clock.idleLowPct = in.targetFights ? 100.0f : hurt ? in.healthPct : same ? before.idleLowPct : 100.0f;
            clock.deaths = in.deaths;
            clock.repeats = in.repeats;
            clock.wasAt = in.partyFights ? same && before.wasAt : in.atTarget;
            clock.seen = in.target && in.targetFights;
            clock.fighting = same && clock.seen && (before.fighting || (!before.seen && before.wasAt));
            clock.hurt = clock.fighting && (hurt || before.hurt || clock.progress != before.progress);
            return Why::Nothing;
        }
        std::uint32_t const step = std::min(in.now - clock.lastMs, MAX_STEP_MS);
        clock.lastMs = in.now;
        clock.healthPct = in.healthPct;
        if (in.targetFights)
            clock.idleLowPct = 100.0f;
        if (clock.tries && in.now - clock.lastTryMs >= TRY_FORGET_MS)
            clock.tries = 0;

        if (in.targetFights && !clock.seen && clock.wasAt)
            clock.fighting = true;
        if (clock.fighting && clock.deaths != in.deaths)
            clock.hurt = true;
        if (clock.repeats != in.repeats && clock.wasAt)
        {
            ++clock.tries;
            clock.lastTryMs = in.now;
        }
        clock.deaths = in.deaths;
        clock.repeats = in.repeats;
        clock.seen = in.targetFights;
        if (clock.fighting && !in.targetFights)
        {
            bool const wasHurt = clock.hurt;
            clock.fighting = clock.hurt = false;
            if (wasHurt)
                clock.tries = in.objective ? clock.tries : 0;
            else if (!clock.lastTryMs || in.now - clock.lastTryMs >= TRY_GAP_MS)
                ++clock.tries;
            if (!wasHurt || !in.objective)
                clock.lastTryMs = in.now;
        }
        if (in.partyFights)
        {
            clock.waitedMs = 0;
            return Why::Nothing;
        }
        clock.wasAt = in.atTarget;

        if (limits.tries && clock.tries >= limits.tries)
            return in.objective ? Why::StartsOver : in.attackable ? Why::KeepsLeaving : Why::NotAttackable;
        if (in.objective)
            return Why::Nothing;
        if (in.atTarget && !in.busy)
            clock.waitedMs += step;
        if (limits.waitMs && clock.waitedMs >= limits.waitMs)
            return in.attackable ? Why::NoPull : Why::NotAttackable;
        return Why::Nothing;
    }

    // --- a fight that never ends -----------------------------------------------

    struct Enemy
    {
        std::uint64_t guid = 0;
        std::uint32_t health = 0;
    };

    struct FightClock
    {
        std::uint32_t target = 0;
        std::uint32_t progress = 0;
        std::uint32_t lastMs = 0;
        std::uint32_t stillMs = 0;
        std::unordered_map<std::uint64_t, std::uint32_t> lowest;  // health, of each enemy in this fight
    };

    // Is the fight with `target` (0 = no fight) stuck: `limitMs` in a row without an
    // enemy in it lower than ever before, and without `progress` (deaths, script
    // steps)? However slow the fight, one point less starts the clock again. An enemy
    // healed back up and beaten down to where it was does not.
    inline bool FightStandsStill(FightClock& clock, std::uint32_t now, std::uint32_t target, std::uint32_t progress,
                                 std::vector<Enemy> const& enemies, std::uint32_t limitMs)
    {
        if (!target || !limitMs)
        {
            clock = {};
            return false;
        }
        bool moved = clock.target != target || clock.progress != progress;
        if (clock.target != target)
            clock.lowest.clear();
        for (Enemy const& enemy : enemies)
        {
            auto const [it, added] = clock.lowest.try_emplace(enemy.guid, enemy.health);
            if (!added && enemy.health < it->second)
            {
                it->second = enemy.health;
                moved = true;
            }
        }
        clock.stillMs = moved ? 0 : clock.stillMs + std::min(now - clock.lastMs, MAX_STEP_MS);
        clock.target = target;
        clock.progress = progress;
        clock.lastMs = now;
        return clock.stillMs >= limitMs;
    }

    // --- after the stop --------------------------------------------------------

    enum class Then
    {
        Nothing,
        Remind,
        End,  // nobody is left to answer, or nobody did
    };

    // The players of the group during the pause.
    struct Players
    {
        bool here = false;
        bool mayReturn = false;    // one lost the connection and is still in the group
        std::uint32_t awayMs = 0;  // since the last one here
        bool asked = false;        // one of them asked to hold: that is an answer
    };

    // The run is looked after while it moves, and during the two pauses that end once
    // the players are gone: the one at a boss, and the one a player asked for.
    inline bool LooksAfter(bool paused, bool stoppedAtBoss, bool heldByPlayer)
    {
        return !paused || stoppedAtBoss || heldByPlayer;
    }

    // How long a paused run waits for its last player to reconnect. The pause that a
    // player asked for outlasts a crash and the way back into the game.
    inline std::uint32_t ReconnectMs(std::uint32_t graceMs, bool heldByPlayer)
    {
        constexpr std::uint32_t HELD_MS = 600000;
        return heldByPlayer ? std::max(graceMs, HELD_MS) : graceMs;
    }

    // Reminders come further and further apart: after 1, 3, 7, 15... minutes.
    inline Then WhilePaused(std::uint32_t pausedMs, std::uint32_t reminded, Players const& players,
                            std::uint32_t giveUpMs, std::uint32_t graceMs)
    {
        if (giveUpMs && pausedMs >= giveUpMs && !players.asked)
            return Then::End;
        if (!players.here)
            return players.mayReturn && players.awayMs < graceMs ? Then::Nothing : Then::End;
        if (players.asked)
            return Then::Nothing;
        std::uint64_t const nextMs = ((std::uint64_t(2) << std::min<std::uint32_t>(reminded, 20)) - 1) * 60000;
        return pausedMs >= nextMs ? Then::Remind : Then::Nothing;
    }
}

#endif
