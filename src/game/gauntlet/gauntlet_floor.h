#ifndef GAUNTLET_FLOOR_H
#define GAUNTLET_FLOOR_H
#include "gauntlet_types.h"
/* Item ids (Z_01 ItemIdToSlot/ItemIdToDescriptor; LevelBlockAttrsE & $1F). */
#define GG_IT_BOMBS 0x00u
#define GG_IT_WSWORD 0x02u
#define GG_IT_NONE 0x03u
#define GG_IT_RECORDER 0x05u
#define GG_IT_BCANDLE 0x06u
#define GG_IT_RCANDLE 0x07u
#define GG_IT_ARROWS 0x08u
#define GG_IT_SARROWS 0x09u
#define GG_IT_BOW 0x0Au
#define GG_IT_MKEY 0x0Bu
#define GG_IT_LADDER 0x0Du
#define GG_IT_RUPEE5 0x0Fu
#define GG_IT_WAND 0x10u
#define GG_IT_BOOK 0x11u
#define GG_IT_BRING 0x12u
#define GG_IT_RRING 0x13u
#define GG_IT_COMPASS 0x16u
#define GG_IT_MAP 0x17u
#define GG_IT_RUPEE 0x18u
#define GG_IT_KEY 0x19u
#define GG_IT_HEART 0x1Au
#define GG_IT_TRIFORCE 0x1Bu
#define GG_IT_MSHIELD 0x1Cu
#define GG_IT_BOOMERANG 0x1Du
#define GG_IT_MBOOMERANG 0x1Eu
#define GG_IT_POTION 0x1Fu

#define GG_BLOCK_BYTES 768u
#define GG_INFO_BYTES 256u

/* Inventory facts the generator reads (captured from the live owners by
 * gauntlet_runtime.c so the generator stays host-testable). */
typedef struct {
    unsigned char sword, bombs, max_bombs, arrow, bow, candle, recorder;
    unsigned char ring, ladder, boomerang, mboomerang, shield, wand, book;
    unsigned char mkey, heart_max, potion, rupees;
} GgInv;

/* Build the floor's room graph, room choices, doors, keys and rewards from
 * the run seed and the live inventory (decisions so far), then emit a full
 * LevelBlock (768) + LevelInfo (256) image into `image`. `info_src` is the
 * theme level's installed LevelInfo, used as the base record. Pure apart
 * from reading inventory cells; deterministic for equal inputs. */
void gg_floor_generate(const GgRunState *run, unsigned char floor,
                       const GgInv *inv, const unsigned char *info_src, GgFloor *out,
                       unsigned char *image, GgLayout *scratch);
/* Theme permutation: floors 0..7 visit internal levels 1..8 once each,
 * floor 8 is level 9. */
void gg_floor_themes(const GauntletRun *run, unsigned char out[GAUNTLET_DUNGEONS]);
/* Gambling: a seed-chosen 2..4 of the nine floors offer bets (spec
 * 2026-11-01). Independent stream; never required for progress. */
unsigned char gg_floor_has_gamble(const GauntletRun *run, unsigned char floor);
/* Theme quest (1/2) for a floor: palette and LevelInfo source. */
unsigned char gg_floor_theme_quest(const GauntletRun *run, unsigned char floor);
#endif
