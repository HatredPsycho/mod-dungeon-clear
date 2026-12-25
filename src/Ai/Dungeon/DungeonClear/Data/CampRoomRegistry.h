/*
 * mod-dungeon-clear — CampRoomRegistry.h
 *
 * Rooms that are never fought in from the inside: every pack of one is taken to a
 * camp outside, planned or not, and its fight stays there (DungeonClear.PullCampRooms).
 * For a hall so full that a tank going from one caster to the next wakes a new pack
 * every few steps, up to the boss.
 * Pure (no core types), unit tested in t/TestCampRoom.cpp.
 */

#ifndef _DC_CAMP_ROOM_REGISTRY_H
#define _DC_CAMP_ROOM_REGISTRY_H

#include <cstdint>

struct CampRoom
{
    std::uint32_t mapId;
    float minX, maxX, minY, maxY, minZ, maxZ;
};

class CampRoomRegistry
{
public:
    // Does a mob whose spawn point is here belong to such a room?
    static constexpr bool Holds(std::uint32_t mapId, float x, float y, float z)
    {
        for (CampRoom const& r : kRooms)
            if (r.mapId == mapId && x >= r.minX && x <= r.maxX && y >= r.minY && y <= r.maxY &&
                z >= r.minZ && z <= r.maxZ)
                return true;
        return false;
    }

private:
    static constexpr CampRoom kRooms[] = {
        // Scholomance, the Blood Steward of Kirtonos' hall at the foot of the first
        // stairs: some forty spawns, x 161 to 243, y -19 to 60, all at z 115 to 116.
        // The landing above is at z 128, the next room (y 75 on) at z 110, the
        // floors below at z 105 and under.
        // Heroic: the tank walked in with no pull planned, went 40 yards from caster
        // to caster, and 25 to 34 enemies came.
        { 289, 150.0f, 255.0f, -30.0f, 66.0f, 112.0f, 119.0f },
    };
};

#endif
