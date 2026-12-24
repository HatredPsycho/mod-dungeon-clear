/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _DC_PLAYER_GUILDS_H
#define _DC_PLAYER_GUILDS_H

#include <cstdint>
#include <unordered_set>
#include <utility>

class Player;

// The bots of a guild with a player in it keep what they wear: no fill and no test
// run takes them, and the shared roll leaves them alone. PlayerbotGuildMgr::IsRealGuild
// only knows the guilds a player LEADS, not the bot guilds a player joined.
//
// World thread only.
namespace DcPlayerGuilds
{
    // At least one member, online or not, is no bot of the random or addclass accounts.
    bool Has(std::uint32_t guildId);

    // `bot` is in such a guild.
    bool Keeps(Player const* bot);

    // The list read from the database, for a playerbots that does not keep one.
    class Cache
    {
    public:
        static constexpr std::uint32_t TTL_MS = 10000;

        template <typename Load>
        bool Has(std::uint32_t guildId, std::uint32_t nowMs, Load&& load)
        {
            if (!guildId)
                return false;
            if (!_loaded || nowMs - _readMs >= TTL_MS)
            {
                _guilds = std::forward<Load>(load)();
                _readMs = nowMs;
                _loaded = true;
            }
            return _guilds.count(guildId) != 0;
        }

    private:
        std::unordered_set<std::uint32_t> _guilds;
        std::uint32_t _readMs = 0;
        bool _loaded = false;
    };
}

#endif
