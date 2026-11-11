/* NES source: none for the spells themselves (MD Remix Gauntlet items, user
 *             2026-11-06). Building blocks: Z_01 CheckMonsterBombOrFire
 *             Collision (fire damage type $20), Z_01 HarmLink /
 *             Link_BeHarmed (Nayru gate), Z_05 InitMode3 (floor entrance),
 *             Z_07 UpdateFire (fire art $5C/$5E, 4-frame H-flip flicker).
 * Drained C: collision_dispatch.c collision_handle_monster_weapon_collision
 *            + link_collision_begin_shove (Din), link_collision_dispatch.c
 *            harm gates (Nayru), gauntlet_runtime.c pause CONTINUE (Farore).
 * Coverage: PARTIAL (new rules extend existing combat and warp owners).
 * Stance: EXTEND.
 * State: owned bits + live effect timers in the native Gauntlet reserve
 *        (gauntlet_spells.h map); ticks only in GameMode 5 play updates. */
#include "gauntlet_spells.h"
#include "gauntlet_runtime.h"
#include "render_abi.h"
#include "player_state.h"
#include "../../state/inventory.h"
#include "../../state/game_profile.h"
#include "../core/core_dispatch.h"
#include "../world/render/sprite_slots.h"
#include "../world/render/ground_shadow.h"
#include "../world/render/green_rupee.h"
#include "../../../engine/src/vram_layout.h"

#define DIN_ROOM   nes_ram[GR_GAUNTLET_OFF + 2u]  /* native_ram bulk:image_ptr */
#define DIN_T      nes_ram[GR_GAUNTLET_OFF + 8u]  /* native_ram bulk:image_ptr */
#define DIN_X      nes_ram[GR_GAUNTLET_OFF + 9u]  /* native_ram bulk:image_ptr */
#define DIN_Y      nes_ram[GR_GAUNTLET_OFF + 10u] /* native_ram bulk:image_ptr */
#define NAYRU_T    nes_ram[GR_GAUNTLET_OFF + 11u] /* native_ram bulk:image_ptr */
#define FARORE_T   nes_ram[GR_GAUNTLET_OFF + 12u] /* native_ram bulk:image_ptr */
#define DIN_HIT_LO nes_ram[GR_GAUNTLET_OFF + 14u] /* native_ram bulk:image_ptr */
#define DIN_HIT_HI nes_ram[GR_GAUNTLET_OFF + 15u] /* native_ram bulk:image_ptr */

#define GAME_MODE   F_ram_0012_R
#define GAME_SUB    F_ram_0013_R
#define IS_UPDATING F_ram_0011_R

/* NES fire $5C/$5E = item atlas pairs 38 (left) and 40 (right): one 16x16
 * column-major sprite, NES sprite palette 2. */
#define FIRE_TILE (ROOMROM_ITEM_TILE_BASE + ROOMROM_ITEM_TILE_CANDLE_FIRE_F0)

/* 8x16 item sprites redrawn from the N64 inventory icons. Each has a
 * faceted shell around a flame, star, or swirling orb. The two cast
 * sprites keep their original pixels and palettes. */
enum { DIN_ICON, NAYRU_ICON, FARORE_ICON, NAYRU_CAST, FARORE_CAST };
static const struct {
    unsigned short tile;
    unsigned char palette, shade;
    char pixels[16][9];
} k_art[] = {
    { 1508u, RENDER_PAL3, 6u, {
        "00000000", "00032000", "00321200", "03211120",
        "32131112", "32133112", "31323212", "31233212",
        "31333312", "32233212", "32222112", "03211120",
        "00321200", "00032000", "00000000", "00000000" } },
    { 1514u, RENDER_PAL2, 1u, {
        "00000000", "00032000", "00321200", "03211120",
        "32111112", "32131112", "31232112", "31333212",
        "31232112", "32131112", "32111112", "03211120",
        "00321200", "00032000", "00000000", "00000000" } },
    { 1298u, RENDER_PAL3, GREEN_RUPEE_PAL_SHADE, {
        "00000000", "00032000", "00321200", "03211120",
        "32111112", "32233212", "31322112", "31323312",
        "31231212", "32122212", "32111112", "03211120",
        "00321200", "00032000", "00000000", "00000000" } },
    { 1510u, RENDER_PAL2, 1u, {
        "00000000", "00011000", "00133100", "01332210",
        "01322210", "13222221", "13222221", "12222221",
        "12222221", "12222221", "01222210", "01222210",
        "00122100", "00011000", "00000000", "00000000" } },
    { 1512u, RENDER_PAL1, 1u, {
        "00000000", "00000000", "00333300", "03111130",
        "31222213", "32111213", "32121213", "32122213",
        "32111113", "31222223", "03111130", "00333300",
        "00030000", "00003000", "00000300", "00000000" } },
};
static const unsigned char k_cost[3] = { GG_DIN_COST, GG_NAYRU_COST, GG_FARORE_COST };

static unsigned char art_pixel(char pixel, unsigned char shade)
{
    return pixel == '0' ? 0u : (unsigned char)(pixel - '1' + shade);
}

void gg_spell_art_upload(void)
{
    unsigned char px[64], s, row, x;
    for (s = 0u; s < sizeof k_art / sizeof k_art[0]; ++s) {
        for (row = 0u; row < 16u; ++row)
            for (x = 0u; x < 4u; ++x)
                px[row * 4u + x] = (unsigned char)(
                    (art_pixel(k_art[s].pixels[row][x * 2u], k_art[s].shade) << 4) |
                    art_pixel(k_art[s].pixels[row][x * 2u + 1u], k_art[s].shade));
        render_chr_upload((unsigned short)(k_art[s].tile * 32u), px, sizeof px);
    }
}

static unsigned short spell_art_attr(unsigned char art)
{
    return RENDER_TILE_ATTR_FULL(k_art[art].palette, 0, 0, 0, k_art[art].tile);
}

static unsigned char spell_index(unsigned char slot)
{
    return (unsigned char)(slot - LOADOUT_SLOT_DIN);
}

unsigned char gg_spell_owned(unsigned char slot)
{
    if (!loadout_is_spell(slot) || !gg_active() || !game_profile_is_remix()) return 0u;
    return (unsigned char)((GG_FLAG_SPELLS >> spell_index(slot)) & 1u);
}

unsigned short gg_spell_icon_attr(unsigned char slot)
{
    return spell_art_attr(loadout_is_spell(slot) ? spell_index(slot) : DIN_ICON);
}

void gg_spell_cancel(void)
{
    DIN_T = 0u; NAYRU_T = 0u; FARORE_T = 0u;
    DIN_HIT_LO = 0u; DIN_HIT_HI = 0u;
}

void gg_spell_reset(void)
{
    GG_FLAG_SPELLS = 0u;
    gg_spell_cancel();
}

unsigned char gg_nayru_active(void)
{
    return (unsigned char)(NAYRU_T != 0u && gg_active());
}

unsigned char gg_din_ring(unsigned char *cx, unsigned char *cy, unsigned char *r)
{
    if (!DIN_T || !gg_active() || DIN_ROOM != F_ram_00EB_R) return 0u;
    *cx = DIN_X;
    *cy = DIN_Y;
    *r = (unsigned char)(GG_DIN_R0 + (DIN_T - 1u) * GG_DIN_R_STEP);
    return 1u;
}

unsigned char gg_din_hit_taken(unsigned int m)
{
    return (unsigned char)(m >= 16u ||
        ((m < 8u ? DIN_HIT_LO : DIN_HIT_HI) & (1u << (m & 7u))) != 0u);
}

void gg_din_mark_hit(unsigned int m)
{
    if (m < 8u) DIN_HIT_LO = (unsigned char)(DIN_HIT_LO | (1u << m));
    else if (m < 16u) DIN_HIT_HI = (unsigned char)(DIN_HIT_HI | (1u << (m - 8u)));
}

void gg_spell_cast(unsigned char slot, unsigned char player)
{
    const unsigned char i = spell_index(slot);
    const PlayerState *p;
    if (!gg_spell_owned(slot) || GAME_MODE != 0x05u || F_ram_0010_R == 0u) return;
    if (player >= 4u) player = 0u;
    p = &PLAYER(player);
    /* One live cast per spell; Farore only where the warp is meaningful. */
    if ((i == 0u && DIN_T) || (i == 1u && NAYRU_T) || FARORE_T) return;
    if (i == 2u && !gg_floor_warp_ok()) return;
    if (inventory_rupees_current() < k_cost[i]) return;
    inventory_rupee_debit_immediate(k_cost[i]);
    inventory_hud_mark_dirty();
    switch (i) {
    case 0u:
        DIN_T = 1u;
        DIN_ROOM = F_ram_00EB_R;
        DIN_X = (unsigned char)(p->x + 8);
        DIN_Y = (unsigned char)(p->y + 8);
        DIN_HIT_LO = 0u; DIN_HIT_HI = 0u;
        core_play_effect(4u);                 /* candle fire */
        break;
    case 1u:
        NAYRU_T = GG_NAYRU_UNITS;
        F_ram_0602_R = 0x02u;                 /* Tune1: item appears */
        break;
    default:
        FARORE_T = 1u;
        F_ram_0602_R = 0x10u;                 /* Tune1: recorder */
        break;
    }
}

void gg_spell_tick(void)
{
    if (DIN_T) {
        if (DIN_ROOM != F_ram_00EB_R || ++DIN_T > GG_DIN_FRAMES) {
            DIN_T = 0u; DIN_HIT_LO = 0u; DIN_HIT_HI = 0u;
        }
    }
    if (NAYRU_T && (F_ram_0015 & 3u) == 0u) --NAYRU_T;
    if (FARORE_T && ++FARORE_T > GG_FARORE_FRAMES) {
        FARORE_T = 0u;
        if (gg_floor_warp_ok()) {
            /* The Gauntlet pause CONTINUE: GameMode 3 at the floor start. */
            gg_spell_cancel();
            GAME_MODE = 0x03u; GAME_SUB = 0u; IS_UPDATING = 0u;
        }
    }
}

/* ---- presentation -------------------------------------------------------- */

/* cos(k * 22.5 deg) * 64, k = 0..15; sin = entry k + 12 (mod 16). */
static const signed char k_cos16[16] = {
    64, 59, 45, 24, 0, -24, -45, -59, -64, -59, -45, -24, 0, 24, 45, 59
};

static short orbit(unsigned char k, unsigned char r, unsigned char sine)
{
    return (short)(((short)k_cos16[(unsigned char)(k + (sine ? 12u : 0u)) & 15u] * (short)r) / 64);
}

/* Up to eight 8x16/16x16 sprites around a centre, four per decor call. */
static unsigned short ring_sprites(unsigned short first, unsigned short last,
                                   short cx, short cy, unsigned char r, unsigned char phase,
                                   unsigned char n, unsigned char half_w,
                                   unsigned char size, unsigned short attr)
{
    ground_shadow_actor_t a[4];
    unsigned char i, c = 0u;
    for (i = 0u; i < n; ++i) {
        const unsigned char k = (unsigned char)(phase + i * (16u / n));
        a[c].x = (short)(cx + orbit(k, r, 0u) - half_w);
        a[c].y = (short)(cy + orbit(k, r, 1u) - 8 + ROOMROM_PLAY_SPRITE_DY);
        a[c].body_slot = ROOMROM_SPRITE_SLOT_LINK;
        if (++c == 4u || i + 1u == n) {
            first = world_decor_append(first, last, a, c, size, attr);
            c = 0u;
        }
    }
    return first;
}

unsigned short gg_spell_append_sprites(unsigned short first, unsigned short last)
{
    const short lx = (short)(PLAYER(0).x + 8), ly = (short)(PLAYER(0).y + 8);
    unsigned char cx, cy, r;
    if (!gg_active() || !(DIN_T | NAYRU_T | FARORE_T)) return first;
    if (gg_din_ring(&cx, &cy, &r)) {
        /* UpdateFire flicker: the pair H-flips every four frames. */
        const unsigned char flip = (unsigned char)((F_ram_0015 >> 2) & 1u);
        first = ring_sprites(first, last, cx, cy, r, 0u, 8u, 8u, RENDER_SPRITE_SIZE(2, 2),
                             RENDER_TILE_ATTR_FULL(RENDER_PAL3, 0, 0, flip, FIRE_TILE));
    }
    /* Nayru: four crystals circle Link; they blink in the last two seconds. */
    if (NAYRU_T && (NAYRU_T > 30u || (F_ram_0015 & 4u)))
        first = ring_sprites(first, last, lx, ly, 14u, (unsigned char)(F_ram_0015 >> 2), 4u, 4u,
                               RENDER_SPRITE_SIZE(1, 2), spell_art_attr(NAYRU_CAST));
    /* Farore: four wind orbs spiral in to Link before the warp. */
    if (FARORE_T)
        first = ring_sprites(first, last, lx, ly,
                             (unsigned char)(32u - (FARORE_T * 32u) / (GG_FARORE_FRAMES + 1u)),
                             (unsigned char)(FARORE_T >> 1), 4u, 4u,
                               RENDER_SPRITE_SIZE(1, 2), spell_art_attr(FARORE_CAST));
    return first;
}
