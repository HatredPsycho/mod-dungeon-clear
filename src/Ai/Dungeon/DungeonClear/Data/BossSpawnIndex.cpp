/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "BossSpawnIndex.h"

#include <algorithm>

#include "CreatureData.h"
#include "CreatureSpawnEntry.h"
#include "DBCStores.h"
#include "DBCStructure.h"
#include "ObjectMgr.h"
#include "Ai/Dungeon/DungeonClear/Util/DcBossDone.h"

std::unordered_map<uint64, std::vector<DungeonBossInfo>> BossSpawnIndex::_store;
std::unordered_map<uint64, std::vector<ObjectGuid::LowType>> BossSpawnIndex::_spawnIds;
std::unordered_map<uint64, uint32> BossSpawnIndex::_sharedNumbers;
std::once_flag BossSpawnIndex::_once;

std::vector<DungeonBossInfo> const& BossSpawnIndex::Get(uint32 mapId, Difficulty difficulty)
{
    EnsureBuilt();
    static std::vector<DungeonBossInfo> const empty;
    auto it = _store.find(MakeKey(mapId, difficulty));
    if (it == _store.end())
        return empty;
    return it->second;
}

std::vector<ObjectGuid::LowType> const& BossSpawnIndex::SpawnIds(uint32 mapId, uint32 entry)
{
    EnsureBuilt();
    static std::vector<ObjectGuid::LowType> const empty;
    auto it = _spawnIds.find((static_cast<uint64>(mapId) << 32) | entry);
    if (it == _spawnIds.end())
        return empty;
    return it->second;
}

uint32 BossSpawnIndex::SharedNumbers(uint32 mapId, Difficulty difficulty)
{
    EnsureBuilt();
    auto const it = _sharedNumbers.find(MakeKey(mapId, difficulty));
    return it == _sharedNumbers.end() ? 0u : it->second;
}

void BossSpawnIndex::EnsureBuilt()
{
    std::call_once(_once, &BossSpawnIndex::Build);
}

void BossSpawnIndex::Build()
{
    // 1. Build creditEntry -> encounter list, keyed by (mapId, difficulty).
    //    Only kill-creature encounters are usable here.
    struct EncounterRow
    {
        uint32 mapId;
        Difficulty difficulty;
        uint32 encounterIndex;
        std::string name;
        uint32 creditEntry;
    };

    std::unordered_multimap<uint32, EncounterRow> byCreditEntry;

    for (uint32 i = 0; i < sDungeonEncounterStore.GetNumRows(); ++i)
    {
        DungeonEncounterEntry const* dbc = sDungeonEncounterStore.LookupEntry(i);
        if (!dbc)
            continue;

        DungeonEncounterList const* list =
            sObjectMgr->GetDungeonEncounterList(dbc->mapId, Difficulty(dbc->difficulty));
        if (!list)
            continue;

        for (DungeonEncounter const* enc : *list)
        {
            if (!enc || enc->dbcEntry != dbc)
                continue;
            if (enc->creditType != ENCOUNTER_CREDIT_KILL_CREATURE)
                continue;

            EncounterRow row;
            row.mapId = dbc->mapId;
            row.difficulty = Difficulty(dbc->difficulty);
            row.encounterIndex = dbc->encounterIndex;
            row.name = dbc->encounterName[0] ? dbc->encounterName[0] : "";
            row.creditEntry = enc->creditEntry;
            byCreditEntry.emplace(row.creditEntry, std::move(row));
        }
    }

    if (byCreditEntry.empty())
        return;

    std::unordered_map<uint64, std::vector<std::pair<uint32, uint32>>> numbers;
    for (auto const& [entry, row] : byCreditEntry)
        numbers[MakeKey(row.mapId, row.difficulty)].emplace_back(row.encounterIndex, entry);
    for (auto const& [key, encounters] : numbers)
        if (uint32 const shared = DcBossDone::SharedNumbers(encounters))
            _sharedNumbers[key] = shared;

    // 2. Walk every creature spawn once. For each spawn whose entry matches a
    //    boss credit entry on its mapId, record it.
    CreatureDataContainer const& spawns = sObjectMgr->GetAllCreatureData();
    for (auto const& kv : spawns)
    {
        CreatureData const& data = kv.second;
        uint32 const entry = DungeonClear::SpawnEntry(data);
        if (!entry)
            continue;

        auto range = byCreditEntry.equal_range(entry);
        bool spawnIdKept = false;
        for (auto it = range.first; it != range.second; ++it)
        {
            EncounterRow const& row = it->second;
            if (row.mapId != data.mapid)
                continue;

            // Once per spawn, whatever its difficulty mask: one row per
            // difficulty matches the same spawn.
            if (!spawnIdKept)
            {
                _spawnIds[(static_cast<uint64>(data.mapid) << 32) | entry].push_back(kv.first);
                spawnIdKept = true;
            }

            // A spawn belongs to a difficulty bucket only when its spawnMask
            // bit says it exists there. Most 5-man spawns are mask 3 (both);
            // a heroic-only placement (Shattered Halls' Porung, mask 2) must
            // not leak coords into the normal bucket, nor a normal-only spawn
            // into heroic. Mask 0 is treated as "no filter" (defensive — some
            // custom rows leave it unset).
            if (data.spawnMask && !(data.spawnMask & (1u << row.difficulty)))
                continue;

            DungeonBossInfo info;
            info.entry = entry;
            info.encounterIndex = row.encounterIndex;
            info.name = row.name;
            info.mapId = row.mapId;
            info.x = data.posX;
            info.y = data.posY;
            info.z = data.posZ;
            _store[MakeKey(row.mapId, row.difficulty)].push_back(info);
        }
    }

    // 3. One row per boss, in encounter order. There is usually only one spawn;
    //    of several, the first is kept.
    for (auto& [key, rows] : _store)
    {
        auto const it = _sharedNumbers.find(key);
        DcBossDone::KeepOneRowPerBoss(rows, it == _sharedNumbers.end() ? 0u : it->second);
    }
}
