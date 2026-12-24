/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "Util/DcPlayerGuilds.h"

#include <mutex>

#include "Player.h"
#include "PlayerbotGuildMgr.h"

// mod-playerbots keeps the list itself in the builds that recruit bots into player
// guilds. A build against one without it reads the same list here.
#if __has_include("CoaPlayerGuilds.h")
#include "CoaPlayerGuilds.h"
#else
#include "DatabaseEnv.h"
#include "PlayerbotAIConfig.h"
#include "Timer.h"

namespace
{
    std::unordered_set<std::uint32_t> Load()
    {
        std::unordered_set<std::uint32_t> guilds;
        if (QueryResult result = CharacterDatabase.Query("SELECT DISTINCT gm.guildid, c.account FROM guild_member gm "
                                                         "JOIN characters c ON c.guid = gm.guid"))
            do
            {
                Field* const fields = result->Fetch();
                if (!sPlayerbotAIConfig.IsInRandomAccountList(fields[1].Get<uint32>()))
                    guilds.insert(fields[0].Get<uint32>());
            } while (result->NextRow());
        return guilds;
    }
}
#endif

bool DcPlayerGuilds::Has(std::uint32_t guildId)
{
    if (!guildId)
        return false;
    if (PlayerbotGuildMgr::instance().IsRealGuild(guildId))
        return true;
#if __has_include("CoaPlayerGuilds.h")
    return CoaPlayerGuilds::Has(guildId);
#else
    static std::mutex mutex;
    static Cache cache;
    std::lock_guard<std::mutex> const lock(mutex);
    return cache.Has(guildId, getMSTime(), Load);
#endif
}

bool DcPlayerGuilds::Keeps(Player const* bot)
{
    return bot && Has(bot->GetGuildId());
}
