/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_DCLEADERELECTION_H
#define _PLAYERBOT_DCLEADERELECTION_H

#include <cstdint>
#include <vector>

// Which tank bot leads the clear, out of the living ones of the group on this map. Pure, so that the election can be
// tested: DcLeaderSignal::FindLeaderTank gathers the candidates and explains the rules.
namespace DcLeaderElection
{
    struct Tank
    {
        std::uint64_t guid = 0;
        bool ownsRun = false;         // its `dc on` started the run
        bool mainTank = false;        // the raid's Main Tank flag (raids only)
        std::uint32_t gearScore = 0;  // of the gear it wears now (raids only)
    };

    inline bool Better(Tank const& a, Tank const& b, bool isRaid)
    {
        if (isRaid && a.mainTank != b.mainTank)
            return a.mainTank;
        if (!isRaid && a.ownsRun != b.ownsRun)
            return a.ownsRun;
        if (isRaid && a.gearScore != b.gearScore)
            return a.gearScore > b.gearScore;
        return a.guid < b.guid;
    }

    // Its index, or -1 without a candidate. Every member must find the same one: the order of `tanks` does not count.
    inline int Pick(std::vector<Tank> const& tanks, bool isRaid)
    {
        int best = -1;
        for (int i = 0; i < static_cast<int>(tanks.size()); ++i)
            if (best < 0 || Better(tanks[i], tanks[best], isRaid))
                best = i;
        return best;
    }
}

#endif
