#ifndef FAIRY_ABILITIES_H
#define FAIRY_ABILITIES_H
enum { FAIRY_CHARGE=1, FAIRY_BOOTS=2 };
#include "../../state/player_records.h"
extern unsigned char g_fairy_rewards;
/* Clockwise octant from north, using the latched starting direction. */
unsigned char fairy_action_spin_angle(const FairyAction *a);
FairyAction *fairy_action_player(unsigned char player);
unsigned char fairy_reward_for_room(unsigned char room);
void fairy_action_cancel(FairyAction *a);
void fairy_actions_reset(void);
void fairy_action_tick(FairyAction *a,unsigned char rewards,unsigned char sword,
    unsigned char idle,unsigned char direction,unsigned char facing);
unsigned char fairy_action_dashing(const FairyAction *a);
unsigned char fairy_action_sword_out(const FairyAction *a);
/* Presentation phase:0 silent,1 building,2 ready. No extra action clock. */
unsigned char fairy_action_charge_phase(const FairyAction *a);
unsigned char fairy_action_walk_speed(const FairyAction *a,unsigned char normal);
unsigned char fairy_action_dash_frame(const FairyAction *a);
void fairy_demo_begin(FairyAction *a,unsigned char reward);
unsigned char fairy_demo_input(FairyAction *a);
#endif
