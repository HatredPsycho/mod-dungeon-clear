/*
 * mod-dungeon-clear — DcBlockWatch.h
 *
 * Keeps the players of a run told why it stands still, and moves it on past a
 * boss it cannot reach (DungeonClear.UnreachableBossTimeout). Timing rules:
 * DcBlockNotice.h. World thread, from the status tick, never from a bot's AI.
 */

#ifndef _DC_BLOCK_WATCH_H
#define _DC_BLOCK_WATCH_H

class PlayerbotAI;

namespace DcBlockWatch
{
    // `ownerAI` owns the run. Does nothing for a group of bots alone.
    void Tick(PlayerbotAI* ownerAI);
}

#endif
