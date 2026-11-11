#ifndef GAUNTLET_BOSS_H
#define GAUNTLET_BOSS_H
/* Ganon's Gauntlet late-floor boss tuning (user 2026-11-06): bosses and
 * mini bosses on floors 5-9 have more HP, hit harder and shoot more.
 * Tier = floor - 4 (1..5) in Remix only, so every hook below is the
 * identity in Original, early floors and the normal game. */

/* 0 outside a run or below floor 5, else 1 (floor 5) .. 5 (floor 9). */
unsigned char gg_boss_tier(void);
/* InitObject HP nibble -> scaled HP for a tuned boss type. */
unsigned char gg_boss_scale_hp(unsigned char type, unsigned char hp);
/* ObjTypeToDamagePoints byte (low nibble hearts, high nibble fraction)
 * -> scaled byte. Fireballs ($55/$56) use the tuning of a living boss in
 * the room. */
unsigned char gg_boss_scale_damage(unsigned char type, unsigned char points);
/* After a boss's own fireball: extra fireballs fanned around Link. */
void gg_boss_volley(unsigned int source_slot, unsigned char shot_type);
/* Per mode-5 frame after the object loop (enemy_loop.c): bonus shots. */
void gg_boss_tick(void);
#endif
