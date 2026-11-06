#ifndef GAUNTLET_LAYOUT_H
#define GAUNTLET_LAYOUT_H
#include "gauntlet_types.h"
/* Port bits / dir indexes follow door_state.h: E=0 W=1 S=2 N=3. */
#define GG_PORT(dir) ((unsigned char)(1u << (dir)))
unsigned char gg_cell_step(unsigned char cell, unsigned char dir);
/* Bounded constructive floor topology: a spanning tree grown from a start
 * cell on the bottom row, `rooms` cells in total including the boss room
 * (deepest grown cell) and its exit leaf (north of the boss when
 * exit_north), plus loop edges that never touch start/boss/exit.
 * Deterministic for (seed, rooms, exit_north); at most 64 attempts, then a
 * fixed serpentine fallback that is always valid. Never hangs. */
void gg_layout_generate(uint32_t seed, unsigned char rooms,
                        unsigned char exit_north, GgLayout *out);
/* Reciprocal ports, connectivity from start, single exit leaf. */
unsigned char gg_layout_valid(const GgLayout *layout);
#endif
