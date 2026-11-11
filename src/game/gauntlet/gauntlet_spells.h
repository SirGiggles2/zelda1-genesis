#ifndef GAUNTLET_SPELLS_H
#define GAUNTLET_SPELLS_H
/* Din's Fire, Nayru's Love, Farore's Wind (MD Remix Ganon's Gauntlet,
 * user 2026-11-06). Boss-reward awards that equip on B/C like NES items
 * (loadout slots LOADOUT_SLOT_DIN..FARORE, gauntlet_sheet ITEMS box) and
 * cost rupees per cast, as NES arrows do. Owned only while a Remix run is
 * active; every hook is a no-op otherwise.
 *   Din's Fire    ring of NES fire around the caster: fire damage (type
 *                 $20, fire-immune foes parry), one hit per foe per cast.
 *   Nayru's Love  Link takes no damage and no knockback for ten seconds.
 *   Farore's Wind back to the floor entrance (the pause CONTINUE path,
 *                 GameMode 3), floor progress kept. */
#include "platform_abi.h"
#include "game_ram_reserve.h"
#include "../../state/loadout.h"

/* Native reserve bytes (GR_GAUNTLET_OFF, gauntlet_runtime.h map):
 * +2 Din room, +7 owned bits, +8..+12 live effects, +14/+15 Din hit mask.
 * +13 is the HUD compass mark key (hud_runtime.c). */
#define GG_FLAG_SPELLS nes_ram[GR_GAUNTLET_OFF + 7u] /* native_ram bulk:image_ptr */
#define GG_SPELL_DIN    0x01u
#define GG_SPELL_NAYRU  0x02u
#define GG_SPELL_FARORE 0x04u
#define GG_SPELL_ALL    0x07u

/* Rupees per cast. */
#define GG_DIN_COST    20u
#define GG_NAYRU_COST  25u
#define GG_FARORE_COST 10u
/* Din: fire damage per foe (a bomb blast), ring growth and lifetime. */
#define GG_DIN_DAMAGE  64u
#define GG_DIN_FRAMES  32u
#define GG_DIN_R0      8u
#define GG_DIN_R_STEP  2u
/* Nayru: ten seconds in 4-frame units; Farore: wind-up before the warp. */
#define GG_NAYRU_UNITS 150u
#define GG_FARORE_FRAMES 48u

/* 1 when `slot` is a spell slot the party owns (Remix run active). */
unsigned char gg_spell_owned(unsigned char slot);
/* B/C use: cast spell `slot` for player `player` (rupees permitting). */
void gg_spell_cast(unsigned char slot, unsigned char player);
/* Per gameplay frame (gg_play_tick). */
void gg_spell_tick(void);
/* Ends every live effect (floor change, run screen, new run). */
void gg_spell_cancel(void);
/* Clears ownership and effects (fresh run inventory). */
void gg_spell_reset(void);
/* Din's Fire ring timer (+8): inlined for the per-monster battery gate. */
static inline unsigned char gg_din_live(void) { return (unsigned char)(nes_ram[GR_GAUNTLET_OFF + 8u] != 0u); } /* native_ram bulk:image_ptr */
/* Nayru's Love is protecting the party. */
unsigned char gg_nayru_active(void);
/* Din's Fire ring live this frame: centre and current half-size. */
unsigned char gg_din_ring(unsigned char *cx, unsigned char *cy, unsigned char *r);
/* One hit per foe per cast. */
unsigned char gg_din_hit_taken(unsigned int monster_slot);
void gg_din_mark_hit(unsigned int monster_slot);
/* SAT attribute word of the spell icon (HUD B/C box, pause ITEMS cell). */
unsigned short gg_spell_icon_attr(unsigned char slot);
/* Re-uploaded with the combo bank after the floor-entry iris/circle. */
void gg_spell_art_upload(void);
/* gauntlet_runtime.c: 1 when Farore's Wind may warp (inside a floor, not in
 * the Gold Armos crypt, not already in the floor's start room). */
unsigned char gg_floor_warp_ok(void);
/* Optional decorative tail after all gameplay sprites (sprite_render.c). */
unsigned short gg_spell_append_sprites(unsigned short first, unsigned short last);
#endif
