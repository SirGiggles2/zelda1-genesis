/* NES source: Z_01.asm:FormatHeartsInTextBuf / FormatStatusBarText.
 * Drained C: hud_dispatch.c:hud_format_status_bar_text.
 * Coverage: PARTIAL (Original counters/hearts; map/equipment ownership pending).
 * Stance: EXTEND. Render native formatting and observe native changes. */
/* Phase 12.2 SGDK-1 cleanup: route VDP_setTileMapXY/VDP_clearTileMapRect
 * through render_set_window_word / render_clear_window_rect adapter. */
#include "hud_runtime.h"
#include "platform_abi.h"
#include "../world/render/ow_render.h"  /* Phase 12.2 promoted */
#include "render_abi.h"
#include "../../../engine/src/vram_layout.h"
#include "../../state/save_game.h"
#include "../../state/game_profile.h"
#include "../../state/loadout.h"
#include "../world/render/redux_chr.h"

/* NES source: Redux automap.asm:RenderMapTile, move_maps.asm.
 * Drained C: hud_runtime.c:draw_hud_dynamic_parts / apply_transfer_macro.
 * Coverage: PARTIAL(OW discovery map; dungeon/pause consumers separate).
 * Stance: EXTEND. 1320..1351 lies between compass1318..1319 and lift1376. */
#include "../world/render/resident_art_map.h"
_Static_assert(REDUX_DISCOVERY_TILE_BASE >= ROOMROM_COMPASS_TILE_BASE + ROOMROM_COMPASS_TILE_COUNT &&
               REDUX_DISCOVERY_TILE_BASE + 32u <= ROOMROM_LINK_LIFT_TILE_BASE,
               "Redux discovery map must fit the protected compass/lift gap");
_Static_assert(REDUX_LIFE_DASH_TILE >= REDUX_DISCOVERY_TILE_BASE + 32u &&
               REDUX_LIFE_DASH_TILE + 1u <= ROOMROM_LINK_LIFT_TILE_BASE,
               "Redux LIFE glyph must fit after discovery map and before lift");
/* Remix green HUD rupee (user 2026-10-29): the $F7 icon remapped onto the
 * PAL3 green-rupee entries 13..15 (world/render/green_rupee.h). Original
 * keeps the NES sub-pal 1 atlas tile. */
_Static_assert(REMIX_GREEN_RUPEE_HUD_TILE >= REDUX_LIFE_DASH_TILE + 1u &&
               REMIX_GREEN_RUPEE_HUD_TILE + 1u <= ROOMROM_LINK_LIFT_TILE_BASE,
               "Remix HUD rupee must fit after LIFE glyph and before lift");
extern const unsigned char core_redux_automap_chr[1024];
static unsigned char s_discovery_quadrants[32];
/* T-172: discovery generation the OW map quadrants were last built from. */
static unsigned char s_ow_map_gen;
static unsigned char s_ow_map_valid;
/* T-172: Redux dungeon visit map scanned since the last forced draw, map
 * ownership change, map cue or room entry (s_redux_map_room). */
static unsigned char s_redux_map_valid;
static unsigned char s_redux_map_room;
#include "../../../engine/src/bg_sparse_chr.h"  /* Phase J: sparse atlas + LUT */
#include "../../state/inventory.h"
/* P4c: atlas header included for named constant reference and future
 * ATLAS_ASSERT_SIZE hooks.
 *
 * hud_chr.h provides ROOMROM_ATLAS_HUD_HUD_*_OFFSET byte-offset constants
 * into the roomrom_atlas_hud blob and W_HUD_x/H_HUD_x dispatch defines.
 *
 * Migration gap: this renderer addresses HUD content as raw NES BG tile IDs
 * (e.g., TILE_FULL_HEART = 0xF2u) passed to hud_word() which calls
 * ROOMROM_BG_TILE_BASE_PAL(pal) + raw_tile.  The atlas hud_chr offsets are
 * atlas-blob-local indices (heart_full at byte 0, digit_0 at byte 96, etc.)
 * and do NOT correspond to NES BG tile IDs.  The roomrom_atlas_hud blob is
 * also not currently uploaded to VRAM -- HUD content is sourced from the
 * expanded BG CHR bank which already contains NES BG tiles at their native
 * NES tile-ID positions.
 *
 * Additionally, hud_chr.h W_HUD_x/H_HUD_x dispatch defines describe sprite
 * SPRITE_SIZE widths, but this renderer uses VDP_setTileMapXY (BG tile maps),
 * not VDP_setSpriteFull.  ATLAS_ASSERT_SIZE has nothing to verify here.
 *
 * TODO(Phase-4c / Phase 6): once the HUD CHR upload path is reworked to
 * source tiles from roomrom_atlas_hud rather than the expanded BG bank:
 *   1. Replace raw tile-ID literals with
 *      ROOMROM_ATLAS_HUD_HUD_<NAME>_OFFSET / 32
 *      (after confirming NES tile IDs match atlas byte ordering).
 *   2. Add ATLAS_ASSERT_SIZE-equivalent BG-tile checks (need a new
 *      ATLAS_ASSERT_BG_TILE macro for tile-map rather than sprite use). */
#include "atlas/hud_chr.h"
#include "../room/room_dispatch.h"
#include "../gauntlet/gauntlet_runtime.h" /* compass marks, Golden Compass */
#include "../world/bg_palette.h"   /* T-443 mark colours */
#include "hud_dispatch.h"   /* T2.3: hud_format_status_bar_text mirror */
#include "heart_container_anim.h"   /* T2.7: 3-frame scale-up on pickup */
#include "../world/render/sprite_render.h" /* NES $3E position dots */

#define HUD_TILE_SPACE  0x24u
#define TILE_DASH       0x62u
#define TILE_LOW_X      0x21u
#define TILE_FULL_HEART 0xF2u
#define TILE_HALF_HEART 0xF3u
#define TILE_EMPTY_HEART 0xF4u
#define TILE_GRAY_MAP   0xF5u
#define TILE_REDUX_HEART_OUTLINE 0x50u
#define TILE_ORIGINAL_MAP_MARKER 0x51u
#define TILE_REDUX_HEART_FILL    0x52u
#define COMMON_BG_CHR_OFFSET     (112u * 32u)
#define COMMON_MISC_CHR_OFFSET   (224u * 32u)
#define COMMON_MISC_TILE_BASE    0xF2u
#define REDUX_AUTOMAP_TILE_BASE  0x30u
#define REDUX_AUTOMAP_TILE_COUNT 32u

static unsigned char s_hud_pal[ROOMROM_HUD_ROWS][ROOMROM_ROOM_COLS];

/* Phase 6 Task 6.10.6 (Step A): cached HUD identity so the per-frame
 * dynamic refresh knows where to paint counts/hearts without re-running
 * the static transfer macro. Forward-declared here so T6.5 marker
 * refresh (defined above roomrom_hud_draw) can read it. */
static unsigned char s_hud_id_cached = 0xFFu;
static unsigned char s_last_room_id_cached = 0u;
static unsigned char s_last_is_uw_cached = 0u;

static const unsigned char s_hud_custom_chr[96] = {
    0x01,0x10,0x01,0x10,
    0x10,0x01,0x10,0x01,
    0x10,0x00,0x00,0x01,
    0x10,0x00,0x00,0x01,
    0x01,0x00,0x00,0x10,
    0x00,0x10,0x01,0x00,
    0x00,0x01,0x10,0x00,
    0x00,0x00,0x00,0x00,

    0x00,0x00,0x00,0x00,
    0x00,0x01,0x10,0x00,
    0x00,0x13,0x31,0x00,
    0x01,0x33,0x33,0x10,
    0x00,0x13,0x31,0x00,
    0x00,0x01,0x10,0x00,
    0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,

    0x00,0x00,0x00,0x00,
    0x01,0x10,0x01,0x10,
    0x01,0x11,0x11,0x10,
    0x01,0x11,0x11,0x10,
    0x00,0x11,0x11,0x00,
    0x00,0x01,0x10,0x00,
    0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00
};

/* NES Zelda overworld HUD, captured from live NES at room $77.
 * NT cols 2-9 rows 3-6: 8x4 gray map block (tile $F5).
 * NT col 11-13 rows 3,5,6: rupee/key/bomb count (icon, 'X', digit).
 * NT col 15-20 rows 3-6: B/A item slot frames.
 * NT col 23-28 row 3: "-LIFE-" header.
 * NT col 22-24 row 6: 3 full hearts. */
static const unsigned char s_original_hud_macro[] = {
    /* Attribute table $23C0..$23CF - matches NES exactly. */
    0x23,0xC0,0x10,
    0x00,0x00,0x40,0x00,0x00,0x44,0x55,0x55,
    0x00,0x00,0x04,0x00,0x00,0x44,0x55,0x55,

    /* Row 3: gray map row 0, rupee count, B/A box top, -LIFE- */
    0x20,0x62,0x08, TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,
                    TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,
    0x20,0x6B,0x03, 0xF7,TILE_LOW_X,0x00,
    0x20,0x6F,0x06, 0x69,0x0A,0x6B,0x69,0x0B,0x6B,
    0x20,0x77,0x06, TILE_DASH,0x15,0x12,0x0F,0x0E,TILE_DASH,

    /* Row 4: gray map row 1, B/A vertical edges */
    0x20,0x82,0x08, TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,
                    TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,
    0x20,0x8F,0x01, 0x6C,
    0x20,0x91,0x01, 0x6C,
    0x20,0x92,0x01, 0x6C,
    0x20,0x94,0x01, 0x6C,

    /* Row 5: gray map row 2, key count, B/A vertical edges */
    0x20,0xA2,0x08, TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,
                    TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,
    0x20,0xAB,0x03, 0xF9,TILE_LOW_X,0x00,
    0x20,0xAF,0x01, 0x6C,
    0x20,0xB1,0x01, 0x6C,
    0x20,0xB2,0x01, 0x6C,
    0x20,0xB4,0x01, 0x6C,

    /* Row 6: gray map row 3, bomb count, B/A box bottom, hearts */
    0x20,0xC2,0x08, TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,
                    TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,TILE_GRAY_MAP,
    0x20,0xCB,0x03, 0x61,TILE_LOW_X,0x00,
    0x20,0xCF,0x06, 0x6E,0x6A,0x6D,0x6E,0x6A,0x6D,
    0x20,0xD6,0x03, TILE_FULL_HEART,TILE_FULL_HEART,TILE_FULL_HEART,
    0xFF
};

static const unsigned char s_redux_ow_hud_macro[] = {
    0x23,0xC0,0x10,
    0xC0,0xFF,0x70,0x00,0x00,0x00,0x55,0x55,
    0xC0,0xAF,0x3A,0x00,0x00,0x00,0x55,0x55,

    0x20,0x62,0x08, 0x30,0x31,0x32,0x33,0x34,0x35,0x36,0x37,
    0x20,0x82,0x08, 0x38,0x39,0x3A,0x3B,0x3C,0x3D,0x3E,0x3F,
    0x20,0xA2,0x08, 0x40,0x41,0x42,0x43,0x44,0x45,0x46,0x47,
    0x20,0xC2,0x08, 0x48,0x49,0x4A,0x4B,0x4C,0x4D,0x4E,0x4F,

    0x20,0x6F,0x09, 0x69,0x0A,0x6B,0x69,0x0B,0x6B,0x69,0x0C,0x6B,
    0x20,0x78,0x06, 0x2F,0x15,0x12,0x0F,0x0E,0x2F,
    0x20,0xCF,0x09, 0x6E,0x6A,0x6D,0x6E,0x6A,0x6D,0x6E,0x6A,0x6D,
    0x20,0x8F,0xC2, 0x6C,
    0x20,0x91,0xC2, 0x6C,
    0x20,0x92,0xC2, 0x6C,
    0x20,0x94,0xC2, 0x6C,
    0x20,0x95,0xC2, 0x6C,
    0x20,0x97,0xC2, 0x6C,
    0x20,0x6B,0x84, 0xF7,0xF9,0x65,0x61,
    0xFF
};

static const unsigned char s_redux_uw_hud_macro[] = {
    0x23,0xC0,0x10,
    0x00,0x00,0x40,0x00,0x00,0x00,0x55,0x55,
    0x00,0x00,0x04,0x00,0x00,0x00,0x55,0x55,

    0x20,0x6F,0x09, 0x69,0x0A,0x6B,0x69,0x0B,0x6B,0x69,0x0C,0x6B,
    0x20,0x78,0x06, 0x2F,0x15,0x12,0x0F,0x0E,0x2F,
    0x20,0xCF,0x09, 0x6E,0x6A,0x6D,0x6E,0x6A,0x6D,0x6E,0x6A,0x6D,
    0x20,0x8F,0xC2, 0x6C,
    0x20,0x91,0xC2, 0x6C,
    0x20,0x92,0xC2, 0x6C,
    0x20,0x94,0xC2, 0x6C,
    0x20,0x95,0xC2, 0x6C,
    0x20,0x97,0xC2, 0x6C,
    0x20,0x6B,0x84, 0xF7,0xF9,0x65,0x61,
    0xFF
};

static unsigned short hud_word(unsigned char raw_tile, unsigned char pal)
{
    if (raw_tile == 0x2Fu && pal == 1u && game_profile_is_remix())
        return (unsigned short)(0x8000u | REDUX_LIFE_DASH_TILE);
    if (raw_tile == 0xF7u && game_profile_is_remix())
        return (unsigned short)(0x8000u | 0x6000u | REMIX_GREEN_RUPEE_HUD_TILE);
    /* Phase J (2026-05-18): sparse atlas LUT lookup. HUD tiles are
     * force-included in gen_bg_sparse.py per §36.1 MF2 (HUD rows not
     * covered by room nametable audit). Sentinel 0xFFFF (combo not
     * force-included) -> tile 0 blank fallback. */
    unsigned short slot = bg_sparse_tile_lut[raw_tile][pal & 0x03u];
    unsigned short tile = (slot == 0xFFFFu)
        ? ROOMROM_BLANK_TILE
        : (unsigned short)(ROOMROM_BG_TILE_BASE + slot);
    /* Phase 12.2 SGDK-1 cleanup: inline TILE_ATTR_FULL(PAL0, 1, 0, 0, tile).
     * Format: priority<<15 | palette<<13 | vflip<<12 | hflip<<11 | tile_index.
     * PAL0=0, priority=1 -> 0x8000; vflip=hflip=0. */
    return (unsigned short)(0x8000u | tile);
}

/* V2.4k (2026-05-26): HUD position mode toggle.
 *   bottom=0 (default): HUD at TOP (NES gameplay layout).
 *     HUD_WIN_ROW_BASE = 0 + VDP_setWindowOnTop(ROOMROM_HUD_ROWS).
 *   bottom=1 (inventory pause): the 224-line NES capture places the
 *     visible HUD eight pixels lower than the original seven-row window.
 *     Expose six rows at the bottom and draw from tile row 22; the seventh
 *     HUD row is outside the visible 28-row viewport.
 * Toggle via roomrom_hud_set_bottom_mode() — clears old position +
 * redraws at new offset. */
static unsigned char s_hud_bottom = 0u;
static unsigned char s_hud_force = 1u;
/* Replaces 448 of the 512 RAM bytes freed by the invariant sprite
 * attribute table. Identity is the final tile/priority/palette word and
 * the logical Window cell. Rebuild/invalidation forces all writes. */
static unsigned short s_hud_words[ROOMROM_HUD_ROWS * ROOMROM_ROOM_COLS];
/* T-172: bumped by every change to displayed HUD words, retained HUD
 * palettes, forced redraws, window clears and position. Equal epoch + clean
 * cache means reapplying an identical NT0 HUD record set writes nothing. */
static unsigned char s_hud_epoch;
#define HUD_DIRTY() (++s_hud_epoch)
#define HUD_PAUSE_WINDOW_ROWS (ROOMROM_HUD_ROWS - 1u)
#define HUD_WIN_ROW_BASE  (s_hud_bottom ? (28u - HUD_PAUSE_WINDOW_ROWS) : 0u)

static void hud_window_word(unsigned short col, unsigned short row, unsigned short word)
{
    const unsigned short logical_row = (unsigned short)(row - HUD_WIN_ROW_BASE);
    if (col < ROOMROM_ROOM_COLS && logical_row < ROOMROM_HUD_ROWS) {
        unsigned short *const cached = &s_hud_words[logical_row * ROOMROM_ROOM_COLS + col];
        if (!s_hud_force && *cached == word) return;
        *cached = word;
    }
    HUD_DIRTY();
    render_set_window_word(col, row, word);
}

/* T-261: boss name + combined bar in HUD row 6, which the status bar
 * leaves blank in every layout (live window dump, Remix boss rooms).
 * Used only when an encounter's sprites do not fit the 64-entry SAT.
 * The pause layout shows six rows from the bottom; row 6 is off screen
 * there, so it is left alone. */
void roomrom_hud_boss_strip_word(unsigned char col, unsigned short word)
{
    if (s_hud_bottom || col >= ROOMROM_ROOM_COLS) return;
    hud_window_word(col, (unsigned short)(HUD_WIN_ROW_BASE + 6u), word);
}

static void draw_hud_tile(unsigned char col, unsigned char row,
                          unsigned char raw_tile, unsigned char pal)
{
    if (col >= ROOMROM_ROOM_COLS || row >= ROOMROM_HUD_ROWS)
        return;
    hud_window_word(col,
                           (unsigned short)(HUD_WIN_ROW_BASE + row),
                           hud_word(raw_tile, pal));
}

static void draw_hud_tile_b(unsigned char col, unsigned char row,
                            unsigned char raw_tile, unsigned char pal)
{
    (void)col;
    (void)row;
    (void)raw_tile;
    (void)pal;
    /* PR-2c: BG_B shares BG_A's $C000 scroll surface. HUD lives on WINDOW;
     * writing BG_B HUD shadows would erase wrapped room rows after vertical
     * scrolls. */
}

static void draw_hud_tile_attr(unsigned char col, unsigned char row,
                               unsigned char raw_tile)
{
    draw_hud_tile(col, row, raw_tile, s_hud_pal[row][col]);
}

/* NES source: TransferTileBuf keeps the NT0 status-bar attributes.
 * Drained C: existing HUD cell renderer / native transfer decoder.
 * Coverage: FULL Redux NT0 HUD transfer cells; Stance: EXTEND.
 * HUD records belong to Window, with its retained cell palette. */
void roomrom_hud_transfer_tile(unsigned char col, unsigned char row, unsigned char tile)
{
    if (col < 32u && row >= 1u && row <= ROOMROM_HUD_ROWS)
        draw_hud_tile_attr(col, (unsigned char)(row - 1u), tile);
}

/* NES source: Z_06 TransferTileBuf applying Z_01 FormatStatusBarText NT0 records.
 * Drained C: roomrom_hud_transfer_tile per cell (transfer_buf_drain.c caller).
 * Coverage: FULL Redux NT0 HUD records wholly inside rows 1..7, cols 0..31.
 * Stance: EXTEND. Same cells, order, retained palette and Window words as the
 * per-cell path; one bounded loop instead of the LTO-expanded generic emitter
 * (T-172: ~550 68K cycles per cell, almost all ending in word-cache hits).
 * Caller has clamped count to the available payload. */
__attribute__((noinline))
void roomrom_hud_transfer_record(unsigned char col, unsigned char row,
                                 unsigned char count, unsigned char vertical,
                                 unsigned char repeat, const unsigned char *tiles)
{
    /* Own register allocation (LTO inlining into emit_nametable_record
     * spilled every loop value to the stack). Pointer walk per cell. */
    const unsigned short base = HUD_WIN_ROW_BASE;
    const unsigned char force = s_hud_force;
    const unsigned short stride = vertical ? ROOMROM_ROOM_COLS : 1u;
    const unsigned short tile_step = repeat ? 0u : 1u;
    unsigned short r = (unsigned short)(row - 1u);
    unsigned short c = col;
    const unsigned short cell0 = (unsigned short)(r * ROOMROM_ROOM_COLS + c);
    const unsigned char *pal = &s_hud_pal[0][0] + cell0;
    unsigned short *cached = &s_hud_words[cell0];
    while (count--) {
        const unsigned short word = hud_word(*tiles, *pal);
        if (force || *cached != word) {
            *cached = word;
            render_set_window_word(c, (unsigned short)(base + r), word);
        }
        tiles += tile_step;
        pal += stride;
        cached += stride;
        if (vertical) ++r;
        else ++c;
    }
}

unsigned char roomrom_hud_cache_epoch(void)
{
    return s_hud_epoch;
}

unsigned char roomrom_hud_cache_clean(void)
{
    return (unsigned char)!s_hud_force;
}

static void clear_hud_pal(void)
{
    unsigned char row, col;
    for (row = 0; row < ROOMROM_HUD_ROWS; row++) {
        for (col = 0; col < ROOMROM_ROOM_COLS; col++)
            s_hud_pal[row][col] = 0;
    }
    HUD_DIRTY();
}

static void clear_hud_b(void)
{
    /* PR-2c: BG_B mirrors BG_A at $C000, so this must not clear rows 0..6.
     * Those rows are live bottom-room rows after an upward vertical scroll. */
}

/* T-118: set by any window rebuild; see the HUD draw cache below. */
/* T-118: 1 while the window holds a complete HUD for s_hud_id_cached /
 * s_last_is_uw_cached; cleared by every window clear and by
 * roomrom_hud_invalidate (outside window writers). */
static unsigned char s_hud_built = 0u;
static unsigned char s_hud_level_cached = 0xFFu;   /* CurLevel $10 at build */

/* T-261: bumped when window contents are wiped or moved, so the boss strip
 * knows to redraw (the per-word epoch changes on every HUD update). */
unsigned char g_hud_clear_gen;
unsigned char roomrom_hud_clear_gen(void) { return g_hud_clear_gen; }

static void clear_hud_window(void)
{
    ++g_hud_clear_gen;
    s_hud_force = 1u; HUD_DIRTY();
    s_hud_built = 0u;
    render_clear_window_rect(0, (unsigned short)HUD_WIN_ROW_BASE,
                              ROOMROM_ROOM_COLS, ROOMROM_HUD_ROWS);
}

static void apply_attr_byte(unsigned char attr_offset, unsigned char attr)
{
    unsigned char nt_row_base = (unsigned char)((attr_offset >> 3) << 2);
    unsigned char col_base = (unsigned char)((attr_offset & 0x07) << 2);
    unsigned char q;

    for (q = 0; q < 4; q++) {
        unsigned char pal = (unsigned char)((attr >> (q << 1)) & 0x03);
        unsigned char q_col = (unsigned char)(col_base + ((q & 1u) << 1));
        unsigned char q_nt_row = (unsigned char)(nt_row_base + ((q >> 1) << 1));
        unsigned char dy, dx;
        for (dy = 0; dy < 2; dy++) {
            unsigned char nt_row = (unsigned char)(q_nt_row + dy);
            if (nt_row == 0 || nt_row > ROOMROM_HUD_ROWS)
                continue;
            for (dx = 0; dx < 2; dx++) {
                unsigned char col = (unsigned char)(q_col + dx);
                if (col < ROOMROM_ROOM_COLS) {
                    s_hud_pal[nt_row - 1u][col] = pal;
                    HUD_DIRTY();
                }
            }
        }
    }
}

static void apply_transfer_macro(const unsigned char *macro, signed char col_bias)
{
    unsigned short i = 0;
    while (macro[i] != 0xFF) {
        unsigned short addr = (unsigned short)(((unsigned short)macro[i] << 8) | macro[i + 1]);
        unsigned char spec = macro[i + 2];
        unsigned char len = (unsigned char)(spec & 0x3Fu);
        unsigned char vertical = (unsigned char)(spec & 0x80u);
        unsigned char repeat = (unsigned char)(spec & 0x40u);
        unsigned char n;
        i += 3;

        if (addr >= 0x23C0u && addr < 0x2400u) {
            unsigned char attr_offset = (unsigned char)(addr - 0x23C0u);
            for (n = 0; n < len; n++)
                apply_attr_byte((unsigned char)(attr_offset + n), macro[i + n]);
            i += len;
            continue;
        }

        if (addr >= 0x2000u && addr < 0x23C0u) {
            unsigned char nt_row = (unsigned char)((addr - 0x2000u) >> 5);
            unsigned char col = (unsigned char)(((addr - 0x2000u) +
                                                (unsigned char)col_bias) & 0x1Fu);
            for (n = 0; n < len; n++) {
                unsigned char raw_tile = repeat ? macro[i] : macro[i + n];
                if (nt_row > 0 && nt_row <= ROOMROM_HUD_ROWS)
                    draw_hud_tile_attr(col, (unsigned char)(nt_row - 1u), raw_tile);
                if (vertical)
                    nt_row++;
                else
                    col++;
            }
            i += repeat ? 1u : len;
        } else {
            i += repeat ? 1u : len;
        }
    }
}

/* Phase 6 Task 6.10.6 (Step A): live-read HUD count cell.
 * NES Z_01.asm:2922 FormatDecimalCountByte format: 123 -> "123",
 * 23 -> "X23", 3 -> "X3 ". Three cells at col, col+1, col+2: hundreds /
 * tens / ones, with the 'X' (TILE_LOW_X) replacing the hundreds cell when
 * value < 100, and a trailing space when value < 10 (single low digit
 * shifted left into tens, ones blanked).
 *
 * NES is byte-wide (0..255) for each count. engine widens rupees to
 * 16-bit; clamp display to 999 so the 3-digit window stays legal. */
/* T-118: HUD draw cache. A full HUD draw sets s_hud_force; incremental
 * refreshes (every inventory/heart change during play) then write only the
 * count cells and heart tiles whose value changed. Each VDP tile write here
 * costs ~2 scanlines of 68000 time, and the old full refresh (counts +
 * 16 heart tiles) cost ~60 lines, dropping frames in busy rooms. */
static unsigned short s_count_drawn[4];   /* HUD rows 2..5 at col 12 */
/* T-132: NES fills the counts and hearts only in mode 5
 * (UpdateHeartsAndRupees); level entry (modes 3/4) shows them blank. */
static unsigned char s_hud_counts_hidden;
static unsigned char s_heart_drawn[16];
static unsigned char s_heart_row_valid;
static unsigned char s_heart_row_values, s_heart_row_partial;
static unsigned char s_heart_row_hidden, s_heart_row_col, s_heart_row_row;

static void draw_count_cell(unsigned short value, unsigned char col,
                            unsigned char row, unsigned char pal)
{
    unsigned short v = (value > 999u) ? 999u : value;
    if (col == 12u && row >= 2u && row <= 5u) {
        unsigned short key = (unsigned short)(v | ((unsigned short)pal << 12));
        if (!s_hud_force && s_count_drawn[row - 2u] == key) return;
        s_count_drawn[row - 2u] = key;
    }
    unsigned char hundreds = (unsigned char)(v / 100u);
    unsigned char tens     = (unsigned char)((v / 10u) % 10u);
    unsigned char ones     = (unsigned char)(v % 10u);
    unsigned char tile_h, tile_t, tile_o;
    const unsigned char low_x = s_hud_id_cached == ROOMROM_MAP_REDUX ? 0x62u : TILE_LOW_X;

    if (hundreds != 0u) {
        tile_h = hundreds;
        tile_t = tens;
        tile_o = ones;
    } else if (tens != 0u) {
        tile_h = low_x;
        tile_t = tens;
        tile_o = ones;
    } else {
        tile_h = low_x;
        tile_t = ones;
        tile_o = HUD_TILE_SPACE;
    }
    draw_hud_tile(col,                       row, tile_h, pal);
    draw_hud_tile((unsigned char)(col + 1u), row, tile_t, pal);
    draw_hud_tile((unsigned char)(col + 2u), row, tile_o, pal);
}

/* Phase 6 Task 6.11 (Step A): live heart row. NES paints up to 16
 * hearts across NT row 5 (hearts 9..16, overflow) and row 6
 * (hearts 1..8). Cols 22..29 = 8 slots per row. Single 8x8 tile per
 * heart (NES $F2 full / $F3 half / $F4 empty).
 *
 * heart_values: hi=max, lo=cur. heart_partial: 0 -> empty, nonzero ->
 * half. NES Z1 max heart cap = $0F (16). Probe shows $99 (9 max / 9
 * cur) — without the expansion below this clamped at 3 visible. */
static void draw_hearts_row(unsigned char col, unsigned char row,
                            unsigned char hud_id)
{
    unsigned char i;
    const unsigned char hearts = F_ram_066F_R;
    const unsigned char partial = F_ram_0670_R;
    /* NES source: Z_01 FormatHeartsInTextBuf; drain: hud_heart_tile.
     * Coverage: FULL Original row inputs; Stance: EXTEND draw cache.
     * T-172 busy ladder profile: 338 instructions for an unchanged row.
     * Keep transfer cadence, force redraws and Redux's frame animation;
     * only avoid recalculating the same sixteen Original tile choices. */
    if (hud_id != ROOMROM_MAP_REDUX) {
        if (!s_hud_force && s_heart_row_valid &&
            s_heart_row_values == hearts && s_heart_row_partial == partial &&
            s_heart_row_hidden == s_hud_counts_hidden &&
            s_heart_row_col == col && s_heart_row_row == row) return;
        s_heart_row_valid = 1u;
        s_heart_row_values = hearts;
        s_heart_row_partial = partial;
        s_heart_row_hidden = s_hud_counts_hidden;
        s_heart_row_col = col;
        s_heart_row_row = row;
    } else {
        s_heart_row_valid = 0u;
    }
    /* Shared native tile choice; no transfer-buffer or scratch writes.
     * T-172: hud_heart_tile(hearts, partial, i) evaluated in line: the
     * filled count, last index and the partial heart's tile are the same
     * for all sixteen slots (one call pair per slot cost ~37k master clocks
     * of the Redux heart-change tick). The container animation override is
     * consulted only while it runs (it returns the tile unchanged
     * otherwise). */
    const unsigned char whole = (unsigned char)(hearts & 15u);
    const unsigned char last = hearts ? (unsigned char)(hearts >> 4) : 0xFFu;
    const unsigned char part_tile = !partial ? 0x66u :
        game_profile_is_remix() ?
            (partial >= 0xC0u ? 0xF2u : (unsigned char)(0x50u + (partial >> 6))) :
            (partial >= 0x80u ? 0xF2u : 0x65u);
    const unsigned char anim = (unsigned char)(hud_id == ROOMROM_MAP_REDUX &&
                                               hud_heart_container_anim_active());
    for (i = 0u; i < 16u; ++i) {
        unsigned char top = (i >= 8u);
        unsigned char x = (unsigned char)(col + (i & 7u));
        /* Redux move_maps/FormatHearts transfers first eight at NT2082,
         * then overflow at20A2. Original keeps its opposite row order. */
        unsigned char y = hud_id == ROOMROM_MAP_REDUX ?
                          (unsigned char)(row + top) : (unsigned char)(row - top);
        unsigned char tile = (s_hud_counts_hidden || last == 0xFFu || i > last) ? HUD_TILE_SPACE :
                             i < whole ? 0xF2u : i > whole ? 0x66u : part_tile;
        if (anim)
            tile = hud_heart_container_anim_override_tile(i, tile);
        if (!s_hud_force && s_heart_drawn[i] == tile) continue;
        s_heart_drawn[i] = tile;
        if (hud_id == ROOMROM_MAP_REDUX) {
            draw_hud_tile_b(x, y, tile == HUD_TILE_SPACE ? HUD_TILE_SPACE :
                            TILE_REDUX_HEART_OUTLINE, 0);
        }
        draw_hud_tile(x, y, tile, 1);
    }
}

/* NES source: Redux rupee.asm:UpdateRupee; arrows.asm; Z_01:FormatStatusBarText.
 * Drained C: hud_runtime.c:draw_status_counts_redux / draw_count_cell.
 * Coverage: PARTIAL (native counter display; resource transactions/saves T-291).
 * Stance: EXTEND existing Window renderer and incremental cache owner. */
static void draw_status_counts_redux(void)
{
    const unsigned char decimal = F_ram_067A_R;
    const unsigned char hundreds = F_ram_067B_R;
    const unsigned short rupees = (unsigned short)(hundreds * 100u +
        (decimal >> 4) * 10u + (decimal & 15u));
    /* The source keeps a tens zero below ten (x09), except zero is x0_. */
    if (s_hud_force || s_count_drawn[0] != rupees) {
        s_count_drawn[0] = rupees;
        draw_hud_tile(12u, 2u, hundreds ? hundreds : 0x62u, 0u);
        draw_hud_tile(13u, 2u, (unsigned char)(decimal >> 4), 0u);
        draw_hud_tile(14u, 2u, rupees ? (decimal & 15u) : HUD_TILE_SPACE, 0u);
    }
    if (F_ram_0664_R) {
        if (s_hud_force || s_count_drawn[1] != 0x0FFFu) {
            s_count_drawn[1] = 0x0FFFu;
            draw_hud_tile(12u, 3u, 0x62u, 0u);
            draw_hud_tile(13u, 3u, 0x64u, 0u);
            draw_hud_tile(14u, 3u, HUD_TILE_SPACE, 0u);
        }
    } else draw_count_cell(F_ram_066E_R2, 12u, 3u, 0u);
    draw_count_cell(F_ram_0677_R, 12u, 4u, 0u);
    draw_count_cell(F_ram_0658_R2, 12u, 5u, 0u);
}

/* Original HUD count strip mirrors NES rows 3/5/6 = HUD rows 2/4/5. The
 * static macro paints icon at col 11 + "X 0 " at cols 12..14. We overlay
 * the live 3-digit count at cols 12..14, leaving the icon untouched. */
static void draw_status_counts_original(void)
{
    if (s_hud_counts_hidden) {
        unsigned char r, k;
        static const unsigned char rows[3] = { 2u, 4u, 5u };
        for (r = 0u; r < 3u; ++r) {
            if (!s_hud_force && s_count_drawn[rows[r] - 2u] == 0xFFFFu) continue;
            s_count_drawn[rows[r] - 2u] = 0xFFFFu;
            for (k = 0u; k < 3u; ++k)
                draw_hud_tile((unsigned char)(12u + k), rows[r], HUD_TILE_SPACE, 0u);
        }
        return;
    }
    draw_count_cell(F_ram_066D_R2,                12u, 2u, 0u);
    if (F_ram_0664_R) {
        /* Magic key "XA": cache it as an out-of-range count value. */
        if (s_hud_force || s_count_drawn[2] != 0x0FFFu) {
            s_count_drawn[2] = 0x0FFFu;
            draw_hud_tile(12u, 4u, TILE_LOW_X, 0u);
            draw_hud_tile(13u, 4u, 0x0Au, 0u);
            draw_hud_tile(14u, 4u, HUD_TILE_SPACE, 0u);
        }
    } else {
        draw_count_cell((unsigned short)F_ram_066E_R2, 12u, 4u, 0u);
    }
    draw_count_cell((unsigned short)F_ram_0658_R2, 12u, 5u, 0u);
}

/* NES source: Z_05.asm:InitMode3_Sub6/Sub7; Z_06 LevelNumberTransferBuf.
 * Drained C: room_init_mode3_sub6 / room_has_map.
 * Coverage: PARTIAL Original dungeon map background/ownership; Stance: EXTEND.
 * Room visits belong to the pause sheet. HUD outline requires the map. */
static unsigned char s_dungeon_map_owned = 0xFFu;
/* T-171: taking the map in play sets StatusBarMapTrigger; UpdateMode5Play
 * cues selector $44 a tick later and the NMI after that shows it
 * (t013_route: map bit t6986, $44 t6987, on screen t6988). The drain
 * reports the $44 cue here; the map is drawn on the next tick's refresh,
 * the frame the NES shows it. Load paths (status bar rebuilt, not mode 5)
 * draw at once. */
static unsigned char s_map_cue;
void roomrom_hud_status_bar_map_cue(void) { s_map_cue = 1u; }

/* Gauntlet compass marks (T-438 shop, T-443 big items and gambling, user
 * 2026-11-06): with the Compass or Golden Compass a marked room's half of its
 * status-bar map cell takes the mark colour: shop gold, big item green,
 * gambling purple. The cell is the map's own tile with that half replaced by
 * the filled-half shape of tile $FF, in that cell's discovery slot (the OW
 * discovery map's tiles; unused in dungeons: the dungeon map keeps tile ids
 * >= $24 in the quadrant cache, so the OW map's 0..15 bit sets always miss
 * and re-upload every slot). col0 = map column of grid col 0 (Redux 2,
 * Original 22: the generated macro's columns).
 * Colours are line 0 pixels: gold / green / purple = entries 12 / 4 / 8,
 * the colour-0 slots of BG sub-palettes 3 / 1 / 2 (gold is NES $27; entry 6,
 * status-bar sub-palette 1 colour 2, is not gold in every profile: Remix
 * Gauntlet floors load $28 there). No BG tile uses those pixels (bg_sparse_chr.h bias:
 * out = in ? s * 4 + in : 0), so roomrom_hud_refresh_marker keeps them set
 * while a run is in a dungeon. */
#define HUD_GG_GOLD_NES   0x27u
#define HUD_GG_GREEN_NES  0x2Au
#define HUD_GG_PURPLE_NES 0x13u
/* Drawn mark key (epoch | compass << 7) in the Gauntlet reserve (no .bss
 * left). Bytes 14/15 are free since T-443. */
#define HUD_GG_MARK_KEY nes_ram[GR_GAUNTLET_OFF + 13u] /* native_ram bulk:image_ptr */
#define HUD_GG_MARK_WORD(cell) ((unsigned short)(0x8000u | (REDUX_DISCOVERY_TILE_BASE + (cell))))
static const unsigned char k_gg_mark_pixel[4] = { 0u, 12u, 4u, 8u };  /* GG_MARK_* */

static unsigned char gg_mark_key(const unsigned char **m)
{
    unsigned char epoch = 0u;
    *m = gg_marks(&epoch);
    return (unsigned char)((epoch & 0x7Fu) | (room_has_compass() ? 0x80u : 0u));
}

/* Map word cell (0..31) shows without marks: the generated macro tile with
 * the map, Redux visited tile without it, else blank. */
static unsigned short gg_mark_base_word(unsigned char cell, unsigned char col, unsigned char row,
                                        unsigned char redux)
{
    const unsigned char *const info = gg_level_info();
    if (info && s_dungeon_map_owned == 1u)
        return hud_word(info[0x4Fu + (cell >> 3) * 11u + 3u + (cell & 7u)], s_hud_pal[row][col]);
    if (redux && s_discovery_quadrants[cell] != 0xFFu)
        return hud_word(s_discovery_quadrants[cell], 0u);
    return hud_word(HUD_TILE_SPACE, 0u);
}

static void draw_gg_marks(unsigned char col0, unsigned char redux)
{
    const unsigned char *m;
    const unsigned char key = gg_mark_key(&m);
    const unsigned char redo = (unsigned char)(s_hud_force || key != HUD_GG_MARK_KEY);
    unsigned short fill[16];
    unsigned char have_fill = 0u, cell;
    if (!m) return;
    HUD_GG_MARK_KEY = key;
    for (cell = 0u; cell < 32u; ++cell) {
        const unsigned char col = (unsigned char)(col0 + (cell & 7u)), row = (unsigned char)(2u + (cell >> 3));
        const unsigned short cur = s_hud_words[row * ROOMROM_ROOM_COLS + col];
        const unsigned short mark = HUD_GG_MARK_WORD(cell);
        /* Floor cells of this map cell: rows 2ty (upper half), 2ty + 1. */
        const unsigned char up = (unsigned char)((cell >> 3) * 16u + (cell & 7u));
        const unsigned char want = (key & 0x80u) ? (unsigned char)((m[up] << 2) | m[up + 8u]) : 0u;
        if (!want) {
            if (cur == mark)
                hud_window_word(col, (unsigned short)(HUD_WIN_ROW_BASE + row),
                                gg_mark_base_word(cell, col, row, redux));
            continue;
        }
        if (cur == mark && !redo) continue;
        {
            unsigned short base[16];
            unsigned char *const b = (unsigned char *)base;
            const unsigned char *const f = (const unsigned char *)fill;
            const unsigned short bw = cur == mark ? gg_mark_base_word(cell, col, row, redux) : cur;
            unsigned char half, i;
            if (!have_fill) {
                render_vram_read_run((unsigned short)((hud_word(0xFFu, 0u) & 0x7FFu) * 32u), fill, 16u);
                have_fill = 1u;
            }
            render_vram_read_run((unsigned short)((bw & 0x7FFu) * 32u), base, 16u);
            for (half = 0u; half < 2u; ++half) {
                const unsigned char px = k_gg_mark_pixel[(want >> (half ? 0u : 2u)) & 3u];
                if (!px) continue;
                for (i = (unsigned char)(half * 16u); i < (unsigned char)(half * 16u + 16u); ++i)
                    b[i] = (unsigned char)(((f[i] & 0xF0u) ? (px << 4) : 0u) | ((f[i] & 0x0Fu) ? px : 0u));
            }
            render_chr_upload((unsigned short)((REDUX_DISCOVERY_TILE_BASE + cell) * 32u), b, 32u);
        }
        hud_window_word(col, (unsigned short)(HUD_WIN_ROW_BASE + row), mark);
    }
}
static void draw_original_dungeon_map(void)
{
    unsigned char owned = room_has_map() ? 1u : 0u;
    unsigned char row, col;
    static const unsigned char label[6] = {0x15u,0x0Eu,0x1Fu,0x0Eu,0x15u,0x62u};
    if (s_map_cue) {
        s_map_cue = 0u;
        if (owned) s_dungeon_map_owned = 0xFEu;      /* redraw now */
    }
    if (owned == s_dungeon_map_owned) {
        if (gg_active()) draw_gg_marks(22u, 0u);
        return;
    }
    if (owned && s_dungeon_map_owned == 0u && F_ram_0012_R == 0x05u)
        return;                                       /* wait for $44 */
    s_dungeon_map_owned = owned;
    for (row = 2u; row < 6u; ++row)
        for (col = 2u; col < 10u; ++col)
            draw_hud_tile(col, row, HUD_TILE_SPACE, 0u);
    if (owned) apply_transfer_macro(&nes_ram[0x6BCDu], 0); /* native_ram bulk:src/game/hud/hud_runtime.c:662 */
    for (col = 0u; col < 6u; ++col)
        draw_hud_tile((unsigned char)(2u + col), 1u, label[col], 0u);
    draw_hud_tile(8u, 1u, F_ram_6BB1_R3, 0u);
    if (gg_active()) draw_gg_marks(22u, 0u);
}

/* NES Z_01.asm:UpdatePositionMarker places tile $3E at four-pixel OW and
 * eight-pixel UW horizontal intervals, four-pixel vertical intervals.
 * A BG tile cannot distinguish adjacent rooms in this 16x8 grid. */
static short original_marker_x(unsigned char room, unsigned char is_uw)
{
    short x = is_uw ? 0x12 : 0x11;
    if (s_hud_id_cached == ROOMROM_MAP_REDUX) {
        /* T-360: the map now starts at column 2, not column 22. $6BAC is the
         * Redux dot offset for the old right-side map (0xA0 OW, per-level UW);
         * shift the same 160 px as the map. Rooms outside the new box hide. */
        short v = (short)(x + F_NES_SRAM_BASE_6BAC_R +
                   ((room & 0x0Fu) << (is_uw ? 3u : 2u)));
        v = (short)(v - 0xA0);
        return (v < 0) ? (short)-32 : v;
    }
    x = (short)(x + (short)(signed char)F_NES_SRAM_BASE_6BAC_R);
    x = (short)(x + (short)((room & 0x0Fu) << (is_uw ? 3u : 2u)));
    return x;
}

static short original_marker_y(unsigned char room)
{
    /* NES sprite Y is one above its first displayed scanline; Genesis
     * viewport omits the NES top eight lines: NES Y - 7. */
    return (short)(((room & 0x70u) >> 2) + 0x17u - 7u);
}

void roomrom_hud_refresh_marker(unsigned char room_id,
                                unsigned char is_underworld,
                                unsigned char frame_counter)
{
    if (s_hud_id_cached == 0xFFu)
        return;
    /* UpdatePlayerPositionMarker returns while WhirlwindTeleportingState
     * != 0 (Z_01.asm:4087); the sprites hidden by the room change stay
     * hidden until the drop-off (T-171 t171_flute_whirlwind t346). */
    if (F_ram_0522_R != 0u && F_ram_0012_R != 0x05u) {
        roomrom_sprites_hide_hud_marker(0u);
        roomrom_sprites_hide_hud_marker(1u);
        return;
    }
    if (F_ram_0522_R != 0u) return;
    if (s_hud_id_cached == ROOMROM_MAP_REDUX) {
        /* Redux OW marker blinks 16 frames on / 16 off (NES OAM entry 21 over
         * 400 frames, t269 spawn_q1: visible while FrameCounter bit 4 of the draw
         * frame is set). It was a 32 / 32 blink on bit 5. */
        if (!is_underworld && !(frame_counter & 0x10u)) {
            roomrom_sprites_hide_hud_marker(0u);
            roomrom_sprites_hide_hud_marker(1u);
            return;
        }
    }
    /* Z_01 UpdatePlayerPositionMarker returns in mode9. Cellar layout
     * hides the old marker; its internal room ID is not a dungeon cell. */
    if (F_ram_0012_R == 0x09u)
        roomrom_sprites_hide_hud_marker(0u);
    else
        roomrom_sprites_set_hud_marker(0u,
            original_marker_x(room_id, is_underworld),
            original_marker_y(room_id), 0u);

    /* Gauntlet compass marks follow the Compass / Golden Compass, a taken
     * item and a new floor at once; their three colours stay in line 0. */
    if (gg_active() && is_underworld) {
        const unsigned char *m;
        render_cram_write_color_if_changed(4u, roomrom_bg_palette_nes_to_cram(HUD_GG_GREEN_NES));
        render_cram_write_color_if_changed(8u, roomrom_bg_palette_nes_to_cram(HUD_GG_PURPLE_NES));
        render_cram_write_color_if_changed(12u, roomrom_bg_palette_nes_to_cram(HUD_GG_GOLD_NES));
        if (gg_mark_key(&m) != HUD_GG_MARK_KEY) inventory_hud_mark_dirty();
    }
    if (is_underworld && room_has_compass()) {
        unsigned char level = (unsigned char)F_ram_0010_R;
        unsigned char target = (unsigned char)F_ram_6BAE_R2;
        unsigned char inactive = 1u;
        /* NES attr $03 normally; an uncollected L1-L8 piece, or the L9
         * target (which has no piece bit), flashes to attr $02. */
        if (((level >= 1u && level <= 8u &&
              (((unsigned char)F_ram_0671_R2 & (1u << (level - 1u))) == 0u)) ||
             level == 9u) &&
            (frame_counter & 0x1Fu) < 0x10u) inactive = 0u;
        roomrom_sprites_set_hud_marker(1u,
            original_marker_x(target, 1u),
            original_marker_y(target), inactive);
    } else {
        roomrom_sprites_hide_hud_marker(1u);
    }
}

/* Phase J.2 (2026-05-18): upload_common_hud_tile / _range / _chr +
 * upload_redux_automap_chr deleted. All HUD CHR content is now
 * force-included in bg_sparse_chr (per gen_bg_sparse.py HUD_FORCE_TILES
 * + redux automap range 0x30..0x4F + common HUD ranges 0x00..0x15 +
 * 0x20..0x24 + 0x61..0x6E + 0xF7..0xF9). Legacy expanded_bg_chr_x4
 * arrays no longer in tree. */

void roomrom_hud_upload_chr(void)
{
    /* Phase J (2026-05-18): HUD content (digits, glyphs, hearts, map
     * marker, redux automap) is now force-included in bg_sparse_chr at
     * sub-pals 0/1/2 (see gen_bg_sparse.py HUD_FORCE_TILES + redux
     * automap range). The sparse upload performed by
     * roomrom_ow_room_render_upload_chr / roomrom_uw_room_render_upload_chr
     * covers all HUD tiles via the universal sparse layout.
     *
     * Custom HUD CHR (TILE_REDUX_HEART_OUTLINE/_MAP_MARKER/_HEART_FILL =
     * NES IDs 0x50/0x51/0x52) is also in HUD_FORCE_TILES; sparse atlas
     * carries them.
     *
     * Pre-Phase-J this function uploaded 4x sub-pal copies of HUD CHR
     * via legacy bank stride. Post-Phase-J: no-op. Kept for API stability
     * (single caller at engine/src/main.c:1009; renaming would require
     * touching that file too). */
    (void)0;
}

#define NATIVE_HUD_CELLS 11u
static unsigned char s_native_hud_snapshot[NATIVE_HUD_CELLS];
static const unsigned short s_native_hud_cells[NATIVE_HUD_CELLS] = {0x0658u, 0x066Du, 0x066Eu, 0x066Fu, 0x0670u, 0x0664u, 0x0668u, 0x066Au, 0x0677u, 0x067Au, 0x067Bu};
static unsigned char native_hud_changed(void)
{
    unsigned char i;
    for (i = 0u; i < NATIVE_HUD_CELLS; ++i)
        if (s_native_hud_snapshot[i] != RAM(s_native_hud_cells[i])) return 1u; /* native_ram bulk:dyn_addr */
    return 0u;
}

static void draw_hud_dynamic_parts(unsigned char hud_id);

/* NES source: Redux dungeon_automap.asm:get_map_tile/checkmap.
 * Drained C: draw_original_dungeon_map and installed room visit flags.
 * Coverage: PARTIAL(HUD map; pause map remains separate).
 * Stance: EXTEND native mask/rotation and flag-pointer ownership. */
static void draw_redux_dungeon_map(void)
{
    unsigned char owned = room_has_map() ? 1u : 0u;
    unsigned char ty, tx;
    static const unsigned char label[8] = {0x0Du,0x1Eu,0x17u,0x10u,0x0Eu,0x18u,0x17u,0x2Fu};
    unsigned short flags = (unsigned short)(F_ram_6BAF_R | ((unsigned short)F_ram_6BB0_R << 8));
    const unsigned char cue = s_map_cue;
    s_ow_map_valid = 0u;   /* shares s_discovery_quadrants */
    if (s_map_cue) s_map_cue = 0u;
    if (s_hud_force || owned != s_dungeon_map_owned) {
        for (ty = 0u; ty < 4u; ++ty)
            for (tx = 0u; tx < 8u; ++tx) {
                draw_hud_tile((unsigned char)(2u + tx), (unsigned char)(2u + ty), HUD_TILE_SPACE, 0u);
                s_discovery_quadrants[ty * 8u + tx] = 0xFFu;
            }
        for (tx = 0u; tx < 8u; ++tx) draw_hud_tile((unsigned char)(2u + tx),1u,label[tx],0u);
        draw_hud_tile(10u,1u,F_ram_6BB1_R3,0u);
        if (owned) apply_transfer_macro(&nes_ram[0x6BCDu], -20); /* native_ram bulk:src/game/hud/hud_runtime.c:808 */
        s_dungeon_map_owned = owned;
        s_redux_map_valid = 0u;
    }
    if (owned) { if (gg_active()) draw_gg_marks(2u, 1u); return; }
    /* T-172: Redux changes this map only on room entry (map_once: mark
     * visited, draw that room) and on the selector-$44 status-bar build
     * (map_full); a heart or count change does not rescan it. Visit-bit
     * publication raises the map cue (room_mark_room_visited); level loads
     * force a rebuild. Rescanning all 32 cells on every HUD refresh cost
     * ~60k master clocks of the heart-change tick in Manhandla's room. */
    if (!s_hud_force && !cue && s_redux_map_valid &&
        s_redux_map_room == s_last_room_id_cached) {
        if (gg_active()) draw_gg_marks(2u, 1u);
        return;
    }
    s_redux_map_valid = 1u;
    s_redux_map_room = s_last_room_id_cached;
    {
        /* T-172: column terms (room column, mask byte) depend only on tx and
         * row terms (mask bits, row offset) only on ty: computed once each
         * instead of per cell. Same inputs, tiles and writes as before
         * (heart-change HUD refresh in a Remix dungeon: ~90k master clocks). */
        unsigned char col_x[8], col_mask[8];
        const unsigned char rot = (unsigned char)(F_NES_SRAM_BASE_6BAC_R >> 3);
        const unsigned char off = (unsigned char)F_LI_ROTATION_R;
        unsigned char *q = s_discovery_quadrants;
        for (tx = 0u; tx < 8u; ++tx) {
            col_x[tx] = (unsigned char)((20u + tx - rot) & 15u);
            col_mask[tx] = F_LI_MASK_R(((col_x[tx] + off) & 15u));
        }
        for (ty = 0u; ty < 4u; ++ty) {
            const unsigned char up_bit = (unsigned char)(0x80u >> (ty * 2u));
            const unsigned char lo_bit = (unsigned char)(0x40u >> (ty * 2u));
            const unsigned short row_flags = (unsigned short)(flags + ty * 32u);
            for (tx = 0u; tx < 8u; ++tx, ++q) {
                const unsigned short at = (unsigned short)(row_flags + col_x[tx]);
                const unsigned char mask = col_mask[tx];
                const unsigned char upper = (unsigned char)((mask & up_bit) && (RAM(at) & 0x20u)); /* native_ram bulk:dyn_addr */
                const unsigned char lower = (unsigned char)((mask & lo_bit) && (RAM((unsigned short)(at + 16u)) & 0x20u)); /* native_ram bulk:dyn_addr */
                const unsigned char tile = upper ? (lower ? 0xFFu : 0x67u) : (lower ? 0xFBu : HUD_TILE_SPACE);
                if (!s_hud_force && *q == tile) continue;
                *q = tile;
                draw_hud_tile((unsigned char)(2u + tx), (unsigned char)(2u + ty), tile, 0u);
            }
        }
    }
    if (gg_active()) draw_gg_marks(2u, 1u);
}

static void draw_redux_overworld_map(void)
{
    unsigned char tx, ty;
    /* NES source: Z_01.asm:FormatStatusBarText / selector $44 transfer.
     * Drained C: draw_original_dungeon_map consumes the same cue.
     * Coverage: FULL one-shot cue lifetime; discovery renderer retained.
     * Stance: EXTEND. A room-load map cue otherwise stays armed in Redux
     * OW and defeats the unchanged-inventory gate every play tick. */
    s_map_cue = 0u;
    /* NES source: Redux automap.asm discovery map (native renderer).
     * Drained C: this renderer; Coverage: FULL; Stance: EXTEND (presentation).
     * Every quadrant is a pure function of the discovery set and HUD
     * palette; palettes change only with a forced rebuild. Unchanged set,
     * no force: all 32 tiles would hit the quadrant cache (T-172: 128
     * discovery lookups, ~220k master clocks per HUD refresh). */
    {
        const unsigned char gen = save_game_discovery_gen();
        if (!s_hud_force && s_ow_map_valid && gen == s_ow_map_gen) return;
        s_ow_map_gen = gen;
        s_ow_map_valid = 1u;
        s_redux_map_valid = 0u;
    }
    for (ty = 0u; ty < 4u; ++ty) {
        for (tx = 0u; tx < 8u; ++tx) {
            unsigned char tile = (unsigned char)(ty * 8u + tx);
            unsigned char bits = 0u, q, y, x;
            unsigned char data[32];
            unsigned char pal = s_hud_pal[ty + 2u][tx + 2u];
            for (q = 0u; q < 4u; ++q) {
                unsigned char room = (unsigned char)((ty * 2u + (q >> 1)) * 16u +
                                                     tx * 2u + (q & 1u));
                if (save_game_room_discovered(room)) bits |= (unsigned char)(1u << q);
            }
            if (!s_hud_force && s_discovery_quadrants[tile] == bits) continue;
            s_discovery_quadrants[tile] = bits;
            for (y = 0u; y < 8u; ++y) {
                for (x = 0u; x < 4u; ++x) {
                    unsigned char raw = core_redux_automap_chr[tile * 32u + y * 4u + x];
                    unsigned char left = (unsigned char)(raw >> 4);
                    unsigned char right = (unsigned char)(raw & 15u);
                    q = (unsigned char)((y >= 4u ? 2u : 0u) + (x >= 2u ? 1u : 0u));
                    if (!(bits & (1u << q))) left = right = 0u;
                    if (left) left = (unsigned char)(left + pal * 4u);
                    if (right) right = (unsigned char)(right + pal * 4u);
                    data[y * 4u + x] = (unsigned char)((left << 4) | right);
                }
            }
            render_chr_upload((unsigned short)((REDUX_DISCOVERY_TILE_BASE + tile) * 32u), data, 32u);
            hud_window_word((unsigned short)(tx + 2u),
                (unsigned short)(HUD_WIN_ROW_BASE + ty + 2u),
                (unsigned short)(0x8000u | (REDUX_DISCOVERY_TILE_BASE + tile)));
        }
    }
}

/* T-256: palette the discovery map draws quadrant (tx,ty) with, so the
 * pause Map page shows the same colours as the status-bar map. */
unsigned char hud_discovery_map_pal(unsigned char tx, unsigned char ty)
{
    return s_hud_pal[(ty & 3u) + 2u][(tx & 7u) + 2u];
}

static void draw_hud_dynamic(unsigned char hud_id)
{
    unsigned char i;
    for (i = 0u; i < NATIVE_HUD_CELLS; ++i) s_native_hud_snapshot[i] = RAM(s_native_hud_cells[i]); /* native_ram bulk:dyn_addr */
    draw_hud_dynamic_parts(hud_id);
    s_hud_force = 0u;
}

static void draw_hud_dynamic_parts(unsigned char hud_id)
{
    if (hud_id == ROOMROM_MAP_REDUX) {
        if (!s_last_is_uw_cached) draw_redux_overworld_map();
        else draw_redux_dungeon_map();
        draw_status_counts_redux();
        /* Redux first/overflow NT rows4/5, cols2..9 (viewport rows3/4). */
        draw_hearts_row(24u, 4u, hud_id);
    } else {
        if (s_last_is_uw_cached) draw_original_dungeon_map();
        else s_map_cue = 0u; /* No dungeon map in this HUD. T-172: a mode-3
                             * $44 cue otherwise stays set throughout OW
                             * play and defeats hud_refresh_impl's gate. */
        draw_status_counts_original();
        /* Original NES paints hearts at NT row 6 cols 22..24 = HUD row 5. */
        draw_hearts_row(22u, 5u, hud_id);
    }
}

void roomrom_hud_draw(unsigned char hud_id, unsigned char room_id,
                      unsigned char is_underworld)
{
    const unsigned char *macro = s_original_hud_macro;
    if (hud_id == ROOMROM_MAP_REDUX)
        macro = is_underworld ? s_redux_uw_hud_macro : s_redux_ow_hud_macro;

    /* T-118: room-to-room entries redrew the whole HUD (static macro +
     * window clear, a frame of 68000 time at every scroll) although its
     * static part depends only on hud_id and OW/UW; NES leaves the status
     * bar alone across rooms. Same layout still on screen: refresh only
     * the dynamic cells. */
    if (s_hud_built && hud_id == s_hud_id_cached &&
        is_underworld == s_last_is_uw_cached &&
        F_ram_0010_R == s_hud_level_cached) {
        s_last_room_id_cached = room_id;
        draw_hud_dynamic(hud_id);
        (void)inventory_hud_consume_dirty();
        return;
    }

    clear_hud_pal();
    clear_hud_window();
    clear_hud_b();
    if (hud_id == ROOMROM_MAP_REDUX) {
        /* Native2F dash is absent from the sparse pal1 LUT. Bias the
         * authenticated common BG glyph into a dedicated free tile;
         * keep Original sparse indices and VRAM bytes unchanged. */
        unsigned char dash[32];
        for (unsigned char i = 0u; i < 32u; ++i) {
            unsigned char raw = core_redux_common_chr[3584u + 0x2Fu * 32u + i];
            unsigned char hi = (unsigned char)(raw >> 4), lo = (unsigned char)(raw & 15u);
            if (hi) hi += 4u;
            if (lo) lo += 4u;
            dash[i] = (unsigned char)((hi << 4) | lo);
        }
        render_chr_upload((unsigned short)(REDUX_LIFE_DASH_TILE * 32u), dash, 32u);
    }
    if (game_profile_is_remix()) {
        /* Displayed sub-pal 1 atlas tile, bias s*4+c rebased to 12+c so
         * colors 1..3 land on GREEN_RUPEE_PAL_SHADE/BODY/LIGHT. */
        const unsigned char *src = bg_sparse_chr_redux_ow +
            (unsigned long)bg_sparse_tile_lut[0xF7u][1] * 32u;
        unsigned char rupee[32];
        for (unsigned char i = 0u; i < 32u; ++i) {
            unsigned char hi = (unsigned char)(src[i] >> 4), lo = (unsigned char)(src[i] & 15u);
            if (hi) hi = (unsigned char)(12u + (hi & 3u));
            if (lo) lo = (unsigned char)(12u + (lo & 3u));
            rupee[i] = (unsigned char)((hi << 4) | lo);
        }
        render_chr_upload((unsigned short)(REMIX_GREEN_RUPEE_HUD_TILE * 32u), rupee, 32u);
    }
    apply_transfer_macro(macro, 0);
    s_dungeon_map_owned = 0xFFu;
    s_hud_force = 1u; HUD_DIRTY();               /* planes were rebuilt: redraw all */
    s_hud_id_cached = hud_id;
    s_last_room_id_cached = room_id;
    s_last_is_uw_cached = is_underworld;
    draw_hud_dynamic(hud_id);
    (void)inventory_hud_consume_dirty();
    s_hud_built = 1u;
    s_hud_level_cached = F_ram_0010_R;
}

/* ---- T-092: status-bar item selection (Z_07.asm
 * DrawStatusBarItemsAndEnsureItemSelected, Z_05.asm
 * FindAndSelectOccupiedItemSlot / Cycle9InDirection). Items[] = $657,
 * indexed by item slot (bow +3, potion +7, letter +$0F, boomerangs +$1D /
 * +$1E); SelectedItemSlot = $656. */
#define HUD_ITEMS(slot)       F_ram_0657_R3((slot))
#include "../gauntlet/gauntlet_spells.h"
#define HUD_SELECTED_SLOT     F_ram_0656_R2

static unsigned char cycle9(unsigned char y, unsigned char dir)
{
    if ((dir & 0x03u) == 0u) return y;
    y = (unsigned char)(y + 1u);
    if ((dir & 0x01u) == 0u) y = (unsigned char)(y - 2u);
    if (y == 0xFFu) y = 8u;
    if (y == 9u) y = 0u;
    return y;
}

/* FindAndSelectOccupiedItemSlot: dir 1 forward, 2 backward, from y. */
static void find_and_select_occupied_item_slot(unsigned char dir, unsigned char y)
{
    signed char x = 9;
    F_ROOM_CYCLE_DIR_R2 = dir;
    /* T-125: nothing selectable (the NES loop then runs all 10 steps and
     * settles on slot 0); NES re-runs this every frame with no B item. */
    if ((HUD_ITEMS(0x1Du) | HUD_ITEMS(0x1Eu) | HUD_ITEMS(1u) | HUD_ITEMS(4u) |
         HUD_ITEMS(5u) | HUD_ITEMS(6u) | HUD_ITEMS(7u) | HUD_ITEMS(8u) |
         HUD_ITEMS(0x0Fu)) == 0u &&
        (HUD_ITEMS(2u) == 0u || HUD_ITEMS(3u) == 0u)) {
        HUD_SELECTED_SLOT = 0u;
        return;
    }
    for (;;) {
        y = cycle9(y, dir);
        if (y == 0u) {
            /* CheckBoomerangs: magic first, then wooden. */
            if (HUD_ITEMS(0x1Eu) != 0u || HUD_ITEMS(0x1Du) != 0u) goto found;
            y = 0u;
        } else if (y != 3u) {
            if (HUD_ITEMS(y) != 0u) goto found;
            if (y == 7u) {
                /* CheckLetter. */
                if (HUD_ITEMS(0x0Fu) != 0u) {
                    y = (HUD_ITEMS(7u) != 0u) ? 7u : 0x0Fu;
                    HUD_SELECTED_SLOT = y;
                    return;
                }
                y = 7u;
            }
        }
        if (--x < 0) { y = 0u; goto found; }
        continue;
found:
        if (y == 2u && HUD_ITEMS(3u) == 0u) continue;   /* arrows need the bow */
        HUD_SELECTED_SLOT = y;
        return;
    }
}

/* NES source: Z_05.asm:FindAndSelectOccupiedItemSlot / Cycle9InDirection.
 * Drained C: find_and_select_occupied_item_slot above.
 * Coverage: FULL occupied-slot search, including arrow/bow and letter.
 * Stance: EXTEND; expose the existing owner to the pause renderer. */
void hud_select_inventory_item(unsigned char direction)
{
    find_and_select_occupied_item_slot(direction, HUD_SELECTED_SLOT);
}

/* NES source: Z_05.asm:CheckBoomerangs/CheckLetter/SubmenuCursorXs.
 * Drained C: find_and_select_occupied_item_slot above.
 * Coverage: PARTIAL (ownership and alias rules retained; navigation changed).
 * Stance: EXTEND for T341 user-requested four-direction menu in both modes. */
unsigned char hud_inventory_item_selectable(unsigned char slot)
{
    if (loadout_is_spell(slot)) return gg_spell_owned(slot);   /* Gauntlet spells */
    if (slot == 0u) return (HUD_ITEMS(0x1Du) | HUD_ITEMS(0x1Eu)) != 0u;
    if (slot == 2u) return HUD_ITEMS(2u) != 0u && HUD_ITEMS(3u) != 0u;
    if (slot == 0x0Fu) return HUD_ITEMS(0x0Fu) != 0u && HUD_ITEMS(7u) == 0u;
    if (slot == 1u || slot == 4u || slot == 5u || slot == 6u ||
        slot == 7u || slot == 8u) return HUD_ITEMS(slot) != 0u;
    return 0u;
}

static unsigned char inventory_cell_slot(unsigned char cell)
{
    static const unsigned char slots[8] = {0u,1u,2u,4u,5u,6u,7u,8u};
    unsigned char slot = slots[cell];
    if (slot == 7u && HUD_ITEMS(7u) == 0u && HUD_ITEMS(0x0Fu) != 0u)
        slot = 0x0Fu;
    return slot;
}

/* NES source: Z_05.asm:FindAndSelectOccupiedItemSlot / CheckLetter.
 * Drained C: hud_inventory_item_selectable and inventory_cell_slot above.
 * Coverage: PARTIAL (Genesis two-slot live cycling has no NES equivalent).
 * Stance: EXTEND the existing ownership and letter/potion cell rules. */
/* The eight NES cells, then the Gauntlet spells (never owned elsewhere). */
#define LOADOUT_CYCLE_CELLS 11u
static unsigned char loadout_cycle_slot(unsigned char cell)
{
    return cell < 8u ? inventory_cell_slot(cell) : (unsigned char)(LOADOUT_SLOT_DIN + cell - 8u);
}

static unsigned char next_loadout_item(unsigned char current, unsigned char other)
{
    unsigned char cell, start = LOADOUT_CYCLE_CELLS - 1u, step;
    for (cell = 0u; cell < LOADOUT_CYCLE_CELLS; ++cell)
        if (loadout_same_cell(loadout_cycle_slot(cell), current)) { start = cell; break; }
    for (step = 1u; step <= LOADOUT_CYCLE_CELLS; ++step) {
        unsigned char candidate = loadout_cycle_slot((unsigned char)((start + step) % LOADOUT_CYCLE_CELLS));
        if (hud_inventory_item_selectable(candidate) && !loadout_same_cell(candidate, other))
            return candidate;
    }
    return current;
}

void hud_cycle_loadout(unsigned char cycle_b, unsigned char cycle_c)
{
    unsigned char b = HUD_SELECTED_SLOT;
    unsigned char c = loadout_c_slot();
    if (cycle_b) { b = next_loadout_item(b, c); HUD_SELECTED_SLOT = b; }
    if (cycle_c) { c = next_loadout_item(c, b); loadout_set_c_slot(c); }
}

void hud_cycle_player_loadout(unsigned char player,unsigned char cycle_b,unsigned char cycle_c)
{
    unsigned char b,c;
    if(player>=4u)return;
    if(!player) {
        hud_cycle_loadout(cycle_b,cycle_c);
        (void)loadout_party_set(0u,HUD_SELECTED_SLOT,loadout_c_slot());
        return;
    }
    b=loadout_party_b(player);c=loadout_party_c(player);
    if(cycle_b)b=next_loadout_item(b,c);
    if(cycle_c)c=next_loadout_item(c,b);
    (void)loadout_party_set(player,b,c);
}

void hud_move_inventory_item(unsigned char direction)
{
    unsigned char cell, row, col, distance;
    unsigned char selected = HUD_SELECTED_SLOT;
    /* A newly owned potion replaces the letter in the same physical cell. */
    if (selected == 0x0Fu && HUD_ITEMS(7u) != 0u) selected = 7u;
    if (selected == 7u && HUD_ITEMS(7u) == 0u && HUD_ITEMS(0x0Fu) != 0u)
        selected = 0x0Fu;
    if (!hud_inventory_item_selectable(selected)) {
        for (cell = 0u; cell < 8u; ++cell) {
            unsigned char slot = inventory_cell_slot(cell);
            if (hud_inventory_item_selectable(slot)) {
                HUD_SELECTED_SLOT = slot;
                return;
            }
        }
        HUD_SELECTED_SLOT = 0u; /* empty inventory sentinel, no cursor */
        return;
    }
    HUD_SELECTED_SLOT = selected;
    if ((direction & 0x0Fu) == 0u) return;
    for (cell = 0u; cell < 8u; ++cell)
        if (inventory_cell_slot(cell) == selected) break;
    row = (unsigned char)(cell & 4u);
    col = (unsigned char)(cell & 3u);
    if (direction & 0x0Cu) {
        for (distance = 1u; distance <= 4u; ++distance) {
            unsigned char next_col = (unsigned char)((col +
                ((direction & 0x08u) ? distance : 4u - distance)) & 3u);
            unsigned char slot = inventory_cell_slot((unsigned char)(row + next_col));
            if (hud_inventory_item_selectable(slot)) {
                HUD_SELECTED_SLOT = slot;
                return;
            }
        }
    } else {
        /* Both vertical directions switch the two rows. Prefer the aligned
         * column, then nearest occupied column; left wins equal distance. */
        row ^= 4u;
        for (distance = 0u; distance < 4u; ++distance) {
            if (col >= distance) {
                unsigned char slot = inventory_cell_slot((unsigned char)(row + col - distance));
                if (hud_inventory_item_selectable(slot)) { HUD_SELECTED_SLOT = slot; return; }
            }
            if (distance != 0u && col + distance < 4u) {
                unsigned char slot = inventory_cell_slot((unsigned char)(row + col + distance));
                if (hud_inventory_item_selectable(slot)) { HUD_SELECTED_SLOT = slot; return; }
            }
        }
    }
}

/* Returns 1 and the item slot to draw in the B box this frame, 0 when the
 * NES draws no B item this frame (empty slot re-selected, or nothing). */
unsigned char hud_status_bar_b_item(unsigned char *slot_out)
{
    unsigned char x = HUD_SELECTED_SLOT;
    if (loadout_is_spell(x)) {
        /* Gauntlet spell on B: drawn by its own icon; lost -> reselect. */
        if (gg_spell_owned(x)) { *slot_out = x; return 1u; }
        find_and_select_occupied_item_slot(2u, 0u);
        return 0u;
    }
    if (x == 0u) {
        /* DrawStatusBarBoomerang. */
        if (HUD_ITEMS(0x1Eu) != 0u) { *slot_out = 0x1Eu; return 1u; }
        if (HUD_ITEMS(0x1Du) != 0u) { *slot_out = 0x1Du; return 1u; }
        find_and_select_occupied_item_slot(2u, 0u);
        return 0u;
    }
    if (HUD_ITEMS(x) == 0u) {
        /* CheckMissingItem. */
        if (x == 7u && HUD_ITEMS(0x0Fu) != 0u) {
            HUD_SELECTED_SLOT = 0x0Fu;
            return 0u;             /* FindItemOrDrawSword: letter found */
        }
        find_and_select_occupied_item_slot(2u, x);
        return 0u;
    }
    if (x == 0x0Fu && HUD_ITEMS(7u) != 0u) {
        HUD_SELECTED_SLOT = 7u;    /* DrawStatusBarPotion */
        x = 7u;
    }
    *slot_out = x;
    return 1u;
}

/* T-255: Remix C slot. B is NES $0656; C is an explicit assignment. */
unsigned char hud_status_bar_c_item(unsigned char b_has, unsigned char b_slot,
                                    unsigned char *slot_out)
{
    unsigned char c;
    (void)b_has;
    if (!game_profile_is_remix()) return 0u;
    c = loadout_c_slot();
    if (c == 0x0Fu && HUD_ITEMS(7u) != 0u) { c = 7u; loadout_set_c_slot(c); }
    if (c == 7u && HUD_ITEMS(7u) == 0u && HUD_ITEMS(0x0Fu) != 0u) { c = 0x0Fu; loadout_set_c_slot(c); }
    if (!hud_inventory_item_selectable(c)) return 0u;
    if (loadout_same_cell(c, HUD_SELECTED_SLOT)) { loadout_set_c_slot(LOADOUT_SLOT_NONE); return 0u; }
    /* Cell 0 is the boomerang cell, but item 0 is the sword: draw the owned
     * boomerang like DrawStatusBarBoomerang does for B. */
    if (c == 0u) c = HUD_ITEMS(0x1Eu) != 0u ? 0x1Eu : 0x1Du;
    *slot_out = c;
    return 1u;
}

void roomrom_hud_set_counts_hidden(unsigned char hidden)
{
    hidden = hidden ? 1u : 0u;
    if (hidden == s_hud_counts_hidden) return;
    s_hud_counts_hidden = hidden;
    if (s_hud_id_cached == 0xFFu) return;
    s_hud_force = 1u; HUD_DIRTY();
    /* NES status-bar text is a transfer record: shown after the next NMI
     * (the counts and hearts at InitMode5Play, t192_death_continue). */
    render_plane_defer(1u);
    draw_hud_dynamic(s_hud_id_cached);
    render_plane_defer(0u);
}

/* T-172: hide the counts and hearts for the next HUD draw without drawing
 * now (a level load then draws the HUD once, already blank). */
void roomrom_hud_preset_counts_hidden(void)
{
    if (s_hud_counts_hidden) return;
    s_hud_counts_hidden = 1u;
    s_hud_force = 1u; HUD_DIRTY();
}

void roomrom_hud_invalidate(void)
{
    s_hud_built = 0u;
    s_hud_force = 1u; HUD_DIRTY();
}

/* V2.4k: HUD position toggle. */
void roomrom_hud_set_bottom_mode(unsigned char bottom)
{
    if ((s_hud_bottom != 0u) == (bottom != 0u)) return;  /* no-op */
    HUD_DIRTY();
    ++g_hud_clear_gen;
    /* T-172: the HUD is the same in both places; a complete one moves with
     * one VRAM copy. The full rebuild (window clear + status-bar macro,
     * ~6k instructions) cost the pause-open tick a frame (t013_continue
     * t61). The rows it leaves behind are outside the moved window. */
    if (s_hud_built && s_hud_id_cached != 0xFFu) {
        const unsigned short from = (unsigned short)HUD_WIN_ROW_BASE;
        s_hud_bottom = bottom ? 1u : 0u;
        /* Copied in the next VBlank (render_plane_defer_flush): a VRAM copy
         * during the display stalls the 68000 for its whole length. */
        render_window_move_deferred(from, (unsigned short)HUD_WIN_ROW_BASE,
                                    ROOMROM_HUD_ROWS, s_hud_bottom,
                                    s_hud_bottom ? HUD_PAUSE_WINDOW_ROWS
                                                 : ROOMROM_HUD_ROWS);
        return;
    }
    /* Clear old position first (HUD tiles at HUD_WIN_ROW_BASE) */
    clear_hud_window();
    /* Flip mode */
    s_hud_bottom = bottom ? 1u : 0u;
    /* Switch Window plane position */
    if (s_hud_bottom)
        render_set_window_on_bottom(HUD_PAUSE_WINDOW_ROWS);
    else
        render_set_window_on_top(ROOMROM_HUD_ROWS);
    /* Redraw HUD at new HUD_WIN_ROW_BASE if previously drawn */
    if (s_hud_id_cached != 0xFFu) {
        roomrom_hud_draw(s_hud_id_cached, s_last_room_id_cached,
                         s_last_is_uw_cached);
    }
}

/* Phase 6 Task 6.10.6 (Step A): per-frame live overlay. Repaints just
 * the dynamic count/heart cells from g_inventory. Cheap (fewer than 20
 * VDP_setTileMapXY calls) and keeps the rupee tick / damage path
 * observable without re-running the full static macro.
 *
 * SAT DMA Lag Fix Plan D (debate 2026-05-09): dirty-gate via inventory
 * snapshot. ~99% of ticks have unchanged inventory; skipping the redraw
 * saves ~15 active-display VDP_setTileMapXY writes per skipped frame. */
static unsigned char s_status_due;
static unsigned char s_play_hud_pending;
enum { HUD_PENDING_STATUS = 1u, HUD_PENDING_OW_MAP = 2u };

/* NES source: Redux automap.asm:UpdateMapSpot / RenderMapTile.
 * Drained C: draw_redux_overworld_map / roomrom_hud_play_flush.
 * Coverage: PARTIAL(scroll commit/NMI map update); Stance: EXTEND.
 * Keep map-only work separate from the count/heart formatter cadence.
 * Reuse the existing pending byte; no extra persistent renderer state. */
void roomrom_hud_overworld_discovery_cue(void)
{
    if (s_hud_id_cached == ROOMROM_MAP_REDUX &&
        !s_last_is_uw_cached && !s_hud_bottom)
        s_play_hud_pending |= HUD_PENDING_OW_MAP;
}

void roomrom_hud_status_bar_formatted(void)
{
    s_status_due = 1u;
}

unsigned char roomrom_hud_owns_status_bar(void)
{
    return (unsigned char)(s_hud_built && !s_hud_bottom && s_hud_id_cached != 0xFFu);
}

static void hud_refresh_impl(unsigned char nes_cadence)
{
    if (s_hud_id_cached == 0xFFu)
        return; /* HUD has not been drawn yet — nothing to refresh. */
    /* T2.7: advance scale-up animation each vblank, regardless of
     * inventory-dirty state. The animation forces a redraw below so
     * the new tile makes it to VRAM. */
    hud_heart_container_anim_tick();
    unsigned char anim_active = hud_heart_container_anim_active();
    /* T-172: in play the status bar (hearts and counts) follows NES
     * World_ChangeRupees: formatted on even frames when no transfer record
     * is pending (roomrom_hud_status_bar_formatted), shown after the next
     * NMI (t050_rock_push t317 damage: NES t319). Keep changes pending. */
    if (nes_cadence && !anim_active && !s_map_cue && !s_status_due)
        return;
    s_status_due = 0u;
    if (!anim_active && !s_map_cue && !native_hud_changed() &&
        !inventory_hud_consume_dirty()) {
        return; /* Inventory unchanged + no anim — skip the VDP traffic. */
    }
    if (anim_active) {
        /* Consume any pending dirty so the next post-anim tick still
         * has a clean dirty bit for normal inventory changes. */
        (void)inventory_hud_consume_dirty();
    }
    /* T-172: NES status-bar updates are transfer records shown after the
     * next NMI; the cells are written at the start of the next tick
     * (t050_rock_push t318: a heart one frame early). */
    if (nes_cadence) {
        /* Drawn at the start of the next tick, in its VBlank (the NES NMI
         * transfer): the work leaves the busy play tick (t171_patra_sword
         * t429 overran with the hearts redraw). */
        s_play_hud_pending |= HUD_PENDING_STATUS;
        return;
    }
    render_plane_defer(1u);
    draw_hud_dynamic(s_hud_id_cached);
    render_plane_defer(0u);
}

void roomrom_hud_refresh_dynamic(void)
{
    hud_refresh_impl(0u);
}

/* Mode-5 play tick: UpdateHeartsAndRupees cadence (see above). */
void roomrom_hud_refresh_play(void)
{
    hud_refresh_impl(1u);
}

unsigned char roomrom_hud_play_pending(void)
{
    return s_play_hud_pending;
}

/* Tick start, after the VBlank process: the play tick's status-bar draw. */
void roomrom_hud_play_flush(void)
{
    const unsigned char pending = s_play_hud_pending;
    if (!pending) return;
    s_play_hud_pending = 0u;
    if (s_hud_id_cached == 0xFFu) return;
    if (pending & HUD_PENDING_STATUS)
        draw_hud_dynamic(s_hud_id_cached);
    else if ((pending & HUD_PENDING_OW_MAP) &&
             s_hud_id_cached == ROOMROM_MAP_REDUX &&
             !s_last_is_uw_cached && !s_hud_bottom)
        draw_redux_overworld_map();
}
