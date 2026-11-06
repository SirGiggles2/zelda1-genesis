#ifndef MAUSOLEUM_BOSS_H
#define MAUSOLEUM_BOSS_H
/* Slots are ordinary enemy slots1..11. Positions use normal16px foot anchors. */
enum { MB_NONE, MB_MAIN, MB_CHILD, MB_DESCENDANT, MB_AIR, MB_DORMANT, MB_AWAKE };
enum { MB_WALK, MB_WINDUP, MB_BRACE, MB_COMPRESS, MB_BURST, MB_SEPARATE,
       MB_HOLD, MB_RELEASE, MB_RECOVER, MB_REST };
/* MBR_LIGHT runs between OPEN and READY; appended so probe-visible values of
 * earlier phases stay stable (every >= MBR_OPEN test still means "opened"). */
enum { MBR_NONE, MBR_EXPLODE, MBR_THROW, MBR_OPEN, MBR_READY, MBR_PULL, MBR_TAKEN, MBR_LIGHT };
unsigned char mausoleum_boss_reward_phase(void);
/* Elapsed ticks of MBR_LIGHT (see mausoleum_reveal.h); 0 outside it. */
unsigned short mausoleum_boss_reveal_tick(void);
/* Remaining ticks in the current reward phase; opening() is elapsed0..32. */
unsigned char mausoleum_boss_reward_timer(void);
unsigned char mausoleum_boss_reward_x(void);
unsigned char mausoleum_boss_reward_y(void);
unsigned char mausoleum_boss_reward_owner(void);
unsigned char mausoleum_boss_opening(void);
unsigned char mausoleum_boss_sword_visible(void);
void mausoleum_boss_enter(unsigned char enabled);
void mausoleum_boss_reset(void);
void mausoleum_boss_tick(void);
unsigned char mausoleum_boss_recorder(void);
unsigned char mausoleum_boss_spin(void);
unsigned char mausoleum_boss_role(unsigned int slot);
unsigned char mausoleum_boss_pose(unsigned int slot);
unsigned char mausoleum_boss_pose_tick(unsigned int slot);
unsigned char mausoleum_boss_scale(unsigned int slot);
unsigned char mausoleum_boss_intercept_update(unsigned int slot);
unsigned char mausoleum_boss_damage(unsigned int slot,unsigned int damage);
/* Confirmed body overlap hook; returns1 when dormant contact consumed without harm. */
unsigned char mausoleum_boss_contact(unsigned int slot);
unsigned short mausoleum_boss_hp(void);
unsigned short mausoleum_boss_max_hp(void);
unsigned char mausoleum_boss_active(void);
unsigned char mausoleum_boss_complete(void);
#endif
