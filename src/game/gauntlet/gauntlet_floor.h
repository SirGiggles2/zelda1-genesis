#ifndef GAUNTLET_FLOOR_H
#define GAUNTLET_FLOOR_H
#include "gauntlet_types.h"
#include "../items/gg_item_art.h"   /* T-447 Gauntlet item ids $25.. */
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
/* T-447: LevelBlock attr E holds 5-bit Z1 ids. A room whose item is a
 * Gauntlet item id (gg_item_art.h, $25..) holds this marker (the letter,
 * never placed in the Gauntlet) and the id lives in GgFloor gx_room/gx_item;
 * gg_room_item() resolves it when the room loads. */
#define GG_IT_GX 0x15u

#define GG_BLOCK_BYTES 768u
#define GG_INFO_BYTES 256u

/* Inventory facts the generator reads (captured from the live owners by
 * gauntlet_runtime.c so the generator stays host-testable). */
typedef struct {
    unsigned char sword, bombs, max_bombs, arrow, bow, candle, recorder;
    unsigned char ring, ladder, boomerang, mboomerang, shield, wand, book;
    unsigned char mkey, heart_max, potion, rupees;
    /* Not saved (the save body stores the 18 fields above): MD Remix file,
     * set from the live profile before every generate. */
    unsigned char remix;
} GgInv;

/* Extras byte bits the generator reads (gauntlet_runtime.c X_GMAP /
 * X_GCOMPASS): golden map / golden compass owned. */
#define GG_X_GMAP 0x08u
#define GG_X_GCOMPASS 0x10u
/* Old Man's Diamond Ring owned (X_DRING): room items slide to Link. */
#define GG_X_DRING 0x20u
/* Remaining extras bits (gauntlet_runtime.c FAIRY_CHARGE / FAIRY_BOOTS /
 * X_GLASS / X_DYNAMITE / X_BAG_QUIVER): owned Gauntlet items. */
#define GG_X_SPIN 0x01u
#define GG_X_BOOTS 0x02u
#define GG_X_GLASS 0x04u
#define GG_X_DYNAMITE 0x40u
#define GG_X_BAG_QUIVER 0x80u

/* Shared "still useful" rule for Z1 item ids (user 2026-11-06): never offer
 * an item that is owned or superseded by an owned better tier (sword, ring
 * and tunic, candle, boomerang, arrows, shield, potion blue < red), a map /
 * compass once the golden one is owned, a heart container at 16. Every
 * Gauntlet big-item source (treasures, cellars, mini-boss gift, boss room,
 * shop, boss reward menu) uses it. `extra` = runtime extras byte. */
unsigned char gg_item_useful(const GgInv *v, unsigned char extra, unsigned char item);
/* T-447: item id of generated `room` (LevelBlock attr E, GG_IT_GX resolved
 * through the floor's Gauntlet-item table). */
unsigned char gg_floor_room_item(const GgFloor *f, const unsigned char *image, unsigned char room);

/* Build the floor's room graph, room choices, doors, keys and rewards from
 * the run seed and the live inventory (decisions so far), then emit a full
 * LevelBlock (768) + LevelInfo (256) image into `image`. `info_src` is the
 * theme level's installed LevelInfo, used as the base record. Pure apart
 * from reading inventory cells; deterministic for equal inputs. */
void gg_floor_generate(const GgRunState *run, unsigned char floor,
                       const GgInv *inv, unsigned char extra,
                       const unsigned char *info_src, GgFloor *out,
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
