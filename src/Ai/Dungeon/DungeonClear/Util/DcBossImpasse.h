/*
 * mod-dungeon-clear — DcBossImpasse.h
 *
 * When a run that stands at a boss without getting anywhere has to say so and
 * stop. The other stalls are declared by the rung that failed; this one is for
 * the silent case, where each rung waits for another one. Pure (no core types),
 * unit tested in t/TestDcBossImpasse.cpp; DcBossImpasseWatch feeds it.
 */

#ifndef _DC_BOSS_IMPASSE_H
#define _DC_BOSS_IMPASSE_H

#include <algorithm>
#include <cstdint>

namespace DcBossImpasse
{
    // Two fights closer than this are one try: a boss that leaves combat may be
    // tagged again at once.
    inline constexpr std::uint32_t TRY_GAP_MS = 5000;
    // Longer without a sample than this, only this much is counted.
    inline constexpr std::uint32_t MAX_STEP_MS = 2000;

    struct Limits
    {
        std::uint32_t tries = 0;   // fights with him that never hurt him; 0 = no limit
        std::uint32_t waitMs = 0;  // time at him without a fight; 0 = no limit
    };

    struct Sample
    {
        std::uint32_t now = 0;
        std::uint32_t boss = 0;      // the boss the run is after; 0 = none, or the player is in charge
        std::uint32_t eventSeq = 0;  // DcRunState::eventProgressSeq
        bool atBoss = false;         // the tank is where the boss is pulled from
        bool busy = false;           // rest, loot, resurrection, a pull under way...: the wait has a reason
        bool partyFights = false;
        bool bossFights = false;
        bool attackable = true;
        float bossHealthPct = 100.0f;
    };

    struct Clock
    {
        std::uint32_t boss = 0;
        std::uint32_t eventSeq = 0;
        std::uint32_t lastMs = 0;
        std::uint32_t waitedMs = 0;
        std::uint32_t tries = 0;
        std::uint32_t lastTryMs = 0;
        float healthPct = 100.0f;
        bool fighting = false;
        bool hurt = false;  // the fight in hand took health off him
    };

    enum class Why
    {
        Nothing,
        NotAttackable,  // something still protects or hides him
        KeepsLeaving,   // every fight ended before he lost any health
        NoPull,         // he can be attacked, and nobody does
    };

    inline Why Observe(Clock& clock, Sample const& in, Limits const& limits)
    {
        bool const same = in.boss && clock.boss == in.boss;
        bool const hurt = in.bossHealthPct < (same ? clock.healthPct : 100.0f);
        if (!same || clock.eventSeq != in.eventSeq || hurt)
        {
            bool const hurtBefore = same && clock.hurt;
            clock = Clock{};
            clock.boss = in.boss;
            clock.eventSeq = in.eventSeq;
            clock.lastMs = in.now;
            clock.healthPct = in.bossHealthPct;
            clock.fighting = in.boss && in.bossFights;
            clock.hurt = clock.fighting && (hurt || hurtBefore);
            return Why::Nothing;
        }
        std::uint32_t const step = std::min(in.now - clock.lastMs, MAX_STEP_MS);
        clock.lastMs = in.now;
        clock.healthPct = in.bossHealthPct;

        if (in.partyFights)
        {
            clock.waitedMs = 0;
            if (in.bossFights)
                clock.fighting = true;
        }
        if (clock.fighting && !in.bossFights)
        {
            bool const wasHurt = clock.hurt;
            clock.fighting = clock.hurt = false;
            if (wasHurt)
                clock.tries = 0;
            else if (!clock.lastTryMs || in.now - clock.lastTryMs >= TRY_GAP_MS)
                ++clock.tries;
            clock.lastTryMs = in.now;
        }
        if (in.partyFights)
            return Why::Nothing;

        if (limits.tries && clock.tries >= limits.tries)
            return in.attackable ? Why::KeepsLeaving : Why::NotAttackable;
        if (in.atBoss && !in.busy)
            clock.waitedMs += step;
        if (limits.waitMs && clock.waitedMs >= limits.waitMs)
            return in.attackable ? Why::NoPull : Why::NotAttackable;
        return Why::Nothing;
    }
}

#endif
