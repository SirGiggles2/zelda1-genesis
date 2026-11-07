#ifndef GG_ITEM_ART_H
#define GG_ITEM_ART_H
/* T-447 Gauntlet item art (user 2026-11-06: "Every new item needs a
 * custom sprite"). NES-style 8x16 item sprites for the Ganon's Gauntlet
 * items that have no NES/Redux art of their own.
 *
 * NES source: none (new items). Format follows NES item sprites: one
 * 8x16 OBJ, colour indices 1..3 of one NES sprite sub-palette (1 = blue
 * $02/$22/$30, 2 = red $16/$27/$30), drawn narrow like the candle/key.
 * Drained C: draw_dispatch.c Anim_WriteSpecificItemSprites (world items,
 * lift, shop wares), enemy_render.c translate_tile (item context),
 * gauntlet_sheet.c (pause sheet), draw_item_by_slot (HUD B box).
 * Coverage: FULL for the eleven items below. Stance: EXTEND.
 *
 * Each art index i has:
 *   - an item-context NES tile id GIA_NES_TILE_BASE + i ($B0..$BA; free in
 *     item context, routed by translate_tile before the boss bank), drawn
 *     narrow by the item writer;
 *   - an extended Z1 item id GIA_ITEM_BASE + i ($25..$2F; the 6-bit item id
 *     space past the Remix red rupee $24) for room items and shop wares;
 *   - resident VRAM: 1440..1459 (i < 10; free in gameplay, only the file
 *     startup iris masks use 1440..1535, re-uploaded at mask end like the
 *     combo bank) and 1296..1297 (i = 10; between the pause subscreen bank
 *     1280..1295 and the cloud bank 1300). */

#define GIA_GLASS        0u   /* Magnifying Glass */
#define GIA_BOOTS        1u   /* Pegasus Boots */
#define GIA_SPIN         2u   /* Lightning Spin */
#define GIA_DRING        3u   /* Old Man's Diamond Ring */
#define GIA_DYNAMITE     4u   /* Dynamite */
#define GIA_BAG_QUIVER   5u   /* Bag and Quiver */
#define GIA_LIGHT_ARROW  6u   /* Light Arrow */
#define GIA_GMAP         7u   /* Golden Map */
#define GIA_GCOMPASS     8u   /* Golden Compass */
#define GIA_GSHIELD      9u   /* Gold Shield */
#define GIA_PURPLE       10u  /* Purple Tunic */
#define GIA_COUNT        11u

#define GIA_NES_TILE_BASE 0xB0u
#define GIA_ITEM_BASE     0x25u
#define GIA_VRAM_BASE     1440u
#define GIA_VRAM_BASE_HI  1296u
#define GIA_VRAM_LO_COUNT 10u

/* NES sprite sub-palette of each item (1 = blue, 2 = red/gold). */
extern const unsigned char k_gia_subpal[GIA_COUNT];

static inline unsigned char gia_nes_tile(unsigned char i) { return (unsigned char)(GIA_NES_TILE_BASE + i); }
static inline unsigned char gia_is_nes_tile(unsigned char t)
{ return (unsigned char)(t >= GIA_NES_TILE_BASE && t < GIA_NES_TILE_BASE + GIA_COUNT); }
static inline unsigned short gia_vram_tile(unsigned char i)
{
    return (unsigned short)(i < GIA_VRAM_LO_COUNT ? GIA_VRAM_BASE + 2u * i
                                                  : GIA_VRAM_BASE_HI + 2u * (i - GIA_VRAM_LO_COUNT));
}
/* Extended item id -> art index, 0xFF when not a Gauntlet item id. */
static inline unsigned char gia_of_item(unsigned char item_id)
{
    const unsigned char i = (unsigned char)(item_id - GIA_ITEM_BASE);
    return i < GIA_COUNT ? i : 0xFFu;
}
static inline unsigned char gia_item(unsigned char i) { return (unsigned char)(GIA_ITEM_BASE + i); }

/* Upload the eleven 8x16 tiles (gameplay item CHR load and the iris/circle
 * mask end, both callers of combo_art_upload). */
void gg_item_art_upload(void);
/* Grant the Gauntlet award of extended item id `item_id` (TakeItem for a
 * room item or shop ware; gauntlet_runtime.c owns the award ids). */
void gg_award_ext_item(unsigned char item_id);
/* Gauntlet award id -> its item id, 0xFF when it has no world item. */
unsigned char gg_item_of_award(unsigned char award);
/* Gauntlet item id -> its award id (item_id must be a Gauntlet item id). */
unsigned char gg_award_of_item(unsigned char item_id);
/* Room item id as loaded from LevelBlock attr E: a Gauntlet floor's marker
 * GG_IT_GX becomes the room's Gauntlet item id (gauntlet_runtime.c). */
unsigned char gg_room_item(unsigned char room, unsigned char item);
#endif
