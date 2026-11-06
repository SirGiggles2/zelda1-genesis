/* NES source: Z_05.asm CheckUnderworldSecrets/CheckHasLivingMonsters (room
 *             clear moment, RoomAllDead $34D), Z_07.asm @DropItem +
 *             Z_04.asm SetUpDroppedItem (dropped item object $60),
 *             Z_01.asm GetShortcutOrItemXYForRoom (room item square).
 * Drained C: room_dispatch.c room_check_underworld_secrets,
 *            enemy_walker_bridge.c native_set_up_dropped_item (commit
 *            path mirrored here), item_object.c item_object_update (pickup,
 *            lifetime, sprite), item_dispatch.c item_take_item_for_player.
 * Coverage: NONE (no NES Gauntlet counterpart).
 * Stance: GREENFIELD Gauntlet rule on the existing $60 dropped-item object.
 *
 * Ganon's Gauntlet room-clear prize (user 2026-11-06): "when you clear a
 * room you can win anything small. Any kind of rupee, fairy, or regular
 * heart, bomb, or arrow." On the frame the room's all-dead secret trigger
 * fires (same frame the shutters open and the room item appears), one
 * small pickup is dropped as a normal $60 item object, once per room per
 * floor install. The room item still appears; the prize lands on a free
 * floor square next to the room item square so the two never overlap.
 */
#include "platform_abi.h"
#include "enemy_state.h"
#include "room_state.h"
#include "gauntlet_runtime.h"
#include "gauntlet_clear_drop.h"
#include "../enemies/enemy_loop.h"
#include "../core/core_dispatch.h"
#include "../combat/collision_dispatch.h"
#include "../world/progress_dispatch.h"
#include "../../state/game_profile.h"

extern void enrt_set_up_fairy_object(unsigned int slot);

/* Z1 dropped-item ids (Z_04 DropItemTable; Redux arrows.asm DropList). */
#define GCD_BOMB 0x00u
#define GCD_RUPEE5 0x0Fu
#define GCD_RUPEE 0x18u
#define GCD_HEART 0x22u
#define GCD_FAIRY 0x23u
#define GCD_RUPEE20 0x24u   /* MD Remix red rupee (T-317) */
#define GCD_ARROWS 0x55u    /* MD Remix arrow bundle (item_take_item: +5) */

/* 16-entry weighted tables, index = roll & 15. Original has no arrow or
 * red-rupee pickup object, so those weights go to rupees/heart/bombs. */
static const unsigned char k_original[16] = {
    GCD_RUPEE, GCD_RUPEE, GCD_RUPEE, GCD_RUPEE,
    GCD_RUPEE5, GCD_RUPEE5, GCD_RUPEE5,
    GCD_HEART, GCD_HEART, GCD_HEART, GCD_HEART,
    GCD_BOMB, GCD_BOMB, GCD_BOMB,
    GCD_FAIRY, GCD_FAIRY
};
static const unsigned char k_remix[16] = {
    GCD_RUPEE, GCD_RUPEE, GCD_RUPEE,
    GCD_RUPEE5, GCD_RUPEE5, GCD_RUPEE20,
    GCD_HEART, GCD_HEART, GCD_HEART,
    GCD_BOMB, GCD_BOMB,
    GCD_ARROWS, GCD_ARROWS, GCD_ARROWS,
    GCD_FAIRY, GCD_FAIRY
};

/* Squares around the room item square, nearest first (16 px units). */
static const signed char k_ring[24][2] = {
    { 1, 0}, {-1, 0}, { 0, 1}, { 0,-1}, { 1, 1}, {-1, 1}, { 1,-1}, {-1,-1},
    { 2, 0}, {-2, 0}, { 0, 2}, { 0,-2}, { 2, 1}, {-2, 1}, { 2,-1}, {-2,-1},
    { 1, 2}, {-1, 2}, { 1,-2}, {-1,-2}, { 2, 2}, {-2, 2}, { 2,-2}, {-2,-2}
};

/* Play-area tile columns (22 rows each) at $6530, the map GetCollidableTile
 * reads (collision_dispatch.c query_tile). */
static unsigned char play_tile(unsigned char col, unsigned char row)
{
    return RAM(0x6530u + (unsigned short)col * 22u + row); /* native_ram bulk:dyn_addr */
}

/* Item square (x, y) is on dungeon floor and every 8x8 tile under it is
 * walkable (below ObjectFirstUnwalkableTile, Remix secret tiles solid). */
static unsigned char square_open(int x, int y)
{
    unsigned char c, r, dc, dr;
    if (x < 0x20 || x > 0xD0 || y < 0x60 || y > 0xC0) return 0u;
    c = (unsigned char)(x >> 3);
    r = (unsigned char)((y - 0x40) >> 3);
    for (dc = 0u; dc < 2u; ++dc)
        for (dr = 0u; dr < 2u; ++dr)
            if (collision_moving_tile_is_obstacle(play_tile((unsigned char)(c + dc),
                                                            (unsigned char)(r + dr))))
                return 0u;
    return 1u;
}

static void pick_square(unsigned char roll, unsigned char *ox, unsigned char *oy)
{
    /* Z_01 GetShortcutOrItemXYForRoom: LevelBlockAttrsByteF bits 4-5 pick
     * one of LevelInfo_ShortcutOrItemPosArray ($6BA7); X = hi nibble,
     * Y = lo nibble * 16. The generator places that square in the region
     * the room's doors reach. */
    const unsigned char pos = RAM(0x6BA7u + (((unsigned char)F_ram_04CD_R & 0x30u) >> 4)); /* native_ram bulk:dyn_addr */
    const int ax = pos & 0xF0, ay = (pos & 0x0F) << 4;
    unsigned char i, k;
    for (i = 0u; i < 24u; ++i) {
        /* Rotate within each ring so the prize side varies per room. */
        k = i < 8u ? (unsigned char)((i + roll) & 7u)
                   : (unsigned char)(8u + ((i - 8u + roll) % 16u));
        if (square_open(ax + 16 * k_ring[k][0], ay + 16 * k_ring[k][1])) {
            *ox = (unsigned char)(ax + 16 * k_ring[k][0]);
            *oy = (unsigned char)(ay + 16 * k_ring[k][1]);
            return;
        }
    }
    *ox = (unsigned char)ax;   /* no open neighbour: the room item square */
    *oy = (unsigned char)ay;
}

/* Old Man's Diamond Ring (user 2026-11-06): every pickup slides 2 px per
 * frame toward Link (object 0) until its normal contact check takes it:
 *  - dropped items ($60 item object in the monster slots: rupees, hearts,
 *    fairies, bombs, arrows, room-clear prizes; item_object_update), and
 *  - the room item (object $13: keys, maps, compasses, treasures, boss
 *    heart containers, cellar treasures; every generated floor item is a
 *    room item), only while Z_07 MoveAndDrawRoomItem draws it and Z_01
 *    TryTakeRoomItem/TryTakeItem could take it: not taken (room flag), ObjState[$13]
 *    active (bit 7 clear; trigger 3/7 rooms keep it $FF until the secret
 *    activates it with the "item appears" tune), RoomItemId != $3F,
 *    lifetime < $F0, and not carried by a like-like/stalfos/gibdo in
 *    object 1 (that monster's position is copied over it each frame).
 * Triforce pieces ($1B) and the Triforce of Power ($0E) never move.
 * Runs in UpdateMode5Play frames (mode 5 and cellar mode 9) before the
 * room item is drawn and taken (engine/src/main.c play_update_objects). */
#define GCD_TRIFORCE 0x1Bu
#define GCD_TRIFORCE_POWER 0x0Eu
#define GCD_ROOM_ITEM_SLOT 0x13u

static void ring_pull(unsigned int slot, int lx, int ly)
{
    int x = (unsigned char)ENEMY_X(slot), y = (unsigned char)ENEMY_Y(slot);
    x += (x < lx - 1) ? 2 : (x > lx + 1) ? -2 : (lx - x);
    y += (y < ly - 1) ? 2 : (y > ly + 1) ? -2 : (ly - y);
    ENEMY_X(slot) = (unsigned char)x;
    ENEMY_Y(slot) = (unsigned char)y;
}

static void ring_magnet_tick(void)
{
    unsigned int slot;
    unsigned char mode, id, t1;
    const int lx = (unsigned char)ENEMY_X(0u), ly = (unsigned char)ENEMY_Y(0u);
    if (!gg_diamond_ring()) return;
    mode = (unsigned char)F_ram_0012_R;
    if (mode != 0x05u && !(mode == 0x09u && (unsigned char)F_ram_0011_R != 0u)) return;
    for (slot = ENEMY_LOOP_SLOT_FIRST; slot <= ENEMY_LOOP_SLOT_LAST; ++slot) {
        if ((unsigned char)ENEMY_TYPE(slot) != 0x60u) continue;
        if ((unsigned char)ENEMY_ALIVE_FLAG(slot) == 0x60u) continue;   /* not initialised yet */
        id = (unsigned char)F_ram_00AC_O2(slot);
        if (id == GCD_TRIFORCE || id == GCD_TRIFORCE_POWER) continue;
        ring_pull(slot, lx, ly);
    }
    /* Room item: the MoveAndDrawRoomItem + TryTakeItem gates. */
    if ((unsigned char)F_ram_0010_R == 0u) return;             /* UW only */
    if (progress_get_room_flag_uw_item_state() != 0u) return;
    if ((unsigned char)F_ram_00AC_O2(GCD_ROOM_ITEM_SLOT) & 0x80u) return;
    id = (unsigned char)F_BOSS_ROOM_ITEM_ID_R;                 /* RoomItemId $AB */
    if (id == 0x3Fu || id == GCD_TRIFORCE || id == GCD_TRIFORCE_POWER) return;
    if ((unsigned char)F_ram_03A8_O3(GCD_ROOM_ITEM_SLOT) >= 0xF0u) return;
    t1 = (unsigned char)ENEMY_TYPE(1u);
    if (t1 == 0x17u || t1 == 0x2Au || t1 == 0x30u) return;
    ring_pull(GCD_ROOM_ITEM_SLOT, lx, ly);
}

void gg_clear_drop_tick(void)
{
    unsigned char room, trig, roll = 0u, id, x, y;
    unsigned int slot;
    if (!gg_active()) return;
    ring_magnet_tick();
    /* UW play only, after a real clear: the all-dead trigger family
     * (1 shutters / 7 foes-for-item), RoomAllDead counted, the room had
     * foes and the party killed at least one this visit (a room of only
     * immortal bubbles/traps is not a clear). */
    if ((unsigned char)F_ram_0010_R == 0u || (unsigned char)F_ram_0012_R != 0x05u) return;
    if ((unsigned char)ROOM_MONSTER_ALL_DEAD == 0u) return;
    trig = (unsigned char)((unsigned char)F_ram_04CD_R & 0x07u);
    if (trig != 1u && trig != 7u) return;
    if ((unsigned char)F_ram_034E_R == 0u || (unsigned char)F_ram_034F_R == 0u) return;
    /* Free object slot (dropped items from the last kills may hold some). */
    for (slot = ENEMY_LOOP_SLOT_LAST; slot >= ENEMY_LOOP_SLOT_FIRST; --slot)
        if ((unsigned char)ENEMY_TYPE(slot) == 0u) break;
    if (slot < ENEMY_LOOP_SLOT_FIRST) return;   /* retry next frame */
    room = (unsigned char)F_ram_00EB_R;
    if (!gg_clear_drop_claim(room, &roll)) return;
    id = (game_profile_is_remix() ? k_remix : k_original)[roll & 15u];
    pick_square((unsigned char)(roll >> 4), &x, &y);
    /* Z_07 @DropItem + Z_04 SetUpDroppedItem commit, as the natural kill
     * drop does it (enemy_walker_bridge.c native_set_up_dropped_item). */
    core_set_type_and_clear_object(0x60u, slot);
    ENEMY_X(slot) = x;
    ENEMY_Y(slot) = y;
    ENEMY_ALIVE_FLAG(slot) = 0x60u;          /* ObjUninitialized: InitObject next pass */
    F_ram_04BF_O(slot) = 0x81u;              /* ObjAttr */
    F_ram_03A8_O3(slot) = 0xFFu;             /* Item_ObjItemLifetime */
    F_ram_00AC_O2(slot) = id;                /* Item_ObjItemId */
    if (id == GCD_FAIRY) enrt_set_up_fairy_object(slot);
}
