/* T-260 workbook recipe effects, using the existing weapon owners.
 * NES source: Z_01 WieldCandle/WieldBomb, Z_07 UpdateFire/MoveShot.
 * Drained C: boomerang.c, arrow.c, bomb.c, candle_fire.c, collision_dispatch.c.
 * Coverage: PARTIAL (new Remix combinations). Stance: EXTEND.
 * No additional object pool, save bytes, legacy RAM mirror or heap allocation. */
#include "combo_effects.h"
#include "boomerang.h"
#include "arrow.h"
#include "bomb.h"
#include "candle_fire.h"
#include "../../state/weapon_state.h"
#include "../../state/player_state.h"
#include "../../state/input_state.h"
#include "../../state/combat_state.h"
#include "../../state/enemy_state.h"
#include "../combat/combat_runtime.h"
#include "../combat/collision_dispatch.h"
#include "../combat/link_collision_dispatch.h"
#include "../world/object_dispatch.h"

#define CR COMBO_RAM
void combo_arrow_spawn_prepaid(void); /* arrow.c, same lifecycle without payment */
void combo_boom_spawn_prepaid(unsigned char player);

static unsigned char boom_recipe(unsigned char k)
{ return (unsigned char)((k>=COMBO_BOOM_BOMB&&k<=COMBO_BOOM_PIERCE)||k==COMBO_FLYING_BOMB||k==COMBO_REMOTE_BOOM); }
static unsigned char arrow_recipe(unsigned char k)
{ return (unsigned char)((k>=COMBO_FREEZE_ARROW&&k<=COMBO_PIERCE_ARROW)||k==COMBO_REMOTE_ARROW); }
static unsigned char reserve_boom(unsigned char k)
{ return (unsigned char)(k==COMBO_BOOM_BOMB||k==COMBO_BOOM_FIRE||k==COMBO_FLYING_BOMB); }
static unsigned char free_effect(void)
{
 unsigned char s;
 for(s=16u;s<=17u;s++)if(!g_shared_effect[s-16u].state&&!roomrom_bomb_slot_reserved(s))return s;
 return 0u;
}
combo_result_t combo_effect_check(unsigned char p,combo_kind_t kind)
{
 if(p>=4u||combo_remote_active(p))return COMBO_BUSY;
 if(boom_recipe(kind)) {
  if(roomrom_boomerang_active())return COMBO_BUSY;
  if(reserve_boom(kind)&&(CR->blast_slot[p]||!free_effect()))return COMBO_BUSY;
 } else if(arrow_recipe(kind)) {
  if(F_ram_00AC_O(18u))return COMBO_BUSY; /* arrow and rod share this slot */
  if(kind==COMBO_FIRE_ARROW&&(CR->blast_slot[p]||!free_effect()))return COMBO_BUSY;
 } else {
  if(!free_effect())return COMBO_BUSY;
  if(kind>=COMBO_FREEZE_FIRE&&kind<=COMBO_MAGIC_FIRE &&
     F_ram_065B_N==1u&&roomrom_candle_fire_used_this_room())return COMBO_BUSY;
 }
 return COMBO_OK;
}
static void fire_at(unsigned char slot,unsigned char p,unsigned char x,unsigned char y,unsigned char kind)
{
 shared_effect_set_state(slot,0x22u);
 shared_effect_set_timer(slot,0x3Fu);
 F_ram_0070_O2(slot)=x;F_ram_0084_O2(slot)=y;
 F_ram_0098_X(slot)=0u;F_ram_03D0_X(slot)=4u;F_ram_03E4_X(slot)=0u;
 CR->effect_kind[slot-16u]=kind;CR->effect_owner[slot-16u]=p;
 F_ram_0603_N|=4u;
}
static void impact_fire(unsigned char p,unsigned char x,unsigned char y,unsigned char expected)
{
 unsigned char s=CR->blast_slot[p];
 if(s<16u||s>17u||s!=expected||g_shared_effect[s-16u].state)return;
 CR->blast_slot[p]=0u;
 fire_at(s,p,x,y,COMBO_FIRE_ARROW);
}
static unsigned short remote_arrow_lifetime(void)
{
 /* Ordinary cardinal arrows advance3 pixels/update. The room-bound
  * tests in object_dispatch.c shift left/right by+11/-12 and top/bottom
  * by+15 then-33 (net-18). One blocked update plus3 spark updates ends it.
  * Use this cast's actual starting pose, facing and active room bounds. */
 const unsigned char d=F_ram_0098_O(18u);
 signed short distance;
 unsigned short normal;
 if(d&1u)distance=(signed short)F_NES_BOUND_RIGHT_R+12-F_ram_0070_O(18u);
 else if(d&2u)distance=(signed short)F_ram_0070_O(18u)-((signed short)F_NES_BOUND_LEFT_R-12);
 else if(d&4u)distance=(signed short)F_NES_BOUND_BOTTOM_R+18-F_ram_0084_O(18u);
 else distance=(signed short)F_ram_0084_O(18u)-((signed short)F_NES_BOUND_TOP_R-16);
 normal=(unsigned short)((distance>0?(distance+2)/3:0)+4);
 return (unsigned short)((normal*3u+1u)/2u);
}
unsigned char combo_effect_spawn(unsigned char p,combo_kind_t kind)
{
 unsigned char s=0u;
 if(combo_effect_check(p,kind)!=COMBO_OK)return 0u;
 if(boom_recipe(kind)) {
  if(reserve_boom(kind)&&!roomrom_bomb_reserve(p))return 0u;
  combo_boom_spawn_prepaid(p);
  if(!roomrom_boomerang_active()){CR->blast_slot[p]=0u;return 0u;}
  CR->boom_kind=(unsigned char)kind;CR->boom_slot=reserve_boom(kind)?CR->blast_slot[p]:0u;CR->boom_hits=0u;
  s=15u;
 } else if(arrow_recipe(kind)) {
  if(kind==COMBO_FIRE_ARROW&&!roomrom_bomb_reserve(p))return 0u;
  combo_arrow_spawn_prepaid();
  CR->arrow_kind[p]=(unsigned char)kind;CR->arrow_distance[p]=0u;CR->arrow_hits[p]=0u;
  CR->arrow_slot[p]=kind==COMBO_FIRE_ARROW?CR->blast_slot[p]:0u;
  s=18u;
 } else {
  s=free_effect();if(!s)return 0u;
  shared_effect_set_timer(s,0u);
  shared_effect_set_state(s,(kind>=COMBO_FREEZE_FIRE&&kind<=COMBO_MAGIC_FIRE)||kind==COMBO_REMOTE_FIRE?0x21u:0x11u);
  link_place_weapon_for_player_state(kind>=COMBO_FREEZE_FIRE&&kind<=COMBO_MAGIC_FIRE?0u:1u);
  bomb_fire_place_weapon(s,F_ram_0098,F_ram_0070,F_ram_0084);
  CR->effect_kind[s-16u]=(unsigned char)kind;CR->effect_owner[s-16u]=p;
  CR->pulses[s-16u]=kind==COMBO_CHAIN_FIRE?4u:0u;
  F_ram_0394_O(s)=F_ram_03A8_O(s)=0u;
  F_ram_03BC_O(s)=kind==COMBO_FAST_FIRE?0x40u:0x20u;
  F_ram_03D0_X(s)=4u;F_ram_03E4_X(s)=0u;
  if(kind>=COMBO_FREEZE_FIRE&&kind<=COMBO_MAGIC_FIRE)roomrom_candle_fire_mark_used();
  F_ram_0603_N|=(kind>=COMBO_FREEZE_FIRE&&kind<=COMBO_MAGIC_FIRE)||kind==COMBO_REMOTE_FIRE?4u:0u;
  if(kind==COMBO_FREEZE_BOMB||kind==COMBO_FIRE_BOMB||kind==COMBO_REMOTE_BOMB)F_ram_0604_N=0x20u;
 }
 if(kind>=COMBO_REMOTE_BOOM) {
  CR->remote_kind[p]=(unsigned char)kind;CR->remote_slot[p]=s;CR->remote_dir[p]=0u;
  CR->remote_inv[p]=PLAYER(0).invincibility_timer;CR->remote_hp[p]=PLAYER(0).hp;
  /* Standard fire:32 moving +63 standing updates. Nominal unobstructed
   * wood/magic boomerang lifetimes:80/127 (real mover/targeting test).
   * Remote control lasts 150% of that tier's nominal lifecycle, rounded up. */
  CR->remote_left[p]=kind==COMBO_REMOTE_BOOM?(F_ram_0675_N?191u:120u):
      kind==COMBO_REMOTE_FIRE?143u:kind==COMBO_REMOTE_ARROW?remote_arrow_lifetime():0xFFFFu;
  if(kind==COMBO_REMOTE_FIRE){shared_effect_set_state(s,0x22u);shared_effect_set_timer(s,0x3Fu);CR->effect_kind[s-16u]=(unsigned char)kind;}
 }
 CR->effects_room=F_ram_00EB_N3;CR->effects_level=F_ram_0010_N2;
 return 1u;
}
unsigned char combo_remote_active(unsigned char p)
{ return (unsigned char)(game_profile_is_remix()&&p<4u&&CR->remote_kind[p]); }
void combo_remote_cancel(unsigned char p)
{
 unsigned char s,k;
 if(p>=4u||!CR->remote_kind[p])return;
 s=CR->remote_slot[p];k=CR->remote_kind[p];CR->remote_kind[p]=0u;CR->remote_dir[p]=0u;
 if(s==15u&&g_player_boomerang.owner==p&&CR->boom_kind==k)
  {g_player_boomerang.state=0u;F_BM_00BB_P=0u;CR->boom_kind=0u;}
 else if(s==18u&&CR->arrow_kind[p]==k){roomrom_combo_arrow_cancel(p);CR->arrow_kind[p]=0u;}
 else if(s>=16u&&s<=17u) {
  /* Cancelling control releases the caster, never cancels a live bomb fuse. */
  if(k==COMBO_REMOTE_FIRE&&CR->effect_kind[s-16u]==k&&CR->effect_owner[s-16u]==p)
   shared_effect_set_state(s,0u);
 }
}
unsigned char combo_remote_filter(unsigned char p)
{
 unsigned short held,pressed;
 PlayerState *actor;
 if(!combo_remote_active(p))return 0u;
 {
  const unsigned char s=CR->remote_slot[p],k=CR->remote_kind[p];
  if((s==15u&&(!g_player_boomerang.state||g_player_boomerang.owner!=p||CR->boom_kind!=k))||
     (s==18u&&(CR->arrow_kind[p]!=k||!roomrom_combo_arrow_live(p)))||
     (s>=16u&&s<=17u&&(!g_shared_effect[s-16u].state||CR->effect_kind[s-16u]!=k||CR->effect_owner[s-16u]!=p))) {
   combo_remote_cancel(p);return 0u;
  }
 }
 actor=&PLAYER(p);held=input_state_game_held(p);pressed=input_state_game_pressed(p);
 if((input_state_pressed(p)&(0x40u|0x80u))||actor->hp<CR->remote_hp[p]||
    actor->invincibility_timer>CR->remote_inv[p]||actor->shove_distance||
    (actor->state&0xC0u)||!CR->remote_left[p]){combo_remote_cancel(p);return 0u;}
 CR->remote_inv[p]=actor->invincibility_timer;
 CR->remote_dir[p]=(unsigned char)(((held&1u)?8u:0u)|((held&2u)?4u:0u)|((held&4u)?2u:0u)|((held&8u)?1u:0u));
 --CR->remote_left[p];
 /* Keep physical direction/edges intact; only this caster's gameplay is frozen. */
 input_state_filter_game(p,(unsigned short)(held&~0x073Fu),(unsigned short)(pressed&~0x073Fu));
 return 1u;
}
unsigned char combo_remote_move(unsigned char p,unsigned char slot)
{
 unsigned char d,blocked=0u;
 if(!combo_remote_active(p)||CR->remote_slot[p]!=slot)return 0u;
 d=CR->remote_dir[p];
 if(!d)return 1u;
 F_ram_0098_O(slot)=d;F_ram_03BC_O3(slot)=0xC0u;
 F_ram_000E_R=0u;
 if(d&3u){F_ram_000F_R2=d;object_move_shot(d&3u,slot);blocked=(unsigned char)(F_ram_000E_R&0x80u);F_ram_000E_R++;}
 if(!blocked&&(d&12u)){F_ram_000F_R2=d;object_move_shot(d&12u,slot);blocked=(unsigned char)(F_ram_000E_R&0x80u);}
 /* A remote object stops at the room boundary; it does not leave its caster. */
 return 1u;
}
void combo_boom_blocked(void)
{
 const unsigned char k=combo_boom_kind(),p=g_player_boomerang.owner;
 if(!k)return;
 if(k==COMBO_BOOM_FIRE) {
  impact_fire(p,g_player_boomerang.x,g_player_boomerang.y,CR->boom_slot);
  CR->boom_slot=0u; /* this boomerang can never acquire another weapon's slot */
 }
 if(k==COMBO_BOOM_BOMB||k==COMBO_FLYING_BOMB) {
  (void)roomrom_bomb_blast_at(p,g_player_boomerang.x,g_player_boomerang.y);
  g_player_boomerang.state=0u;F_BM_00BB_P=0u;CR->boom_kind=CR->boom_slot=0u;
 }
}
void combo_boom_finish(void)
{
 const unsigned char p=g_player_boomerang.owner;
 if(!game_profile_is_remix())return;
 if(combo_boom_kind()==COMBO_BOOM_BOMB||combo_boom_kind()==COMBO_FLYING_BOMB)
  combo_boom_blocked();
 if(CR->boom_slot&&CR->blast_slot[p]==CR->boom_slot)CR->blast_slot[p]=0u;
 CR->boom_kind=CR->boom_slot=0u;
}
unsigned char combo_boom_update(void)
{
 if(!g_player_boomerang.state){CR->boom_kind=0u;return 0u;}
 if(combo_remote_move(g_player_boomerang.owner,15u)) {
  g_player_boomerang.x=F_BM_007F_N;g_player_boomerang.y=F_BM_0093_N;
  g_player_boomerang.dir=F_BM_00A7_N;g_player_boomerang.pos_frac=F_ram_03A8_O(15u);
  return 1u;
 }
 return 0u;
}
void combo_boom_contact(unsigned int m)
{
 const unsigned char kind=combo_boom_kind();
 if(!kind)return;
 CR->boom_hits|=(unsigned short)(1u<<m);
 combo_boom_blocked();
}
void combo_arrow_contact(unsigned int m,unsigned char p)
{
 const unsigned char k=combo_arrow_kind(p);
 if(!k)return;
 CR->arrow_hits[p]|=(unsigned short)(1u<<m);
 if(k==COMBO_FIRE_ARROW) {
  impact_fire(p,F_ram_0070_O(18u),F_ram_0084_O(18u),CR->arrow_slot[p]);
  CR->arrow_slot[p]=0u;
 }
}
void combo_arrow_tick(unsigned char p)
{
 const unsigned char k=combo_arrow_kind(p);
 if(!k)return;
 if(F_ram_00AC_O(18u)==0u) {
  if(k==COMBO_FIRE_ARROW)impact_fire(p,F_ram_0070_O(18u),F_ram_0084_O(18u),CR->arrow_slot[p]);
  CR->arrow_slot[p]=0u;
  CR->arrow_kind[p]=0u;combo_remote_cancel(p);return;
 }
 if(k==COMBO_FIRE_ARROW&&(F_ram_00AC_O(18u)&0xF0u)!=0x10u) {
  impact_fire(p,F_ram_0070_O(18u),F_ram_0084_O(18u),CR->arrow_slot[p]);
  CR->arrow_slot[p]=0u;
 }
 if(k==COMBO_FREEZE_ARROW&&(F_ram_00AC_O(18u)&0xF0u)==0x10u) {
  /* Wooden boomerang outbound range $31, magic range room-bound ($FF). */
  if(!F_ram_0675_N&&CR->arrow_distance[p]>=0x31u){F_ram_00AC_O(18u)=0x20u;F_ram_03D0_O(18u)=3u;}
  else if(CR->arrow_distance[p]<252u)CR->arrow_distance[p]+=3u;
 }
}
void combo_effect_player_contact(unsigned char s)
{
 const unsigned char k=combo_effect_kind(s);
 if((k!=COMBO_FIRE_BOMB&&k!=COMBO_CHAIN_FIRE)||g_shared_effect[s-16u].state!=0x13u||F_ram_04F0_N2)return;
 COMBAT_HITBOX_X=(unsigned char)(F_ram_0070_O2(0u)+8u);COMBAT_HITBOX_Y=(unsigned char)(F_ram_0084_O2(0u)+8u);
 ENEMY_GLEEOK_NECK_Y_PTR_LO=(unsigned char)(F_ram_0070_O2(s)+8u);ENEMY_GLEEOK_NECK_Y_PTR_HI=(unsigned char)(F_ram_0084_O2(s)+8u);
 COMBAT_WEAPON_SLOT=s;
 if(!collision_do_objects_collide(k==COMBO_FIRE_BOMB?48u:24u))return;
 COMBAT_WEAPON_SLOT=0u;link_collision_begin_shove(s);
 /* T-424: eight times the previous one-heart Fire Bomb self-damage.
  * Existing harm owner applies ring protection and the normal death tail. */
 COMBAT_THRESHOLD_X=k==COMBO_FIRE_BOMB?8u:0u;COMBAT_THRESHOLD_Y=k==COMBO_FIRE_BOMB?0u:0x80u;
 link_collision_link_be_harmed(s);
}
unsigned char combo_player_hazard_live(void)
{
 unsigned char s;
 if(roomrom_bomb_dynamite_live())return 1u; /* Gauntlet dynamite: every blast */
 for(s=16u;s<=17u;s++) {
  const unsigned char k=combo_effect_kind(s);
  if((k==COMBO_FIRE_BOMB||k==COMBO_CHAIN_FIRE)&&g_shared_effect[s-16u].state==0x13u)return 1u;
 }
 return 0u;
}
void combo_effect_pulse(unsigned char s)
{
 const unsigned char kind=combo_effect_kind(s);
 if(kind==COMBO_CHAIN_FIRE&&CR->pulses[s-16u])--CR->pulses[s-16u];
}
void combo_effects_clear(void)
{
 unsigned char p;
 for(p=0;p<4u;p++) {
  combo_remote_cancel(p);CR->arrow_kind[p]=0u;CR->arrow_hits[p]=0u;
  CR->arrow_slot[p]=0u;
  CR->blast_slot[p]=0u;
 }
 CR->boom_kind=CR->boom_slot=0u;CR->boom_hits=0u;
 for(p=0;p<2u;p++){CR->effect_kind[p]=0u;CR->pulses[p]=0u;}
}
void combo_effects_scene(void)
{
 if(!game_profile_is_remix())return;
 if(CR->effects_room!=F_ram_00EB_N3||CR->effects_level!=F_ram_0010_N2) {
  combo_effects_clear();CR->effects_room=F_ram_00EB_N3;CR->effects_level=F_ram_0010_N2;
 }
}
