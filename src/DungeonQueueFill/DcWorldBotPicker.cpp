/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "DungeonQueueFill/DcWorldBotPicker.h"

#include "TestRun/DcTestComp.h"

#include <limits>

namespace DcWorldBotPicker
{
    namespace
    {
        // The seed's tie-break: a mix of the seed and the guid, so equal
        // candidates are not always taken in guid order (the same bot of a
        // guild for every fill) while one fill stays reproducible.
        std::uint32_t TieKey(std::uint32_t seed, std::uint64_t guid)
        {
            std::uint32_t z = seed ^ static_cast<std::uint32_t>(guid) ^ static_cast<std::uint32_t>(guid >> 32);
            z += 0x9e3779b9u;
            z = (z ^ (z >> 16)) * 0x21f0aaadu;
            z = (z ^ (z >> 15)) * 0x735a2d97u;
            return z ^ (z >> 15);
        }

        std::uint32_t LevelGap(std::uint32_t a, std::uint32_t b)
        {
            return a > b ? a - b : b - a;
        }
    }

    Mode ModeFrom(std::uint32_t value)
    {
        switch (value)
        {
            case 1: return Mode::Guild;
            case 2: return Mode::Any;
            default: return Mode::Off;
        }
    }

    char const* RejectName(Reject r)
    {
        switch (r)
        {
            case Reject::None:     return "ok";
            case Reject::Faction:  return "faction";
            case Reject::Guild:    return "guild";
            case Reject::Level:    return "level";
            case Reject::Group:    return "group";
            case Reject::Instance: return "instance";
            case Reject::Combat:   return "combat";
            case Reject::Dead:     return "dead";
            case Reject::Queued:   return "queued";
            case Reject::Master:   return "master";
            case Reject::Busy:     return "busy";
            case Reject::Cooldown: return "cooldown";
            case Reject::Held:     return "held";
            case Reject::Arena:    return "arena team";
            case Reject::Role:     return "role";
        }
        return "?";
    }

    int Tier(Candidate const& c, Want const& want)
    {
        if (c.guildId != 0 && c.guildId == want.playerGuildId)
            return 0;
        if (c.guildId != 0 && c.guildId == want.preferGuildId)
            return 1;
        return 2;
    }

    Reject Check(Candidate const& c, Want const& want)
    {
        if (!c.sameFaction)
            return Reject::Faction;
        if (want.mode == Mode::Guild && Tier(c, want) > 1)
            return Reject::Guild;
        if (c.level < want.minLevel || c.level > want.maxLevel)
            return Reject::Level;
        if (c.inGroup)
            return Reject::Group;
        if (c.inInstance)
            return Reject::Instance;
        if (c.inCombat)
            return Reject::Combat;
        if (c.dead)
            return Reject::Dead;
        if (c.queued)
            return Reject::Queued;
        if (c.hasHumanMaster)
            return Reject::Master;
        if (c.busy)
            return Reject::Busy;
        if (c.coolingDown)
            return Reject::Cooldown;
        if (c.held)
            return Reject::Held;
        if (c.keptForArena && !want.lastResort)
            return Reject::Arena;
        return Reject::None;
    }

    bool PlaysRole(Candidate const& c, std::uint8_t slotRole)
    {
        if ((c.roleMask & slotRole) == 0)
            return false;
        if (slotRole == kRoleTank && DcTestComp::NoTankClass(c.classId))
            return false;
        return true;
    }

    std::vector<int> PickForSlots(std::vector<std::uint8_t> const& slotRoles,
                                  std::vector<Candidate> const& candidates, Want const& want,
                                  std::uint32_t seed)
    {
        std::vector<int> picks(slotRoles.size(), -1);
        if (want.mode == Mode::Off)
            return picks;

        std::vector<bool> eligible(candidates.size(), false);
        for (std::size_t i = 0; i < candidates.size(); ++i)
            eligible[i] = Check(candidates[i], want) == Reject::None;

        std::vector<bool> taken(candidates.size(), false);
        for (std::size_t s = 0; s < slotRoles.size(); ++s)
        {
            int best = -1;
            int bestTier = std::numeric_limits<int>::max();
            std::uint32_t bestGap = std::numeric_limits<std::uint32_t>::max();
            std::uint32_t bestKey = 0;
            for (std::size_t i = 0; i < candidates.size(); ++i)
            {
                Candidate const& c = candidates[i];
                if (!eligible[i] || taken[i] || !PlaysRole(c, slotRoles[s]))
                    continue;
                int const tier = Tier(c, want);
                std::uint32_t const gap = LevelGap(c.level, want.playerLevel);
                std::uint32_t const key = TieKey(seed, c.guid);
                bool const better = tier != bestTier ? tier < bestTier
                                  : gap != bestGap   ? gap < bestGap
                                                     : key < bestKey;
                if (best < 0 || better)
                {
                    best = static_cast<int>(i);
                    bestTier = tier;
                    bestGap = gap;
                    bestKey = key;
                }
            }
            if (best >= 0)
            {
                picks[s] = best;
                taken[static_cast<std::size_t>(best)] = true;
            }
        }
        return picks;
    }

    std::string JoinNotice(std::string const& botName, bool fromPlayerGuild, std::string const& guildName)
    {
        std::string from;
        if (fromPlayerGuild)
            from = " from your guild";
        else if (!guildName.empty())
            from = " from <" + guildName + ">";
        return botName + from + " joins your group with their own level and gear.";
    }
}
