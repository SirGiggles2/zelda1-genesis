#ifndef COMBO_EFFECTS_H
#define COMBO_EFFECTS_H
#include "combo_recipes.h"
#include "combo_ram.h"
#include "../../state/game_profile.h"

/* NES source: Z_07 weapon lifecycles / Z_01 collision battery.
 * Drained C: existing boomerang, arrow, bomb, candle and collision owners.
 * Coverage: PARTIAL, user-defined Remix enhancements. Stance: EXTEND. */
unsigned char combo_effect_spawn(unsigned char player, combo_kind_t kind);
combo_result_t combo_effect_check(unsigned char player, combo_kind_t kind);
void combo_effects_clear(void);
void combo_effects_scene(void);
unsigned char combo_remote_filter(unsigned char player);
unsigned char combo_remote_active(unsigned char player);
unsigned char combo_remote_move(unsigned char player, unsigned char slot);
void combo_remote_cancel(unsigned char player);
unsigned char combo_boom_update(void);
void combo_boom_blocked(void);
void combo_boom_contact(unsigned int monster);
void combo_boom_finish(void);
/* Existing host arrow/rod context owner; never write the inert future record. */
void roomrom_combo_arrow_cancel(unsigned char player);
unsigned char roomrom_combo_arrow_live(unsigned char player);
void combo_arrow_contact(unsigned int monster, unsigned char player);
void combo_arrow_tick(unsigned char player);
void combo_effect_player_contact(unsigned char slot);
unsigned char combo_player_hazard_live(void);
void combo_effect_pulse(unsigned char slot);
void combo_art_upload(const unsigned char *items);
static inline unsigned char combo_arrow_kind(unsigned char p)
{ return game_profile_is_remix() && !COMBO_RAM->borrowed_arrow ? COMBO_RAM->arrow_kind[p&3u] : 0u; }
static inline unsigned char combo_boom_kind(void)
{ return game_profile_is_remix() ? COMBO_RAM->boom_kind : 0u; }
static inline unsigned char combo_effect_kind(unsigned int slot)
{ return game_profile_is_remix() && slot>=16u && slot<=17u ? COMBO_RAM->effect_kind[slot-16u] : 0u; }
static inline unsigned char combo_arrow_pierces(unsigned char p)
{ return combo_arrow_kind(p)==COMBO_PIERCE_ARROW; }
static inline unsigned char combo_boom_pierces(void)
{ return combo_boom_kind()==COMBO_BOOM_PIERCE; }
static inline unsigned char combo_fire_blue(unsigned int slot)
{ return combo_effect_kind(slot)==COMBO_MAGIC_FIRE; }
static inline unsigned char combo_secret_radius(unsigned int slot,unsigned char normal)
{ return combo_effect_kind(slot)==COMBO_FIRE_BOMB?(unsigned char)(normal*2u):normal; }
static inline unsigned char combo_damage(unsigned int slot, unsigned char player, unsigned char base)
{
 const unsigned char kind=combo_effect_kind(slot);
 unsigned int d=base;
 /* T-424: four ordinary bombs. HP is a byte, so 256 damage saturates
  * to 255: lethal even at maximum HP, without wrapping to zero. */
 if(kind==COMBO_FIRE_BOMB) d*=4u;
 if(slot==18u && combo_arrow_kind(player)==COMBO_FIRE_ARROW) d*=2u;
 if(kind==COMBO_MAGIC_FIRE) d=F_NES_INV_BOOK_R?64u:32u;
 return d>255u?255u:(unsigned char)d;
}
#endif
