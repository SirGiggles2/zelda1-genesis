#ifndef GAUNTLET_CLEAR_DROP_H
#define GAUNTLET_CLEAR_DROP_H
/* Ganon's Gauntlet room-clear small drop (user 2026-11-06): "when you clear
 * a room you can win anything small". Both profiles; no-op outside a run. */

/* gauntlet_runtime.c: 1 + seed roll once per eligible room per floor. */
unsigned char gg_clear_drop_claim(unsigned char room, unsigned char *roll);
/* Per mode-5 frame after CheckUnderworldSecrets (enemy_loop.c). */
void gg_clear_drop_tick(void);
#endif
