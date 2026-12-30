/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _PLAYERBOT_DCRUNSTEPS_H
#define _PLAYERBOT_DCRUNSTEPS_H

#include <cstdint>
#include <unordered_set>

// How far a run is, for the run logs: the steps of its boss list, bosses and
// objectives alike, each one once. The lines of the timeline are not steps: the
// server has a number for some objectives (the Tomb of the Seven), so one of those
// writes two lines, and an event outside the list writes one as well.
// Pure (no core objects), unit tested in t/TestDcRunSteps.cpp.
class DcRunSteps
{
public:
    // A step already done when it joins the list belongs to the total, not to the run.
    void Learn(std::uint32_t entry, bool alreadyDone = false)
    {
        if (_known.insert(entry).second && alreadyDone)
            _before.insert(entry);
    }

    // What is done stays done, even once the instance no longer says so.
    void Done(std::uint32_t entry)
    {
        if (_known.count(entry) && !_before.count(entry))
            _done.insert(entry);
    }

    bool Knows(std::uint32_t entry) const { return _known.count(entry) != 0; }
    std::uint32_t Count() const { return static_cast<std::uint32_t>(_done.size()); }
    std::uint32_t Total() const { return static_cast<std::uint32_t>(_known.size()); }

private:
    std::unordered_set<std::uint32_t> _known;
    std::unordered_set<std::uint32_t> _before;
    std::unordered_set<std::uint32_t> _done;
};

#endif  // _PLAYERBOT_DCRUNSTEPS_H
