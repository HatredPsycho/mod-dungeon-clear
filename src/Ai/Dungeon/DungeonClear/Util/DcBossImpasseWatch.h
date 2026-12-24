/*
 * mod-dungeon-clear — DcBossImpasseWatch.h
 *
 * Pauses a run that stands at a boss or an objective without getting anywhere,
 * and tells the players why (DungeonClear.BossImpasseTries, BossImpasseSeconds).
 * It ends the run when no player is in the group, or when none answers
 * (BossImpasseGiveUpMinutes). Rules: DcBossImpasse.h.
 */

#ifndef _DC_BOSS_IMPASSE_WATCH_H
#define _DC_BOSS_IMPASSE_WATCH_H

class PlayerbotAI;
class Unit;

namespace DcBossImpasseWatch
{
    // `ownerAI` owns the run. World thread, from the status tick, never from a bot's AI.
    void Tick(PlayerbotAI* ownerAI);

    // Something died: at an objective that is progress. Any thread.
    void NoteDeath(Unit* unit);
}

#endif
