#ifndef GAUNTLET_RUNTIME_H
#define GAUNTLET_RUNTIME_H
/* Ganon's Gauntlet live-mode boundary (T-265). Existing owners call these
 * small hooks; every hook is a no-op unless a run is active. */
#include "platform_abi.h"
#include "game_ram_reserve.h"
#include "game_profile.h"
/* Flags live in the native reserve (GR_GAUNTLET_OFF), not new BSS. */
#define g_gg_active nes_ram[GR_GAUNTLET_OFF + 0u] /* native_ram bulk:image_ptr */
#define GG_FLAG_QUITTING nes_ram[GR_GAUNTLET_OFF + 1u] /* native_ram bulk:image_ptr */
/* GR_GAUNTLET_OFF + 2 was the shop-menu latch (T-438b); unused since T-436. */
#define GG_FLAG_FS_REQUEST nes_ram[GR_GAUNTLET_OFF + 3u] /* native_ram bulk:image_ptr */
/* Magnifying glass (MD Remix Gauntlet item, user 2026-11-05): cracked
 * bomb walls and see-through false walls stay hidden until it is owned. */
#define GG_FLAG_GLASS nes_ram[GR_GAUNTLET_OFF + 4u] /* native_ram bulk:image_ptr */
/* Golden Map / Golden Compass (user 2026-11-06): permanent for the run.
 * Bit 0 = golden map (map on every floor), bit 1 = golden compass. */
#define GG_FLAG_GOLD nes_ram[GR_GAUNTLET_OFF + 5u] /* native_ram bulk:image_ptr */
#define GG_GOLD_MAP 0x01u
#define GG_GOLD_COMPASS 0x02u
/* Old Man's Diamond Ring (user 2026-11-06, T-316 amulet reworked for the
 * Gauntlet): every dropped pickup slides to Link, never a Triforce piece. */
#define GG_DIAMOND_RING 0x04u
/* Dynamite (Remix Gauntlet, user 2026-11-06): bombs blow open any door
 * slot (walls, key doors, shutters), deal 2x damage and can hurt Link. */
#define GG_DYNAMITE 0x08u
/* Pause-menu music choice: 0 = random song per floor (default). */
#define GG_FLAG_MUSIC nes_ram[GR_GAUNTLET_OFF + 6u] /* native_ram bulk:image_ptr */
static inline unsigned char gg_active(void) { return g_gg_active; }
static inline unsigned char gg_secrets_hidden(void) { return (unsigned char)(g_gg_active && !GG_FLAG_GLASS); }

static inline unsigned char gg_golden_map(void) { return (unsigned char)(g_gg_active && (GG_FLAG_GOLD & GG_GOLD_MAP)); }
static inline unsigned char gg_golden_compass(void) { return (unsigned char)(g_gg_active && (GG_FLAG_GOLD & GG_GOLD_COMPASS)); }
/* Remix dungeon song for this floor (audio_area_song_name track), 0 =
 * not in a Remix run (the cue keeps its normal choice). */
unsigned char gg_music_track(void);
static inline unsigned char gg_diamond_ring(void) { return (unsigned char)(g_gg_active && (GG_FLAG_GOLD & GG_DIAMOND_RING)); }
static inline unsigned char gg_dynamite(void) { return (unsigned char)(g_gg_active && (GG_FLAG_GOLD & GG_DYNAMITE) && game_profile_is_remix()); }
/* Dynamite: 1 when wall slot `dir` (E,W,S,N) of `room` may be blown open. */
unsigned char gg_wall_blastable(unsigned char room, unsigned char dir);
/* Bag and Quiver (user 2026-11-06, Remix only): 99 bombs and 99 arrows. */
#define GG_BAG_QUIVER 0x10u
#define GG_BAG_QUIVER_CAP 99u
static inline unsigned char gg_bag_quiver(void) { return (unsigned char)(g_gg_active && (GG_FLAG_GOLD & GG_BAG_QUIVER)); }
/* Generated room id of the current floor's shop room, 255 = none/inactive. */
unsigned char gg_shop_room(void);
/* T-436 shop / gambling rooms are NES cave people (cave_dispatch.c): the
 * floor's old man ($4C in the room data) becomes cave type GG_CAVE_SHOP
 * (old man sprite; wares/text/flags of the NES shop GG_CAVE_SHOP_AS) or
 * GG_CAVE_GAMBLE (the NES money-making game) when he initializes. */
#define GG_CAVE_GAMBLE 0x70u
/* $6F: NES ObjAnimations frame $58 (old man tile $98, present in every
 * dungeon CHR set). $73 draws the old woman ($9A), which is not. */
#define GG_CAVE_SHOP 0x6Fu
#define GG_CAVE_SHOP_AS 0x77u
/* Cave type for the old man of `room`, 0 = not a Gauntlet shop/gamble room. */
unsigned char gg_room_cave_person(unsigned char room);
/* T-442: 1 when `room` is the current floor's water-island item room (its
 * room item may also be taken by Link's boomerang, gauntlet_clear_drop.c). */
unsigned char gg_island_room(unsigned char room);
/* T-442: 1 in the island room while the magic boomerang is owned: the
 * shared boomerang takes the room item on touch (cave_try_take_item). */
unsigned char gg_island_boomerang(void);
/* T-443 Compass / Golden Compass map marks: per generated cell (row * 8 +
 * col) of the current floor, GG_MARK_*. Callers gate on the compass. The
 * table changes only when *epoch changes. 0 when no run. */
#define GG_MARK_NONE 0u
#define GG_MARK_SHOP 1u     /* gold */
#define GG_MARK_ITEM 2u     /* green: big item in the room or its item cellar */
#define GG_MARK_GAMBLE 3u   /* purple */
const unsigned char *gg_marks(unsigned char *epoch);
/* Shop wares (Z1 item ids) and prices of the current floor: always three. */
void gg_shop_stock(unsigned char ware[3], unsigned char price[3]);
/* 1 in the current floor's Gauntlet shop room. */
unsigned char gg_shop_here(void);
/* Gauntlet shop: refill empty ($3F) or no-longer-useful slots; returns the
 * changed-slot mask (0 outside the shop). */
unsigned char gg_shop_refill(unsigned char ware[3], unsigned char price[3]);
/* Gauntlet shop: a ware (Z1 item id) was bought. */
void gg_shop_bought(unsigned char item);
/* Gauntlet shop / gambling rooms: Link's walker step; the old man and both
 * fires are solid (clears the move bits [0F]); no line below the old man. */
void gg_cave_bodies_block(void);

/* File Select row 2: begin a new run for the selected file (the profile is
 * loaded first by the normal handoff). Returns 0 if the run cannot start. */
unsigned char gg_begin(unsigned char slot);
/* Installed LevelBlock (768) / LevelInfo (256) image of the current floor. */
const unsigned char *gg_level_block(void);
const unsigned char *gg_level_info(void);
/* Generated room -> captured source room for renderer lookups. */
unsigned char gg_source_room(unsigned char room, unsigned char *quest,
                             unsigned char *level, unsigned char *src_room);
/* Triforce taken (mode 12 end). Returns 1 when the Gauntlet owns the exit. */
unsigned char gg_on_floor_cleared(void);
/* Zelda rescued (GameMode $13 request). Returns 1 when handled. */
unsigned char gg_on_victory(void);
/* GameMode 8 tick while a run is active (death / reward / shop / intro). */
unsigned char gg_menu_update(void);
/* Per gameplay frame (mode 5): run clock and the shop room merchant. */
void gg_play_tick(unsigned char room, short link_x, short link_y, unsigned char link_dir);
/* T-435: current run seed as eight hex digits + NUL. Returns 0 (out
 * untouched) when no run is active. */
unsigned char gg_seed_text(char *out);
/* T-438: current floor 1..9 (pause sheet header), 0 when no run. */
unsigned char gg_floor_number(void);
/* Ganon: sword may finish brown Ganon in the Gauntlet finale. */
unsigned char gg_ganon_sword_finish(void);
/* Draw a wall face for walls/false walls at generated doors. */
const unsigned char *gg_wall_face(unsigned char dir);
#endif
