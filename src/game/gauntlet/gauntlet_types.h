#ifndef GAUNTLET_TYPES_H
#define GAUNTLET_TYPES_H
#include "gauntlet_run.h"
/* Ganon's Gauntlet native state (T-265). Lives in the shared scene
 * workspace while a run is active; never in the NES RAM image except the
 * installed level block/info the existing dungeon owners already read. */

/* Floor grid: 8 x 8 rooms, generated room id = row * 16 + col, so the
 * existing NES room arithmetic (E +1, W -1, S +16, N -16), pause map
 * (16 x 8, rotation/mask) and HUD map (8 x 8) work unchanged. */
#define GG_GRID 8u
#define GG_CELLS 64u
#define GG_NO_ROOM 255u
#define GG_ROOM_ID(cell) ((unsigned char)((((cell) >> 3) << 4) | ((cell) & 7u)))
#define GG_CELL_OF(room) ((unsigned char)((((room) >> 4) << 3) | ((room) & 7u)))

/* T265 Task1 reservation verified2026-11-02 (docs/audit/2026-11-02_T265_save_capacity.md). */
#define GG_SAVE_BASE 0x1500u
#define GG_SAVE_IMAGE_BYTES 448u
#define GG_SAVE_PAYLOAD_BYTES 432u

typedef enum {
    GG_OK=0, GG_BAD_INPUT, GG_NO_COMPATIBLE_CONTENT, GG_NO_RESOURCE_ROUTE,
    GG_NO_CAPACITY, GG_BAD_SAVE
} GgResult;
typedef enum {
    GG_STREAM_LAYOUT=1, GG_STREAM_ENEMIES, GG_STREAM_REWARDS,
    GG_STREAM_SHOP, GG_STREAM_GAMBLING
} GgStreamTag;

/* Generated topology of one floor (gauntlet_layout.c). ports: E1 W2 S4 N8. */
typedef struct {
    unsigned char ports[GG_CELLS];
    unsigned char loops[GG_CELLS];     /* subset of ports that are loop edges */
    unsigned char depth[GG_CELLS];     /* tree depth, 255 = unused */
    unsigned char parent_dir[GG_CELLS];/* dir index toward parent, 255 = root */
    unsigned char count, start, boss, exit;
} GgLayout;

/* T-447: Gauntlet-item treasures per floor (boss, mini-bosses, island,
 * hard room, item cellars, treasure rooms, map/compass stand-ins). */
#define GG_GX_MAX 16u

/* Current floor (persistent while the floor is installed). */
typedef struct {
    unsigned short src[GG_CELLS];      /* catalog index + 1, 0 = unused cell */
    unsigned char item[GG_CELLS];      /* generated room item, 3 = none */
    unsigned char floor;               /* 0..8 */
    unsigned char theme;               /* internal level number 1..9 */
    unsigned char theme_quest;         /* 1/2: palette and LevelInfo source */
    unsigned char start, boss, exit, shop, gamble; /* room ids, 255 = none */
    unsigned char room_count;
    unsigned char boss_kind;           /* GG_BOSS_* */
    unsigned char miniboss;            /* second boss room (treasure gift), 255 = none */
    unsigned char hard_room;           /* crowded room whose clear drops a treasure, 255 = none */
    /* T-442 (appended: probes read the fields above at fixed offsets).
     * shop / gamble / miniboss above are the first room of their role;
     * role[] names every room of every role (floors 4+ may hold several). */
    unsigned char island;              /* first water-island item room, 255 = none */
    unsigned char role[GG_CELLS];      /* GG_ROLE_* per cell */
    /* T-447 (appended): rooms holding a Gauntlet item id (gg_item_art.h);
     * their LevelBlock attr E holds GG_IT_GX. */
    unsigned char gx_count;
    unsigned char gx_room[GG_GX_MAX];
    unsigned char gx_item[GG_GX_MAX];
} GgFloor;


#define GG_ROLE_NONE 0u
#define GG_ROLE_SHOP 1u
#define GG_ROLE_GAMBLE 2u
#define GG_ROLE_MINIBOSS 3u
#define GG_ROLE_ISLAND 4u
/* Floors 4+ (index 3+) may hold several shops, gambling rooms, mini-boss
 * rooms and item cellars (user 2026-11-06); floors 1-3 hold one of each. */
#define GG_MULTI_FLOOR 3u

#define GG_BOSS_NORMAL 0u
#define GG_BOSS_DODONGO 1u
#define GG_BOSS_DIGDOGGER 2u
#define GG_BOSS_GOHMA 3u
#define GG_BOSS_GANON 4u
#define GG_BOSS_ARMOS 5u

#define GG_PHASE_NONE 0u
#define GG_PHASE_PLAY 1u
#define GG_PHASE_VICTORY 2u

typedef struct {
    GauntletRun identity;
    uint32_t frames;              /* run time in game frames */
    unsigned char themes[GAUNTLET_DUNGEONS];
    unsigned char boss_choice[GAUNTLET_DUNGEONS]; /* chosen reward id, 0 = none */
    unsigned char rooms[GAUNTLET_DUNGEONS];       /* room count per cleared floor */
    unsigned char shop_sold[GAUNTLET_DUNGEONS];   /* bit per shop offer */
    unsigned char gamble_rounds[GAUNTLET_DUNGEONS];
    unsigned char phase, slot, menu, menu_arg, deaths, mode;
    unsigned char reward_pending;      /* boss reward not yet chosen */
    unsigned char armos_floor;         /* Remix Crypt floor (Gold Armos), 255 = none */
    unsigned char in_crypt;            /* party warped to the graveyard crypt */
} GgRunState;

GgResult gg_stream_seed(const GauntletRun *run, uint8_t floor, uint8_t tag, uint32_t *out);
GgResult gg_floor_room_count(const GauntletRun *run, uint8_t floor, uint8_t *out);
#endif
