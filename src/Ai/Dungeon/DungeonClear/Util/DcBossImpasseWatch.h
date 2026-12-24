/*
 * mod-dungeon-clear — DcBossImpasseWatch.h
 *
 * Pauses a run that stands at a boss without getting anywhere, and tells the
 * players why (DungeonClear.BossImpasseTries, DungeonClear.BossImpasseSeconds).
 * Rules: DcBossImpasse.h. World thread, from the status tick, never from a
 * bot's AI.
 */

#ifndef _DC_BOSS_IMPASSE_WATCH_H
#define _DC_BOSS_IMPASSE_WATCH_H

class PlayerbotAI;

namespace DcBossImpasseWatch
{
    // `ownerAI` owns the run. Also for a group of bots alone.
    void Tick(PlayerbotAI* ownerAI);
}

#endif
