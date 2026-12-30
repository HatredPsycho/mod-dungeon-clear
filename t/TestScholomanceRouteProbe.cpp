/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

// Navmesh probe for Scholomance (map 289): does the mesh itself connect
// Kirtonos's porch and Jandice's room to the rest of the dungeon?
//
// The long-range route gives up around there. Two causes look the same in a log:
// the mesh is cut (findPath returns a partial corridor and the tank ends up on
// its last poly), or the mesh is whole and the line-of-sight screen refuses the
// corridor. This runs the search alone, with no line of sight, so it tells them
// apart: an incomplete corridor below is a cut mesh.
//
// Prints only. Reads the FULL mmaps dir from env DC_PROBE_MMAPS and GTEST_SKIPs
// when unset, same contract as the other route probes.

#include "gtest/gtest.h"
#include "NavHarness.h"

#include "DetourNavMesh.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

namespace
{
    constexpr uint32_t SCHOLOMANCE = 289;

    struct Pt { float x, y, z; char const* name; };

    // Where the tank stood in the stalled runs, then the bosses around.
    std::vector<Pt> const PLACES = {
        { 325.1f,   93.6f, 101.6f, "brazier" },
        { 310.2f,   70.3f, 104.1f, "porch, south-west" },
        { 319.1f,   70.9f,  98.3f, "porch, south" },
        { 326.4f,   93.3f,  87.7f, "under the porch" },
        { 338.3f,  112.9f,  77.1f, "lower hall" },
        { 321.1f,  128.7f, 100.6f, "north stairs" },
        { 278.1f,  176.6f, 117.3f, "upper room" },
        { 268.2f,   73.6f,  95.9f, "Jandice" },
        { 266.0f,    0.9f,  75.4f, "Illucia" },
        { 103.3f,   -1.7f,  75.4f, "Ravenian" },
        { 86.7f,    -2.0f,  85.5f, "Malicia" },
    };
}

TEST(ScholomanceRouteProbe, PrintsTheConnections)
{
    char const* dir = std::getenv("DC_PROBE_MMAPS");
    std::shared_ptr<dtNavMesh> mesh = dir && *dir ? DcNavHarness::LoadMap(dir, SCHOLOMANCE) : nullptr;
    if (!mesh)
        GTEST_SKIP() << "set DC_PROBE_MMAPS to a data dir holding mmaps/289*";

    for (Pt const& a : PLACES)
    {
        for (Pt const& b : PLACES)
        {
            if (&a == &b)
                continue;
            DcNavHarness::RouteResult const r =
                DcNavHarness::Route(mesh.get(), SCHOLOMANCE, a.x, a.y, a.z, b.x, b.y, b.z);
            G3D::Vector3 const end = r.points.empty() ? G3D::Vector3(a.x, a.y, a.z) : r.points.back();
            std::printf("%-18s -> %-18s %s pts=%u len=%.0f maxStepZ=%.1f end=(%.1f,%.1f,%.1f) %s\n",
                        a.name, b.name, r.corridorComplete ? "COMPLETE" : r.meshCut ? "cut     " : "PARTIAL ", r.pointCount,
                        r.routeLength2d, r.maxStepZ, end.x, end.y, end.z, r.failureReason.c_str());
        }
    }
}
