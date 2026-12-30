/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

// When may the long-range search call a navmesh CUT (RawResult::meshCut)? Only
// when both ends stand on their own floor and the search went all the way. Runs
// the real search on small floors built here, so it needs no map data.

#include "gtest/gtest.h"

#include "Ai/Dungeon/DungeonClear/Data/DcNavPenaltyRegistry.h"
#include "Ai/Dungeon/DungeonClear/Util/LongRangePathfinder.h"

#include "DetourNavMesh.h"
#include "DetourNavMeshBuilder.h"

#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace
{
    // A 10yd wide floor along world x, at y -400. `joined` links it to the one before.
    struct Floor { float x0, x1, z; bool joined; };

    constexpr float Y0 = -405.0f;
    constexpr float Y1 = -395.0f;
    constexpr float YMID = -400.0f;

    std::shared_ptr<dtNavMesh> Build(std::vector<Floor> const& floors)
    {
        float const bmin[3] = { Y0, 0.0f, -100.0f };  // Detour order: y, z, x
        int const n = static_cast<int>(floors.size());
        std::vector<unsigned short> verts, polys, flags(n, 0x01);
        std::vector<unsigned char> areas(n, 1);
        for (int i = 0; i < n; ++i)
        {
            Floor const& f = floors[i];
            auto const vert = [&](float y, float x)
            {
                verts.push_back(static_cast<unsigned short>(y - bmin[0]));
                verts.push_back(static_cast<unsigned short>(f.z - bmin[1]));
                verts.push_back(static_cast<unsigned short>(x - bmin[2]));
            };
            vert(Y0, f.x0);
            vert(Y0, f.x1);
            vert(Y1, f.x1);
            vert(Y1, f.x0);
            unsigned short row[12];
            std::memset(row, 0xff, sizeof(row));
            for (int k = 0; k < 4; ++k)
                row[k] = static_cast<unsigned short>(i * 4 + k);
            if (i + 1 < n && floors[i + 1].joined)
                row[6 + 1] = static_cast<unsigned short>(i + 1);
            if (i > 0 && f.joined)
                row[6 + 3] = static_cast<unsigned short>(i - 1);
            polys.insert(polys.end(), row, row + 12);
        }

        dtNavMeshCreateParams p;
        std::memset(&p, 0, sizeof(p));
        p.verts = verts.data();
        p.vertCount = n * 4;
        p.polys = polys.data();
        p.polyFlags = flags.data();
        p.polyAreas = areas.data();
        p.polyCount = n;
        p.nvp = DT_VERTS_PER_POLYGON;
        p.walkableHeight = 2.0f;
        p.walkableRadius = 0.5f;
        p.walkableClimb = 1.0f;
        p.bmin[0] = bmin[0];
        p.bmin[1] = bmin[1];
        p.bmin[2] = bmin[2];
        p.bmax[0] = Y1;
        p.bmax[1] = 200.0f;
        p.bmax[2] = 200.0f;
        p.cs = 1.0f;
        p.ch = 1.0f;
        p.buildBvTree = true;

        unsigned char* data = nullptr;
        int size = 0;
        if (!dtCreateNavMeshData(&p, &data, &size))
            return nullptr;
        std::shared_ptr<dtNavMesh> mesh(dtAllocNavMesh(), [](dtNavMesh* m) { dtFreeNavMesh(m); });
        if (dtStatusFailed(mesh->init(data, size, DT_TILE_FREE_DATA)))
            return nullptr;
        return mesh;
    }

    LongRangePathfinder::RawResult Search(std::shared_ptr<dtNavMesh> const& mesh, uint32 mapId, float sx, float sz,
                                          float tx, float tz, std::string const& wing = {})
    {
        return LongRangePathfinder::BuildCoreFromMesh(mesh.get(), mapId, sx, YMID, sz, tx, YMID, tz, wing);
    }
}

TEST(DcCutMeshSearchTest, JoinedFloorsAreNotCut)
{
    auto const mesh = Build({ { -60, 0, 110, false }, { 0, 60, 110, true }, { 60, 120, 110, true } });
    ASSERT_TRUE(mesh);
    auto const r = Search(mesh, 0, -50, 110, 110, 110);
    EXPECT_TRUE(r.corridorComplete);
    EXPECT_FALSE(r.meshCut);
}

TEST(DcCutMeshSearchTest, ASeparateFloorIsCut)
{
    auto const mesh = Build({ { -60, 0, 110, false }, { 0, 60, 110, true }, { 70, 120, 110, false } });
    ASSERT_TRUE(mesh);
    auto const r = Search(mesh, 0, -50, 110, 110, 110);
    EXPECT_FALSE(r.corridorComplete);
    EXPECT_TRUE(r.meshCut);
}

// The other wing's fence costs forty times the distance and refuses nothing.
TEST(DcCutMeshSearchTest, AWingFenceDoesNotCutTheMesh)
{
    constexpr uint32 BLACKROCK_SPIRE = 229;
    auto const mesh = Build({ { -60, -40, 110, false }, { -40, 60, 110, true }, { 60, 120, 110, true } });
    ASSERT_TRUE(mesh);
    bool fenced = false;
    for (std::string const wing : { "", "lbrs", "ubrs" })
    {
        fenced |= DcNavPenaltyRegistry::PenaltyAt(BLACKROCK_SPIRE, 50.0f, YMID, 110.0f, wing) > 1.0f;
        auto const r = Search(mesh, BLACKROCK_SPIRE, -50, 110, 110, 110, wing);
        EXPECT_TRUE(r.corridorComplete) << wing;
        EXPECT_FALSE(r.meshCut) << wing;
    }
    EXPECT_TRUE(fenced);
}

// A target in the air over another floor snaps to that floor. The search then
// answers for the wrong place, so it must not call the mesh cut.
TEST(DcCutMeshSearchTest, ATargetSnappedToAnotherFloorIsNotACut)
{
    auto const mesh = Build({ { -60, 60, 110, false }, { 70, 120, 80, false } });
    ASSERT_TRUE(mesh);
    auto const r = Search(mesh, 0, -50, 110, 100, 110);
    EXPECT_FALSE(r.corridorComplete);
    EXPECT_FALSE(r.meshCut);
    // Same floor, target standing on it: this one is cut.
    EXPECT_TRUE(Search(mesh, 0, -50, 110, 100, 80).meshCut);
}

TEST(DcCutMeshSearchTest, ATankInTheAirIsNotACut)
{
    auto const mesh = Build({ { -60, 60, 110, false }, { 70, 120, 80, false } });
    ASSERT_TRUE(mesh);
    EXPECT_FALSE(Search(mesh, 0, 100, 110, -50, 110).meshCut);
}

TEST(DcCutMeshSearchTest, ATargetOffTheMeshIsNotACut)
{
    auto const mesh = Build({ { -60, 60, 110, false } });
    ASSERT_TRUE(mesh);
    auto const r = Search(mesh, 0, -50, 110, 150, 110);
    EXPECT_FALSE(r.reachable);
    EXPECT_FALSE(r.meshCut);
}
