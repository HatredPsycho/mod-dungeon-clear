#ifndef MOD_DUNGEON_CLEAR_DC_ADDON_DETECT_H
#define MOD_DUNGEON_CLEAR_DC_ADDON_DETECT_H

#include <string_view>

// How a player whose addon shows the run's sentences is known, so that they do
// not get the same sentence in party chat as well. The DungeonClear addon sends
// "DC\tCMD\t..."; SquidBots Lite does not, and is known by what is below.
namespace DcAddonDetect
{
    // An addon message under one of the two prefixes of SquidBots Lite: the realm's
    // capabilities ("SQBW\tCAPS?", asked after login), the group's bots ("SQBA\tWHO?")...
    inline bool IsSquidBotsLite(std::string_view msg)
    {
        std::string_view const prefix = msg.substr(0, 5);
        return prefix == "SQBW\t" || prefix == "SQBA\t";
    }

    // `.dc status silent`, `.dc bosses silent`: what its panel asks.
    inline bool IsAddonAnswer(std::string_view param)
    {
        return param == "silent" || param == "addon";
    }
}

#endif
