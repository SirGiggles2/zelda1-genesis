/* NES source: Z_04 UpdatePondFairy; Z_05 Link_HandleInput.
 * Drained C: existing fairy/player/combat owners. Coverage: approved Remix extension.
 * Stance: EXTEND. ALttP bank07: charge $079E46..59, spin $07A7F4,
 * PerformDash $07B281 (29 tick windup). Double tap window is a native control.
 * Transient per-owner state; g_fairy_rewards is selected-quest shared inventory. */
#include "fairy_abilities.h"
#include "../../state/player_state.h"
unsigned char g_fairy_rewards;
FairyAction *fairy_action_player(unsigned char p) { return &G_PLAYERS[p<4u ? p : 0u].fairy_action; }
unsigned char fairy_reward_for_room(unsigned char room) {
    return room==0x39u ? FAIRY_CHARGE : room==0x43u ? FAIRY_BOOTS : 0u;
}
void fairy_action_cancel(FairyAction *a) {
    FairyAction empty={0}; *a=empty;
}
void fairy_actions_reset(void) {
    unsigned char p;for(p=0;p<4;p++)fairy_action_cancel(fairy_action_player(p));
}
unsigned char fairy_action_dashing(const FairyAction *a) {return a->dash && !a->windup;}
unsigned char fairy_action_sword_out(const FairyAction *a) {
    return a->charge || a->spin || a->dash;
}
unsigned char fairy_action_charge_phase(const FairyAction *a) {
    if(a->spin || a->dash || !a->sword_held)return 0u;
    return a->charge>=48u?2u:a->charge>=6u?1u:0u;
}
unsigned char fairy_action_walk_speed(const FairyAction *a,unsigned char normal) {
    /* ALttP879d9f selects kSpeedMod[12]=20 versus normal[0]=24.
     * Scale terrain speed as well; caller retains the native fraction. */
    return a->charge && a->sword_held && !a->spin && !a->dash ?
        (unsigned char)(((unsigned short)normal*5u)/6u):normal;
}
unsigned char fairy_action_spin_angle(const FairyAction *a) {
    unsigned char base=a->dir==8u?0u:a->dir==1u?2u:a->dir==4u?4u:6u;
    return (unsigned char)((base+(a->spin>=4u && a->spin<=11u?a->spin-4u:0u))&7u);
}
static void dash_animate(FairyAction *a);
static unsigned char cardinal(unsigned char d) {return d==1 || d==2 || d==4 || d==8;}
void fairy_action_tick(FairyAction *a,unsigned char rewards,unsigned char sword,
    unsigned char idle,unsigned char direction,unsigned char facing) {
    /* Every call is one admitted gameplay tick; never a movement substep. */
    /* ALttP has 12 poses; user requests a slower readable sweep. */
    static const unsigned char spin_delays[12]={4,4,4,4,4,4,4,4,4,4,4,4};
    unsigned char edge=(unsigned char)(cardinal(direction) && direction!=a->previous_dir);
    a->previous_dir=direction;
    if(a->ready_flash)--a->ready_flash;
    if(a->tap_timer)--a->tap_timer;
    if(!idle){fairy_action_cancel(a);a->previous_dir=direction;a->sword_held=sword;return;}
    if(a->spin) {
        if(a->spin_timer)--a->spin_timer;
        if(!a->spin_timer) {
            if(a->spin==12){a->spin=0;a->charge=0;}
            else {++a->spin;a->spin_timer=spin_delays[a->spin-1];
                /* Rendering derives eight octants from the latched heading. */}
        }
    } else if(a->dash) {
        if(direction!=a->dir || sword){a->dash=0;a->windup=0;}
        else {if(a->windup)--a->windup;dash_animate(a);}
    } else if((rewards&FAIRY_BOOTS) && edge && !sword) {
        if(a->tap_timer && a->tap_dir==direction) {
            a->dash_anim=a->dash_anim_tick=0;
            a->dash=1;a->windup=29;a->dir=direction;a->tap_timer=0;a->charge=0;
        } else {a->tap_dir=direction;a->tap_timer=12;}
    }
    if(!a->spin && !a->dash && (rewards&FAIRY_CHARGE)) {
        if(sword) {if(!a->sword_held || !a->dir)a->dir=facing;
            if(a->sword_held && a->charge<48) {
                if(++a->charge==48u)a->ready_flash=6u;
            }
            if(a->charge)++a->charge_clock;}
        else {
            if(a->charge>=48){a->spin=1;a->spin_timer=spin_delays[0];}
            a->charge=0;
        }
    }
    a->sword_held=sword;
    if(!a->charge)a->charge_clock=a->ready_flash=0u;
}

/* ALttP87e88f countdown bands and first unarmed walk-pose delay in each
 * band. Map its multi-pose walk cycle onto this port's two resident poses. */
unsigned char fairy_action_dash_frame(const FairyAction *a) {return a->dash_anim;}
static void dash_animate(FairyAction *a) {
    static const unsigned char bands[7]={48,36,24,16,12,8,4};
    static const unsigned char delay[7]={3,2,2,1,1,0,0};
    unsigned char t=6;
    while(t && a->windup>=bands[t])--t;
    if(++a->dash_anim_tick>=delay[t]) {a->dash_anim_tick=0;a->dash_anim^=1u;}
}
void fairy_demo_begin(FairyAction *a,unsigned char reward) {
    fairy_action_cancel(a);a->demo=reward;
}
unsigned char fairy_demo_input(FairyAction *a) {
    unsigned char t=a->demo_tick++;
    if(a->demo==FAIRY_CHARGE) {
        if(t<90u)return 128u;
        if(t<150u)return 0u;
    } else if(a->demo==FAIRY_BOOTS) {
        /* Face south, away from pond; six admitted dash updates at most. */
        if(t==0u || (t>=2u && t<37u))return 4u;
        if(t<46u)return 0u;
    }
    fairy_action_cancel(a);return 0u;
}
