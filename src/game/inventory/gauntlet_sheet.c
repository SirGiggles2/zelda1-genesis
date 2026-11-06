/* gauntlet_sheet.c — see gauntlet_sheet.h (T-438). */
#include "gauntlet_sheet.h"
#include "pause_actions.h"
#include "inventory_pause_internal.h"
#include "platform_abi.h"
#include "render_abi.h"
#include "../../state/game_profile.h"
#include "../../state/loadout.h"
#include "../hud/hud_runtime.h"
#include "../room/room_dispatch.h"
#include "../world/draw_dispatch.h"
#include "../enemies/enemy_render.h"
#include "../gauntlet/gauntlet_runtime.h"
#include "../player/fairy_abilities.h"
#include "../world/render/sprite_render.h"
#include "../world/render/redux_chr.h"
#include "../../../engine/src/vram_layout.h"
#include "../world/render/resident_art_map.h"
#include "../../../engine/src/atlas/items_chr_x4.h"

/* ---- tint bank -----------------------------------------------------------
 * Gold copies of the map ($4C), compass ($6A) and Magical Shield ($56) art.
 * VRAM tiles 1268..1273: between the ring art bank (1250..1267,
 * inventory_render.c RING_OPAQUE_TILE_BASE) and the subscreen bank (1280).
 * Zero in every play/pause VRAM dump (Remix + Original, normal + Gauntlet,
 * build/t438_pause/{normal,gauntlet}/base) and referenced by no owner. */
#define GS_TINT_TILE_BASE 1268u
#define GS_TINT_MAP       0u
#define GS_TINT_COMPASS   2u
#define GS_TINT_SHIELD    4u
#define GS_TINT_TILES     6u
_Static_assert(GS_TINT_TILE_BASE >= 1250u + 18u, "tint bank after ring art");
_Static_assert(GS_TINT_TILE_BASE + GS_TINT_TILES <= ROOMROM_SUBSCREEN_SPRITE_TILE_BASE,
               "tint bank below the subscreen bank");
/* Source colour 1/2/3 -> PAL1 index. Pause PAL1 (live CRAM, every level):
 * [3] = NES $17 brown, [10] = $27 gold-orange, [11] = $30 white. */
static const unsigned char k_gold[4] = { 0u, 3u, 10u, 11u };

extern const unsigned char common_chr[];

static void upload_gold(unsigned char tint, const unsigned char *src)
{
    unsigned char px[64], i;
    for (i = 0u; i < 64u; ++i) {
        const unsigned char b = src[i];
        px[i] = (unsigned char)((k_gold[(b >> 4) & 3u] << 4) | k_gold[b & 3u]);
    }
    render_chr_upload((unsigned short)((GS_TINT_TILE_BASE + tint) * 32u), px, 64u);
}

void gauntlet_sheet_upload_tints(const unsigned char *inventory_chr)
{
    const unsigned char *common = roomrom_sprites_item_chr_variant()
        ? core_redux_common_chr : common_chr;
    upload_gold(GS_TINT_MAP, inventory_chr + 12u * 32u);      /* UW map $4C/$4D */
    upload_gold(GS_TINT_COMPASS, inventory_chr + 10u * 32u);  /* UW compass $6A/$6B */
    upload_gold(GS_TINT_SHIELD, common + 0x56u * 32u);        /* shield $56/$57 */
}

/* ---- the table -------------------------------------------------------- */

#define GS_USABLE 0u
#define GS_GEAR   1u

#define ART_SLOT        0u  /* pause slot art (inventory_render), arg = slot */
#define ART_BOW_ARROW   1u  /* arrow + bow side by side */
#define ART_SWORD       2u  /* sword tier (HUD A box art) */
#define ART_SHIELD      3u  /* Magical Shield $56 */
#define ART_ITEM        4u  /* item atlas tile, arg = atlas index, narrow */
#define ART_ITEM_MIRROR 5u  /* item atlas tile, mirrored pair */
#define ART_DSPR        6u  /* subscreen bank tile, narrow */
#define ART_DSPR_MIRROR 7u  /* subscreen bank tile, mirrored 7 px (compass) */
#define ART_TINT        8u  /* gold copy, narrow (PAL1) */
#define ART_TINT_MIRROR 9u  /* gold copy, mirrored 7 px (PAL1) */

#define PAL_AUTO 0xFFu

typedef struct {
    unsigned char kind;
    unsigned char slot;   /* usable: item slot assigned to B/C */
    unsigned char art;
    unsigned char arg;
    unsigned char pal;    /* RENDER_PALn or PAL_AUTO */
    unsigned char (*owned)(void);
} GsEntry;

#define INV(x) F_ram_0657_X(x)
static unsigned char own_boomerang(void) { return hud_inventory_item_selectable(0u); }
static unsigned char own_bombs(void) { return hud_inventory_item_selectable(1u); }
static unsigned char own_bow_arrow(void) { return (unsigned char)(INV(2u) || INV(3u)); }
static unsigned char own_candle(void) { return hud_inventory_item_selectable(4u); }
static unsigned char own_recorder(void) { return hud_inventory_item_selectable(5u); }
static unsigned char own_potion(void) { return hud_inventory_item_selectable(7u); }
static unsigned char own_wand(void) { return hud_inventory_item_selectable(8u); }
static unsigned char own_sword(void) { return (unsigned char)(INV(0u) != 0u); }
static unsigned char own_mshield(void) { return (unsigned char)(F_ram_0676 == 1u); }
static unsigned char own_gshield(void) { return (unsigned char)(F_ram_0676 >= 2u); }
static unsigned char own_ring(void) { return (unsigned char)(INV(0x0Bu) != 0u); }
static unsigned char own_dring(void) { return gg_diamond_ring(); }
static unsigned char own_book(void) { return (unsigned char)(INV(0x0Au) != 0u); }
static unsigned char own_mkey(void) { return (unsigned char)(INV(0x0Du) != 0u); }
static unsigned char own_ladder(void) { return (unsigned char)(INV(0x0Cu) != 0u); }
static unsigned char own_glass(void) { return (unsigned char)(GG_FLAG_GLASS != 0u); }
static unsigned char own_boots(void) { return (unsigned char)((g_fairy_rewards & FAIRY_BOOTS) != 0u); }
static unsigned char own_spin(void) { return (unsigned char)((g_fairy_rewards & FAIRY_CHARGE) != 0u); }
static unsigned char own_map(void) { return (unsigned char)(room_has_map() && !gg_golden_map()); }
static unsigned char own_gmap(void) { return gg_golden_map(); }
static unsigned char own_compass(void) { return (unsigned char)(room_has_compass() && !gg_golden_compass()); }
static unsigned char own_gcompass(void) { return gg_golden_compass(); }

/* Hidden in the Gauntlet (never granted, no use on its floors): food/bait
 * (slot 6), raft (9), letter ($F); bracelet ($E) is never granted either.
 * New items: append one row. USABLE rows need a B/C item slot. */
static const GsEntry k_entries[] = {
    { GS_USABLE, 0x00u, ART_SLOT,      0x00u, PAL_AUTO, own_boomerang },
    { GS_USABLE, 0x01u, ART_SLOT,      0x01u, PAL_AUTO, own_bombs },
    { GS_USABLE, 0x02u, ART_BOW_ARROW, 0x02u, PAL_AUTO, own_bow_arrow },
    { GS_USABLE, 0x04u, ART_SLOT,      0x04u, PAL_AUTO, own_candle },
    { GS_USABLE, 0x05u, ART_SLOT,      0x05u, PAL_AUTO, own_recorder },
    { GS_USABLE, 0x07u, ART_SLOT,      0x07u, PAL_AUTO, own_potion },
    { GS_USABLE, 0x08u, ART_SLOT,      0x08u, PAL_AUTO, own_wand },
    { GS_GEAR, 0u, ART_SWORD,  0u, PAL_AUTO, own_sword },
    { GS_GEAR, 0u, ART_SHIELD, 0u, PAL_AUTO, own_mshield },
    { GS_GEAR, 0u, ART_TINT,   GS_TINT_SHIELD, RENDER_PAL1, own_gshield },
    { GS_GEAR, 0u, ART_SLOT,   0x0Bu, PAL_AUTO, own_ring },
    /* Old Man's Diamond Ring: ring art in sprite PAL0 = BG sub-pal 0
     * white/grey/blue ($30/$00/$12), no ring art of its own. */
    { GS_GEAR, 0u, ART_SLOT,   0x0Bu, RENDER_PAL0, own_dring },
    { GS_GEAR, 0u, ART_SLOT,   0x0Au, PAL_AUTO, own_book },
    { GS_GEAR, 0u, ART_SLOT,   0x0Du, PAL_AUTO, own_mkey },
    { GS_GEAR, 0u, ART_SLOT,   0x0Cu, PAL_AUTO, own_ladder },
    /* No NES/Redux art exists for these three: closest resident item
     * atlas art. Glass = round lens (atlas 46), boots = winged fairy
     * (atlas 96, "Pegasus"), lightning spin = spark burst (atlas 108). */
    { GS_GEAR, 0u, ART_ITEM,        ROOMROM_ITEM_TILE_CANDLE_FIRE_F2, RENDER_PAL2, own_glass },
    { GS_GEAR, 0u, ART_ITEM,        ROOMROM_ITEM_TILE_FAIRY_SPARK_F0, RENDER_PAL2, own_boots },
    { GS_GEAR, 0u, ART_ITEM_MIRROR, ROOMROM_ITEM_TILE_SWORD_SHOT_SPREAD, RENDER_PAL2, own_spin },
    { GS_GEAR, 0u, ART_DSPR,        12u, RENDER_PAL3, own_map },
    { GS_GEAR, 0u, ART_TINT,        GS_TINT_MAP, RENDER_PAL1, own_gmap },
    { GS_GEAR, 0u, ART_DSPR_MIRROR, 10u, RENDER_PAL3, own_compass },
    { GS_GEAR, 0u, ART_TINT_MIRROR, GS_TINT_COMPASS, RENDER_PAL1, own_gcompass },
};
#define GS_ENTRY_COUNT ((unsigned char)(sizeof k_entries / sizeof k_entries[0]))

/* ITEMS box: 4 cells a row, 2 rows; GEAR box: 2 rows of up to 8. */
#define GS_ITEM_COLS 4u
#define GS_ITEM_MAX  8u
#define GS_GEAR_MAX  16u
_Static_assert(sizeof k_entries / sizeof k_entries[0] <= GS_ITEM_MAX + GS_GEAR_MAX, "table fits");

#define ROW_HEADER     1u
#define ROW_BOX_TOP    3u
#define ROW_BOX_BOTTOM 12u
#define ROW_GEAR_TOP   13u
#define ROW_GEAR_BOTTOM 20u
#define COL_ACT_LEFT   0u
#define COL_ACT_RIGHT  16u
#define COL_ITEM_LEFT  17u
#define COL_ITEM_RIGHT 31u
#define COL_ACT_TEXT   2u
static const unsigned char k_act_rows[PAUSE_ACTION_COUNT] = { 5u, 7u, 9u, 11u };
static const unsigned char k_item_rows[2] = { 5u, 8u };     /* sprite top rows */
static const unsigned char k_letter_rows[2] = { 7u, 10u };
#define ITEM_COL0      19u   /* cells at cols 19,22,25,28 (16 px + 8 px gap) */
#define ITEM_COL_STEP  3u
static const unsigned char k_gear_rows[2] = { 15u, 18u };
#define GEAR_X0        8     /* interior px 8..247 */
#define GEAR_W         240

#define ROW_Y(r) ((short)((short)(r) * 8 - 1))

/* Owned usable entries in table order: their slots, and the count. */
static unsigned char usable_layout(unsigned char *slots)
{
    unsigned char i, n = 0u;
    for (i = 0u; i < GS_ENTRY_COUNT; ++i)
        if (k_entries[i].kind == GS_USABLE && k_entries[i].owned() && n < GS_ITEM_MAX)
            slots[n++] = k_entries[i].slot;
    return n;
}

static unsigned char cell_index(unsigned char slot, const unsigned char *slots, unsigned char n)
{
    unsigned char i;
    for (i = 0u; i < n; ++i) if (loadout_same_cell(slots[i], slot)) return i;
    return 0xFFu;
}

unsigned char gauntlet_sheet_cell(unsigned char slot, short *x, short *y)
{
    unsigned char slots[GS_ITEM_MAX], n = usable_layout(slots), p = cell_index(slot, slots, n);
    if (p == 0xFFu) return 0u;
    *x = (short)((ITEM_COL0 + (p % GS_ITEM_COLS) * ITEM_COL_STEP) * 8u);
    *y = ROW_Y(k_item_rows[p / GS_ITEM_COLS]);
    return 1u;
}

unsigned char gauntlet_sheet_row_of(unsigned char slot)
{
    unsigned char slots[GS_ITEM_MAX], n = usable_layout(slots), p = cell_index(slot, slots, n);
    return (unsigned char)(p != 0xFFu && p >= GS_ITEM_COLS);
}

static unsigned char sel(const unsigned char *slots, unsigned char n, unsigned char p)
{
    return (unsigned char)(p < n && hud_inventory_item_selectable(slots[p]));
}

unsigned char gauntlet_sheet_enter_row(unsigned char row)
{
    unsigned char slots[GS_ITEM_MAX], n = usable_layout(slots), pass, c;
    for (pass = 0u; pass < 2u; ++pass, row ^= 1u)
        for (c = 0u; c < GS_ITEM_COLS; ++c)
            if (sel(slots, n, (unsigned char)(row * GS_ITEM_COLS + c)))
                return slots[row * GS_ITEM_COLS + c];
    return 0xFFu;
}

unsigned char gauntlet_sheet_at_left_edge(unsigned char slot)
{
    unsigned char slots[GS_ITEM_MAX], n = usable_layout(slots), p = cell_index(slot, slots, n), q;
    if (p == 0xFFu || !hud_inventory_item_selectable(slot)) return 1u;
    for (q = (unsigned char)(p - p % GS_ITEM_COLS); q < p; ++q)
        if (sel(slots, n, q)) return 0u;
    return 1u;
}

/* Same rules as hud_move_inventory_item over the compact Gauntlet grid:
 * Left/Right wrap within the row, Up/Down switch rows to the aligned column,
 * else the nearest selectable one (left wins a tie). */
unsigned char gauntlet_sheet_move(unsigned char slot, unsigned char dir)
{
    unsigned char slots[GS_ITEM_MAX], n = usable_layout(slots), p = cell_index(slot, slots, n);
    unsigned char row, col, d;
    if (p == 0xFFu || !hud_inventory_item_selectable(slot)) {
        unsigned char s = gauntlet_sheet_enter_row(0u);
        return s == 0xFFu ? slot : s;
    }
    row = (unsigned char)(p - p % GS_ITEM_COLS);
    col = (unsigned char)(p % GS_ITEM_COLS);
    if (dir & 0x0Cu) {
        for (d = 1u; d <= GS_ITEM_COLS; ++d) {
            unsigned char c = (unsigned char)((col + ((dir & 0x08u) ? d : GS_ITEM_COLS - d)) % GS_ITEM_COLS);
            if (sel(slots, n, (unsigned char)(row + c))) return slots[row + c];
        }
    } else if (dir & 0x03u) {
        row = (unsigned char)(row ? 0u : GS_ITEM_COLS);
        for (d = 0u; d < GS_ITEM_COLS; ++d) {
            if (col >= d && sel(slots, n, (unsigned char)(row + col - d)))
                return slots[row + col - d];
            if (d && col + d < GS_ITEM_COLS && sel(slots, n, (unsigned char)(row + col + d)))
                return slots[row + col + d];
        }
    }
    return slot;
}

/* ---- sprites ------------------------------------------------------------ */

static void emit(short x, short y, unsigned short attr)
{
    inventory_pause_emit(x, y, RENDER_SPRITE_SIZE(1, 2), attr);
}

static unsigned short with_pal(unsigned short attr, unsigned char pal)
{
    if (pal == PAL_AUTO) return attr;
    return (unsigned short)((attr & 0x9FFFu) | ((unsigned short)pal << 13));
}

/* Draw one entry's art in the 16x16 cell at (x,y). */
static void draw_art(const GsEntry *e, short x, short y)
{
    unsigned char mode, attr8, tile;
    unsigned short a;
    switch (e->art) {
    case ART_SLOT:
        a = with_pal(inventory_pause_slot_attr(e->arg, &mode), e->pal);
        if (mode == 0u) { emit((short)(x + 4), y, a); return; }
        emit(x, y, a);
        emit((short)(x + 8), y, mode == 1u ? (unsigned short)(a | 0x0800u) : (unsigned short)(a + 2u));
        return;
    case ART_BOW_ARROW:
        if (INV(2u)) emit(x, y, inventory_pause_slot_attr(2u, &mode));
        if (INV(3u)) emit((short)(x + 8), y, inventory_pause_slot_attr(3u, &mode));
        return;
    case ART_SWORD:
        if (game_profile_is_remix() && INV(0u) >= 4u) {
            /* Master Sword: the HUD A-box art (sprite_render.c
             * set_master_sword, vertical 16x24 at x-4,y-4 of the 8x16). */
            inventory_pause_emit(x, (short)(y - 4), RENDER_SPRITE_SIZE(2, 3),
                                 RENDER_TILE_ATTR_FULL(RENDER_PAL2, 0, 0, 0, MASTER_SWORD_TILE));
            return;
        }
        tile = draw_item_icon(0u, INV(0u), &attr8);
        emit((short)(x + 4), y, enemy_render_item_sat(tile, attr8));
        return;
    case ART_SHIELD:
        /* Item slot $1F: Anim_ItemFrameTiles $56, palette value 0. */
        tile = draw_item_icon(0x1Fu, 1u, &attr8);
        emit((short)(x + 4), y, enemy_render_item_sat(tile, attr8));
        return;
    case ART_ITEM:
        emit((short)(x + 4), y, RENDER_TILE_ATTR_FULL(e->pal, 0, 0, 0, ROOMROM_ITEM_TILE_BASE + e->arg));
        return;
    case ART_ITEM_MIRROR:
        a = RENDER_TILE_ATTR_FULL(e->pal, 0, 0, 0, ROOMROM_ITEM_TILE_BASE + e->arg);
        emit(x, y, a); emit((short)(x + 8), y, (unsigned short)(a | 0x0800u));
        return;
    case ART_DSPR:
    case ART_TINT:
        a = RENDER_TILE_ATTR_FULL(e->pal, 0, 0, 0,
            (e->art == ART_DSPR ? ROOMROM_SUBSCREEN_SPRITE_TILE_BASE : GS_TINT_TILE_BASE) + e->arg);
        emit((short)(x + 4), y, a);
        return;
    default:   /* mirrored compass: right half 7 px over (inventory_render.c draw_uw_item) */
        a = RENDER_TILE_ATTR_FULL(e->pal, 0, 0, 0,
            (e->art == ART_DSPR_MIRROR ? ROOMROM_SUBSCREEN_SPRITE_TILE_BASE : GS_TINT_TILE_BASE) + e->arg);
        emit(x, y, a); emit((short)(x + 7), y, (unsigned short)(a | 0x0800u));
        return;
    }
}

void gauntlet_sheet_sprites(void)
{
    unsigned char i, n = 0u, g = 0u, ng = 0u, per_row;
    for (i = 0u; i < GS_ENTRY_COUNT; ++i)
        if (k_entries[i].kind == GS_GEAR && k_entries[i].owned()) ++ng;
    per_row = (unsigned char)((ng + 1u) / 2u);
    if (per_row < 6u) per_row = 6u;
    for (i = 0u; i < GS_ENTRY_COUNT; ++i) {
        const GsEntry *e = &k_entries[i];
        if (!e->owned()) continue;
        if (e->kind == GS_USABLE) {
            if (n >= GS_ITEM_MAX) continue;
            draw_art(e, (short)((ITEM_COL0 + (n % GS_ITEM_COLS) * ITEM_COL_STEP) * 8u),
                     ROW_Y(k_item_rows[n / GS_ITEM_COLS]));
            ++n;
        } else {
            short step = (short)(GEAR_W / per_row);
            if (g >= 2u * per_row) continue;
            draw_art(e, (short)(GEAR_X0 + (step - 16) / 2 + step * (g % per_row)),
                     ROW_Y(k_gear_rows[g / per_row]));
            ++g;
        }
    }
}

/* ---- background --------------------------------------------------------- */

static void text(unsigned short *c, unsigned char col, const char *s, unsigned char sp)
{
    while (*s && col < 32u) c[col++] = inventory_pause_glyph(*s++, sp);
}

/* One row of a box spanning cols l..r, rows t..b, with an optional title. */
static void box_row(unsigned short *c, unsigned char row, unsigned char t, unsigned char b,
                    unsigned char l, unsigned char r, const char *title)
{
    unsigned char i;
    if (row < t || row > b) return;
    if (row == t || row == b) {
        c[l] = inventory_pause_tile(row == t ? 0x69u : 0x6Eu, 0u);
        c[r] = inventory_pause_tile(row == t ? 0x6Bu : 0x6Du, 0u);
        for (i = (unsigned char)(l + 1u); i < r; ++i) c[i] = inventory_pause_tile(0x6Au, 0u);
        if (row == t && title) {
            c[l + 1u] = inventory_pause_glyph(' ', 0u);
            text(c, (unsigned char)(l + 2u), title, 1u);
            for (i = (unsigned char)(l + 2u); title[i - l - 2u]; ++i) {}
            c[i] = inventory_pause_glyph(' ', 0u);
        }
        return;
    }
    c[l] = inventory_pause_tile(0x6Cu, 0u);
    c[r] = inventory_pause_tile(0x6Cu, 0u);
}

static void letter(unsigned short *c, unsigned char row, unsigned char slot,
                   unsigned char off, unsigned char glyph)
{
    unsigned char slots[GS_ITEM_MAX], n = usable_layout(slots), p = cell_index(slot, slots, n);
    if (p == 0xFFu || !hud_inventory_item_selectable(slot) ||
        k_letter_rows[p / GS_ITEM_COLS] != row) return;
    c[ITEM_COL0 + (p % GS_ITEM_COLS) * ITEM_COL_STEP + off] = inventory_pause_tile(glyph, 1u);
}

void gauntlet_sheet_row(unsigned char row, unsigned short *c)
{
    unsigned char i;
    for (i = 0u; i < 32u; ++i) c[i] = inventory_pause_glyph(' ', 0u);
    if (row == ROW_HEADER) {
        char seed[9];
        const unsigned char f = gg_floor_number();
        text(c, 1u, "FLOOR", 1u);
        c[7] = inventory_pause_glyph((char)('0' + (f % 10u)), 1u);
        if (gg_seed_text(seed)) { text(c, 18u, "SEED", 1u); text(c, 23u, seed, 1u); }
        return;
    }
    box_row(c, row, ROW_BOX_TOP, ROW_BOX_BOTTOM, COL_ACT_LEFT, COL_ACT_RIGHT, 0);
    box_row(c, row, ROW_BOX_TOP, ROW_BOX_BOTTOM, COL_ITEM_LEFT, COL_ITEM_RIGHT, "ITEMS");
    box_row(c, row, ROW_GEAR_TOP, ROW_GEAR_BOTTOM, 0u, 31u, "GEAR");
    for (i = 0u; i < PAUSE_ACTION_COUNT; ++i)
        if (row == k_act_rows[i]) {
            unsigned char focused;
            const char *s = pause_actions_label(i, &focused);
            text(c, COL_ACT_TEXT, s, focused);
        }
    if (row == k_letter_rows[0] || row == k_letter_rows[1]) {
        if (game_profile_is_remix()) {
            const unsigned char b = F_ram_0656, cs = loadout_c_slot();
            letter(c, row, b, 0u, 0x0Bu);
            if (cs != LOADOUT_SLOT_NONE && !loadout_same_cell(cs, b)) letter(c, row, cs, 1u, 0x0Cu);
        }
    }
}
