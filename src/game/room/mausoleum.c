/* NES source: ordinary Armos/recorder/OW secret-flag mechanisms.
 * Drained C: enemy_loop, enemy_walker_bridge, weapon_wield_flute, ow_render.
 * Coverage: Redux Q1/Q2 outdoor mausoleum only.
 * Stance: EXTEND existing owners with user-authored room content. */
#include "mausoleum.h"
#include "mausoleum_boss.h"
#include "mausoleum_rules.h"
#include "mausoleum_art.h"
#include "mausoleum_emblem.h"
#include "mausoleum_reward_art.h"
#include "mausoleum_reveal.h"
#include "room_dispatch.h"
#include "../cave/cave_dispatch.h"
#include "../enemies/enemy_dispatch.h"
#include "../enemies/enemy_render.h"
#include "../world/render/ow_render.h"
#include "../../state/game_profile.h"
#include "../../state/game_ram_reserve.h"
#include "../../state/enemy_state.h"
#include "../../state/room_state.h"
#include "../../state/world_state.h"
#include "../../state/inventory.h"
#include "render_abi.h"
#include "../../../engine/src/vram_layout.h"

#define MAUSOLEUM_ROOM 0x41u
#define OPEN_FLAG 0x20u
#define ROOM_TOP 64u
#define GRAVE_COL 12u
#define GRAVE_ROW 7u
#define FINAL_MOTION 33u
/* OW never uses the UW boss-specific palette-3 bank. Adjacent ordinary
 * subpalette-3 pair cache starts after this 64-tile allocation. */
#define ART_BASE ROOMROM_BOSS_SUBPAL3_TILE_BASE
_Static_assert(sizeof mausoleum_art <= ROOMROM_BOSS_SUBPAL3_TILE_COUNT * 32u,
               "mausoleum art exceeds borrowed OW bank");
_Static_assert(sizeof(MausoleumState) == GR_MAUSOLEUM_SIZE, "mausoleum room-state budget");
#define encounter (*(MausoleumState *)(void *)(nes_ram + GR_MAUSOLEUM_OFF))
static const unsigned char guards[16][2] = {
    {9,4},{12,4},{15,4},{18,4},{21,4},
    {9,7},{21,7},{9,10},{21,10},{9,13},{21,13},
    {9,16},{12,16},{15,16},{18,16},{21,16}
};

unsigned char mausoleum_room(unsigned char room)
{
    return room == MAUSOLEUM_ROOM && game_profile_is_remix();
}

static unsigned char current_room(void)
{
    return cave_current_id() == 0u && CUR_LEVEL == 0u &&
           ROOM_LINK_CELLAR_FLAG == 0u &&
           mausoleum_room(ROOM_CUR_ROOM_ID);
}

static unsigned char solved(void)
{
    /* Existing OW flags are serialized in the selected quest's save record. */
    return (F_ram_067F_X(MAUSOLEUM_ROOM) & OPEN_FLAG) != 0u;
}

unsigned char mausoleum_stairs(unsigned char room, unsigned char tile)
{
    return mausoleum_room(room) && solved() && tile >= 0x70u && tile <= 0x73u;
}

/* PAL3[7/8] share the existing orange/white. [4] stays black for
 * the HUD overlay. Reserve [5/9] for gold/gray only in this room. */
void mausoleum_palette(unsigned short *pal)
{
    if (!current_room()) return;
    pal[5] = 0x00CEu;
    pal[9] = 0x0666u;
}

void mausoleum_load_art(void)
{
    static const unsigned short gold=0x00CEu, gray=0x0666u;
    if (encounter.art_loaded) return;
    render_chr_upload(ART_BASE * 32u, mausoleum_art, sizeof mausoleum_art);
    render_cram_subrange_upload(3u * 16u + 5u, &gold, 1u);
    render_cram_subrange_upload(3u * 16u + 9u, &gray, 1u);
    encounter.art_loaded = 1u;
}

_Static_assert(sizeof emblem_art <= ROOMROM_BOSS_SUBPAL3_TILE_COUNT * 32u,
               "mausoleum emblem exceeds borrowed cave bank");

void mausoleum_load_emblem(void)
{
    static const unsigned short gold = 0x00CEu;
    static const unsigned short bar_dark = 0x0006u, bar_red = 0x068Eu;
    encounter.art_loaded = 0u;
    render_chr_upload(ART_BASE * 32u, emblem_art, sizeof emblem_art);
    render_cram_subrange_upload(3u * 16u + 5u, &gold, 1u);
    /* The existing boss bar uses PAL3[10/12], which normal caves do not load. */
    render_cram_subrange_upload(3u * 16u + 10u, &bar_dark, 1u);
    render_cram_subrange_upload(3u * 16u + 12u, &bar_red, 1u);
    if (mausoleum_boss_reward_phase() >= MBR_OPEN) {
        const unsigned char frame = mausoleum_boss_opening() >> 2;
        static const unsigned short stone = 0x0666u;
        render_chr_upload(ROOMROM_BOSS_TILE_BASE * 32u,
            mausoleum_reward_art[frame > 8u ? 8u : frame], 2048u);
        render_cram_subrange_upload(3u * 16u + 9u, &stone, 1u);
    }
}

/* The cave layout is prepared during the descent, before
 * mausoleum_boss_enter restores the reward phase from the saved defeat
 * flag; read that same flag (room41 bit0x10, mb_reward_reentry) so a
 * re-entry lays out the opened pedestal instead of the closed emblem. */
static unsigned char floor_opened(void)
{
    const unsigned char phase = mausoleum_boss_reward_phase();
    if (phase != MBR_NONE) return phase >= MBR_OPEN;
    return (F_ram_067F_X(MAUSOLEUM_ROOM) & 0x10u) != 0u;
}

unsigned short mausoleum_emblem_word(unsigned char col, unsigned char row)
{
    if (col < 12u || col >= 20u || row < 8u || row >= 16u) return 0u;
    if (floor_opened())
        return (unsigned short)(0x6000u | (ROOMROM_BOSS_TILE_BASE +
            (row - 8u) * 8u + col - 12u));
    return (unsigned short)(0x6000u |
        (ART_BASE + emblem_tiles[(row - 8u) * 8u + col - 12u]));
}

/* NES source: cave room paint. Drained C: ow_render set_tile/publish.
 * Coverage: custom reward overlay only. Stance: EXTEND existing room owner.
 * Every opening frame remains ordinary walkable floor in the native cache. */
void mausoleum_reward_repaint(void)
{
    const unsigned char frame = mausoleum_boss_opening() >> 2;
    static const unsigned short stone = 0x0666u;
    if (cave_current_id() != CAVE_ID_MAUSOLEUM) return;
    if (!render_vram_queue_words(ROOMROM_BOSS_TILE_BASE * 32u,
        (const unsigned short *)(const void *)mausoleum_reward_art[frame > 8u ? 8u : frame],
        1024u)) return;
    render_cram_subrange_upload(3u * 16u + 9u, &stone, 1u);
    for (unsigned char col = 12u; col < 20u; ++col)
        for (unsigned char row = 8u; row < 16u; ++row)
            roomrom_ow_room_render_set_tile(col, row, 0x24u);
    roomrom_ow_room_render_publish_play_area_tiles();
}

/* NES source: Z_02 Sub0_Flash backdrop alias ($3F00) and palette cycling.
 * Drained C: transfer_buf_drain render_cram_write_color.
 * Coverage: custom Master Sword reveal light (mausoleum_reveal.h).
 * Stance: EXTEND the room CRAM owner. PAL3[5]/[9] are this room's own
 * gold/stone; CRAM[0] (backdrop) is saved on tick 0 and restored after each
 * flash. Writes every tick, so a pause/fade restore heals on the next tick.
 * tick >= MB_REVEAL_END restores the resting colors. */
void mausoleum_reward_light(unsigned short tick, unsigned short *backdrop)
{
    static const unsigned short gold[5] = {0x00CEu, 0x02EEu, 0x06EEu, 0x0AEEu, 0x0EEEu};
    static const unsigned short stone[5] = {0x0666u, 0x068Au, 0x06ACu, 0x08CEu, 0x0CEEu};
    /* Backdrop flashes, 4 ticks per color: pillar reaches the ceiling (soft),
     * sword strikes the pedestal (white-out), final chord (gold). */
    static const unsigned short reach[3] = {0x0026u, 0x0024u, 0x0002u};
    static const unsigned short strike[7] = {0x0EEEu, 0x0EEEu, 0x0AEEu, 0x06CEu,
                                             0x02AEu, 0x006Eu, 0x0026u};
    static const unsigned short final_hit[3] = {0x06CEu, 0x006Eu, 0x0026u};
    static const struct { unsigned short start; unsigned char count; const unsigned short *colors; }
        flashes[3] = {{MB_REVEAL_FULL, 3u, reach}, {MB_REVEAL_IMPACT, 7u, strike},
                      {MB_REVEAL_FINAL, 3u, final_hit}};
    const unsigned char glow = tick >= MB_REVEAL_END ? 0u : mb_reveal_glow(tick);
    if (cave_current_id() != CAVE_ID_MAUSOLEUM) return;
    render_cram_write_color_if_changed(3u * 16u + 5u, gold[glow]);
    render_cram_write_color_if_changed(3u * 16u + 9u, stone[glow]);
    if (tick == 0u) render_cram_read(backdrop, 1u);
    for (unsigned char i = 0u; i < 3u; ++i) {
        const unsigned short end = (unsigned short)(flashes[i].start + 4u * flashes[i].count);
        if (tick >= flashes[i].start && tick < end) {
            render_cram_write_color_if_changed(0u, flashes[i].colors[(tick - flashes[i].start) >> 2]);
            return;
        }
        if (tick == end) break;
    }
    if (tick >= MB_REVEAL_FULL) render_cram_write_color_if_changed(0u, *backdrop);
}

unsigned char mausoleum_enter(unsigned char room, unsigned char overworld)
{
    mausoleum_boss_reset();
    encounter = (MausoleumState){0};
    if (!overworld || !mausoleum_room(room)) return 0u;
    if (solved()) {
        encounter.killed = 65535u;
        encounter.motion = FINAL_MOTION;
    }
    mausoleum_load_art();
    return 1u;
}

unsigned char mausoleum_guard(unsigned int slot)
{
    return slot >= 1u && slot <= 11u && current_room() &&
           (encounter.active & (1u << slot)) && ENEMY_TYPE(slot) == 0x1Eu;
}

unsigned short mausoleum_guard_word(unsigned char tile, unsigned short word)
{
    if (tile < 0xA0u || tile >= 0xB0u || (tile & 1u)) return word;
    return (unsigned short)((word & 0x9800u) | 0x6000u |
        (ART_BASE + MAUSOLEUM_AWAKE_ART + tile - 0xA0u));
}

static unsigned char dormant(unsigned char id)
{
    if (encounter.killed & (1u << id)) return 0u;
    for (unsigned char slot = 1u; slot <= 11u; ++slot)
        if ((encounter.active & (1u << slot)) &&
            mausoleum_guard_id(&encounter, slot) == id) return 0u;
    return 1u;
}

/* Returns a tile override in the interior. A zero word asks the normal
 * renderer for the raw tile's word. Boundaries and exits use source data. */
unsigned char mausoleum_tile(unsigned char col, unsigned char row,
                             unsigned char *raw, unsigned short *word)
{
    unsigned char live = current_room() && MODE_VALUE == 5u;
    unsigned char open = solved();
    unsigned char shift = open ? 8u : 0u;
    unsigned char left;
    if (col < 4u || col >= 28u || row < 2u || row >= 20u) return 0u;
    if (live && encounter.motion) shift = (encounter.motion - 1u) >> 2;
    left = GRAVE_COL + shift;
    *word = 0u;
    *raw = 0x26u;
    if (col >= left && col < left + 8u && row >= GRAVE_ROW && row < GRAVE_ROW + 8u) {
        *raw = 0xBCu; /* existing solid grave collision */
        *word = (unsigned short)(0x6000u |
            (ART_BASE + grave_tiles[(row - GRAVE_ROW) * 8u + col - left]));
    } else if (shift == 8u && col >= 15u && col < 17u && row >= 10u && row < 12u) {
        *raw = (unsigned char)(0x70u + (col - 15u) * 2u + row - 10u);
    } else if (!open) {
        for (unsigned char id = 0u; id < 16u; ++id) {
            unsigned char x = guards[id][0], y = guards[id][1];
            if (col < x || col >= x + 2u || row < y || row >= y + 2u) continue;
            if (!live || dormant(id)) {
                unsigned char part = (col - x) * 2u + row - y;
                *raw = 0xC0u + part;
                *word = (unsigned short)(0x6000u | (ART_BASE + MAUSOLEUM_STATUE_ART + part));
            }
            break;
        }
    }
    return 1u;
}

static void repaint(unsigned char x, unsigned char y, unsigned char w, unsigned char h)
{
    for (unsigned char col = x; col < x + w; ++col)
        for (unsigned char row = y; row < y + h; ++row) {
            unsigned char raw;
            unsigned short word;
            if (mausoleum_tile(col, row, &raw, &word))
                roomrom_ow_room_render_set_tile(col, row, raw);
        }
}

static void open_grave(void)
{
    unsigned short slots = encounter.active;
    if (solved() || !mausoleum_open(&encounter)) return;
    /* Remove active actors directly. The death/drop pipeline is for combat. */
    for (unsigned char slot = 1u; slot <= 11u; ++slot) {
        if (!(slots & (1u << slot)) || ENEMY_TYPE(slot) != 0x1Eu) continue;
        ENEMY_TYPE(slot) = 0u;
        ENEMY_METASTATE(slot) = 0u;
        ENEMY_ALIVE_FLAG(slot) = 0xFFu;
        g_enemy_render_count[slot] = 0u;
    }
    room_mark_room_visited();
    for (unsigned char id = 0u; id < 16u; ++id)
        repaint(guards[id][0], guards[id][1], 2u, 2u);
    roomrom_ow_room_render_publish_play_area_tiles();
    roomrom_ow_room_render_prepare_drop();
}

unsigned char mausoleum_recorder(void)
{
    if (!current_room()) return 0u;
    open_grave();
    return 1u;
}

static unsigned char pressing(short x, short y, short size)
{
    short lx = (short)LINK_X + 8;
    short ly = (short)LINK_Y + 12;
    switch (LINK_DIR) {
    case 1u: return lx <= x && lx + 12 >= x && ly >= y - 3 && ly < y + size + 3;
    case 2u: return lx >= x + size && lx - 12 <= x + size && ly >= y - 3 && ly < y + size + 3;
    case 4u: return ly <= y && ly + 12 >= y && lx >= x - 3 && lx < x + size + 3;
    case 8u: return ly >= y + size - 4 && ly - 12 <= y + size && lx >= x - 3 && lx < x + size + 3;
    default: return 0u;
    }
}

unsigned char mausoleum_touch(void)
{
    if (!current_room()) return 0u;
    if (solved()) return 1u;
    for (unsigned char id = 0u; id < 16u; ++id) {
        unsigned char x = guards[id][0], y = guards[id][1];
        if (!pressing(x * 8u, ROOM_TOP + y * 8u, 16) || !dormant(id)) continue;
        unsigned int slot = enemy_find_empty_monster_slot();
        if (slot) {
            mausoleum_assign(&encounter, (unsigned char)slot, id);
            enemy_loop_wake_mausoleum(slot, x * 8u, ROOM_TOP + y * 8u);
            repaint(x, y, 2u, 2u);
            roomrom_ow_room_render_publish_play_area_tiles();
        }
        return 1u;
    }
    if (mausoleum_can_push(&encounter, F_ram_0665_R) &&
        pressing(GRAVE_COL * 8u, ROOM_TOP + GRAVE_ROW * 8u, 64))
        open_grave();
    return 1u;
}

void mausoleum_tick(void)
{
    if (!current_room()) return;
    for (unsigned char slot = 1u; slot <= 11u; ++slot) {
        unsigned short bit = (unsigned short)(1u << slot);
        if (!(encounter.active & bit) || ENEMY_TYPE(slot) == 0x1Eu) continue;
        mausoleum_mark_killed(&encounter, mausoleum_guard_id(&encounter, slot));
        encounter.active &= (unsigned short)~bit;
    }
    if (encounter.motion && encounter.motion < FINAL_MOTION) {
        ++encounter.motion;
        if ((encounter.motion & 3u) == 1u) {
            repaint(GRAVE_COL, GRAVE_ROW, 16u, 8u);
            roomrom_ow_room_render_publish_play_area_tiles();
        }
    }
}
