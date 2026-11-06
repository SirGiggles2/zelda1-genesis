#ifndef COMBO_RECIPES_H
#define COMBO_RECIPES_H

/* T-260: Remix ordered B+C item recipes (gate, charge, spawn).
 *
 * NES source: none for combinations. Building blocks Z_05 WieldArrow /
 * Z_01 WieldBomb (costs, one-object limits); error blip = Z_01.asm
 * PlayParryTune (Tune0Request $01). Drained C: arrow.c, bomb.c.
 * Coverage: existing single-item lifecycles plus ordered workbook recipes.
 * Stance: EXTEND existing item owners and native combo state.
 *
 * Items are inventory/loadout slot numbers (cursor order), the same values
 * loadout_party_b/c return. A recipe charges nothing unless every check
 * passes; any failure requests the error blip and spawns nothing. */
#define COMBO_SLOT_BOMBS  1u
#define COMBO_SLOT_ARROW  2u
#define COMBO_SLOT_BOOMERANG 0u
#define COMBO_SLOT_CANDLE 4u
#define COMBO_SLOT_ROD 8u
#define COMBO_ERROR_TUNE0 0x01u

typedef enum {
 COMBO_NONE = 0, COMBO_BOMB_ARROW, COMBO_ARROW_BURST,
 COMBO_BOOM_BOMB, COMBO_BOOM_ARROW, COMBO_BOOM_FIRE, COMBO_BOOM_PIERCE,
 COMBO_FREEZE_BOMB, COMBO_FIRE_BOMB, COMBO_FLYING_BOMB,
 COMBO_FREEZE_ARROW, COMBO_FIRE_ARROW, COMBO_PIERCE_ARROW,
 COMBO_FREEZE_FIRE, COMBO_CHAIN_FIRE, COMBO_FAST_FIRE, COMBO_MAGIC_FIRE,
 COMBO_REMOTE_BOOM, COMBO_REMOTE_BOMB, COMBO_REMOTE_ARROW, COMBO_REMOTE_FIRE
} combo_kind_t;
typedef enum { COMBO_OK = 0, COMBO_NO_RECIPE, COMBO_NO_BOW, COMBO_NO_ARROW,
               COMBO_NO_BOMB, COMBO_BUSY, COMBO_NOT_OWNED } combo_result_t;

combo_kind_t   combo_recipe_lookup(unsigned char b_slot, unsigned char c_slot);
combo_result_t combo_recipe_try(unsigned char player, unsigned char b_slot,
                                unsigned char c_slot);

/* Bomb arrow lives in arrow.c, burst in combo_burst.c; other workbook
 * modifiers and remote control are owned by combo_effects.c. */
void combo_arrow_burst_place(unsigned char player);
unsigned char combo_burst_live(void);
/* combo_burst.c: emitted by the burst bomb's detonation; update once per
 * play update after the weapon objects; clear on death/reload. */
void combo_burst_emit(unsigned char x, unsigned char y);
void combo_burst_update(void);
void combo_burst_clear(void);
/* Called only from an enemy owner's admitted arrow collision path. */
void combo_burst_check_monster(unsigned int monster_slot);

#endif /* COMBO_RECIPES_H */
