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
        if (a.ownsRun != b.ownsRun)
            return a.ownsRun;
        if (isRaid && a.mainTank != b.mainTank)
            return a.mainTank;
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

    // The runs a `dc on` for `starter` ends: one run per group on a map. Two tanks that own one (the first was dead when
    // the second started) would be ranked by gear again.
    inline std::vector<int> RunsToEnd(std::vector<Tank> const& tanks, std::uint64_t starter)
    {
        std::vector<int> out;
        for (int i = 0; i < static_cast<int>(tanks.size()); ++i)
            if (tanks[i].ownsRun && tanks[i].guid != starter)
                out.push_back(i);
        return out;
    }

    // The tank that owns the run has left the group: `heir` when that group still has a tank here to go on with it.
    enum class Left
    {
        No,
        HandOver,
        End
    };

    inline Left OwnerLeft(std::uint64_t runGroup, std::uint64_t ownerGroup, bool heir)
    {
        if (!runGroup || runGroup == ownerGroup)
            return Left::No;
        return heir ? Left::HandOver : Left::End;
    }

    // A run belongs to its instance: 0 is the way there (a loading screen, the open world), decided elsewhere.
    inline bool LeftInstance(std::uint32_t runInstance, std::uint32_t instance)
    {
        return runInstance && instance && runInstance != instance;
    }

    // The tank a run goes over to, or -1: the raid's Main Tank, when another tank owns the run. `busy` while the run
    // is paused, pulling or fighting: its owner keeps it until then, so that the bots always have a tank to follow.
    inline int HandOverTo(std::vector<Tank> const& tanks, bool isRaid, bool busy)
    {
        int const owner = Pick(tanks, isRaid);
        if (!isRaid || busy || owner < 0 || !tanks[owner].ownsRun || tanks[owner].mainTank)
            return -1;
        for (int i = 0; i < static_cast<int>(tanks.size()); ++i)
            if (tanks[i].mainTank)
                return i;
        return -1;
    }
}

#endif
