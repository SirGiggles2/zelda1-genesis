/* NES source: Z_05 InitMode8/UpdateMode8ContinueQuestion (menu screen
 *             presentation), Z_01 TakeItem (awards), Z_05 InitMode2/3
 *             (staged level load), Variables.inc Items/WorldFlags.
 * Drained C: mode_continue_question.c screen hooks, item_dispatch.c
 *             item_take_item, level_info_install.c installer.
 * Coverage: NONE (no NES Gauntlet counterpart).
 * Stance: GREENFIELD run owner (T-265/T-266/T-268). All run state lives in
 *         the shared scene workspace; the existing dungeon owners read the
 *         installed LevelBlock/LevelInfo image unchanged.
 */
#include "platform_abi.h"
#include "gauntlet_runtime.h"
#include "gauntlet_floor.h"
#include "gauntlet_layout.h"
#include "gauntlet_catalog.h"
#include "gauntlet_save.h"
#include "gauntlet_spells.h"
#include "../../state/scene_workspace.h"
#include "../../state/inventory.h"
#include "../../state/loadout.h"
#include "../../state/save_serializer.h"
#include "../../state/game_profile.h"
#include "../../state/save_game.h"
#include "../player/fairy_abilities.h"
#include "../items/item_dispatch.h"
#include "../room/room_dispatch.h"
#include "../world/transfer_buf_drain.h"
#include "../world/level_info_install.h"
#include "../core/core_dispatch.h"
#include "../dungeon/uw_render.h"
#include "../dungeon/cellar_meta.h"
#include "../dungeon/uw_map_builder.h"
#include "../combat/collision_dispatch.h"
#include "../cave/cave_dispatch.h"
#include "../room/mausoleum_boss.h"
#include "audio_abi.h"
#include "enemy_state.h"   /* ENEMY_TYPE (T-436 cave bodies) */
#include "../options/options_consumer.h"
#include "../../../engine/src/engine_state.h"
#include "../items/gg_item_art.h"   /* T-447 Gauntlet item ids */

/* SGDK frame counter (sys.c) and VDP HV counter: run-seed entropy only. */
extern volatile unsigned int vtimer;
#define GG_HVCOUNTER (*(volatile unsigned short *)0xC00008u)
/* Inventory cells (Variables.inc Items $657..$67E). */
#define INV(a) RAM(a) /* native_ram bulk:dyn_addr */

#define s_quitting GG_FLAG_QUITTING

/* Genesis presentation (engine/src/main.c, shared with GameMode 8). */
extern void roomrom_mode8_blank(void);
extern void roomrom_mode8_text(unsigned char nes_row, unsigned char nes_col,
                               const unsigned char *tiles, unsigned char n,
                               unsigned char subpal);
extern void roomrom_mode8_cursor(void);
extern void roomrom_mode8_show(void);
extern void roomrom_main_set_quest(unsigned char quest);

#define GAME_MODE F_ram_0012_R
#define GAME_SUB F_ram_0013_R
#define IS_UPDATING F_ram_0011_R
/* Run screens read the PHYSICAL pad: A confirms, B backs out. $F8 holds
 * NES bits after the A/B swap (main.c effective_ab_swap: Original always,
 * Remix by option), where physical B arrives as NES A and would buy. */
static unsigned char menu_buttons(void)
{
    const unsigned char b = F_ram_00F8_R;
    if (!(options_consumer_get_ab_swap() || !game_profile_is_remix())) return b;
    return (unsigned char)((b & 0x3Fu) | ((b & 0x80u) ? 0x40u : 0u) | ((b & 0x40u) ? 0x80u : 0u));
}
#define BUTTONS menu_buttons()
#define BTN_A 0x80u
#define BTN_B 0x40u
#define BTN_SELECT 0x20u
#define BTN_START 0x10u
#define BTN_UP 0x08u
#define BTN_DOWN 0x04u
#define BTN_LEFT 0x02u
#define BTN_RIGHT 0x01u

#define M_NONE 0u
#define M_INTRO 1u
#define M_DEATH 2u
#define M_REWARD 3u
#define M_VICTORY 5u
#define M_SEED 7u   /* T-435 hex seed editor (unlocked by one clear) */

/* Award ids >= $40 are Gauntlet bundles, the rest are Z1 item ids. */
#define AW_BOMBS_FULL 0x40u
#define AW_RUPEES_100 0x41u
#define AW_RED_POTION 0x42u
#define AW_HEARTS 0x43u
#define AW_MASTER 0x44u
#define AW_RETRY 0x49u
#define AW_NEWRUN 0x4Au
#define AW_QUIT 0x4Bu
#define AW_START 0x4Cu
#define AW_SWORD_UP 0x4Du
#define AW_CONTINUE 0x4Eu
#define AW_SAVEQUIT 0x4Fu
#define M_PAUSE 6u
#define AW_HEARTS3 0x50u   /* small: restore three hearts */
#define AW_FAIRY 0x51u     /* small: full refill */
#define AW_ARROWS10 0x52u  /* small: ten arrows (MD Remix arrow counts) */
#define AW_BPOTION 0x53u
/* Upgrade lines (user 2026-11-05): a menu offers only the NEXT tier, as a
 * concrete award id resolved from the inventory when the menu is built. */
#define AW_MAIL_UP 0x54u    /* blue ring -> red ring -> purple tunic */
#define AW_SHIELD_UP 0x55u  /* magical shield -> gold shield */
#define AW_POTION_UP 0x56u  /* blue potion -> red potion (second dose) */
/* MD Remix Gauntlet items. */
#define AW_GLASS 0x57u      /* reveals cracked and see-through walls */
#define AW_BOOTS 0x58u      /* Pegasus boots: double-tap dash */
#define AW_SPIN 0x59u       /* charged lightning spin attack */
#define AW_PURPLE 0x5Au     /* purple tunic: InvRing 3, damage / 8 */
#define AW_GSHIELD 0x5Bu    /* gold shield: InvMagicShield 2, parries all shots */
#define AW_MSWORD 0x03u     /* magical sword item id */
#define X_GLASS 0x04u       /* extras byte: fairy reward bits | glass */
#define AW_ENTER_SEED 0x5Cu /* intro: type a seed (file cleared the Gauntlet once) */
#define AW_GMAP 0x5Du       /* golden map: map unlocked on every floor */
#define AW_GCOMPASS 0x5Eu   /* golden compass: compass on every floor */
#define X_GMAP 0x08u        /* extras byte bits for the golden items */
#define X_GCOMPASS 0x10u
#define AW_DRING 0x5Fu      /* Old Man's Diamond Ring: pickups slide to Link */
#define X_DRING 0x20u
#define AW_DYNAMITE 0x60u   /* Dynamite (Remix): bombs open any door, 2x, hurt Link */
#define X_DYNAMITE 0x40u
#define AW_LIGHT_ARROW 0x61u /* Light arrow (Remix): InvArrow 3, 2x silver, pierces Darknuts */
/* Bag and Quiver (Remix): 99 bombs + 99 arrows. 0x60/0x61 are left for
 * dynamite / light arrow; extras bit 0x40 is dynamite's. */
#define AW_BAG_QUIVER 0x62u
#define X_BAG_QUIVER 0x80u
/* Spells (Remix): B/C items, ownership in GG_FLAG_SPELLS, not the extras. */
#define AW_DIN 0x63u
#define AW_NAYRU 0x64u
#define AW_FARORE 0x65u

typedef struct {
    GgRunState run;
    GgFloor floor;
    GgLayout layout;
    GgInv entry_inv;     /* floor generation input, saved for exact resume */
    unsigned char image[GG_BLOCK_BYTES + GG_INFO_BYTES];
    unsigned char body[GG_SAVE_BODY];
    unsigned char opt[8];
    unsigned char opt_count, cursor, drawn;
    unsigned char entry_extra;  /* floor-entry g_fairy_rewards | X_GLASS (shop stock) */
    unsigned char clear_drop[GG_CELLS / 8u]; /* room-clear small drop given, bit per cell */
    /* T-443 compass marks per cell (GG_MARK_*), recomputed when the room,
     * its item-taken bit or the floor changes; epoch counts content changes. */
    unsigned char mark[GG_CELLS];
    unsigned char mark_room, mark_bits, mark_ok, mark_epoch;
} GgWork;
_Static_assert(sizeof(GgWork) <= sizeof(SceneGauntlet), "Gauntlet workspace budget");

static uint32_t mix(uint32_t x);
static unsigned char shop_index(const GgWork *w, unsigned char room);   /* T-442 */

static GgWork *work(void)
{
    SceneGauntlet *g = (s_quitting || scene_workspace_owner() != SCENE_GAUNTLET) ? 0 :
                       scene_workspace_gauntlet();
    return (GgWork *)(void *)g;
}

/* ---------------- inventory ---------------- */
static void capture_inv(GgInv *v)
{
    v->sword = INV(0x0657u); v->bombs = INV(0x0658u); v->max_bombs = INV(0x067Cu);
    v->arrow = INV(0x0659u); v->bow = INV(0x065Au); v->candle = INV(0x065Bu);
    v->recorder = INV(0x065Cu); v->potion = INV(0x065Eu); v->wand = INV(0x065Fu);
    v->book = INV(0x0661u); v->ring = INV(0x0662u); v->ladder = INV(0x0663u);
    v->mkey = INV(0x0664u); v->boomerang = INV(0x0674u); v->mboomerang = INV(0x0675u);
    v->shield = INV(0x0676u);
    v->heart_max = (unsigned char)((INV(0x066Fu) >> 4) + 1u);
    v->rupees = (unsigned char)(inventory_rupees_current() > 255u ? 255u : inventory_rupees_current());
}

static unsigned char live_extra(void)
{
    return (unsigned char)((g_fairy_rewards & (FAIRY_CHARGE | FAIRY_BOOTS)) | (GG_FLAG_GLASS ? X_GLASS : 0u) |
                           ((GG_FLAG_GOLD & GG_GOLD_MAP) ? X_GMAP : 0u) |
                           ((GG_FLAG_GOLD & GG_GOLD_COMPASS) ? X_GCOMPASS : 0u) |
                           ((GG_FLAG_GOLD & GG_DIAMOND_RING) ? X_DRING : 0u) |
                           ((GG_FLAG_GOLD & GG_DYNAMITE) ? X_DYNAMITE : 0u) |
                           ((GG_FLAG_GOLD & GG_BAG_QUIVER) ? X_BAG_QUIVER : 0u));
}
static void apply_extra(unsigned char x)
{
    g_fairy_rewards = (unsigned char)(x & (FAIRY_CHARGE | FAIRY_BOOTS));
    GG_FLAG_GLASS = (unsigned char)((x & X_GLASS) ? 1u : 0u);
    GG_FLAG_GOLD = (unsigned char)(((x & X_GMAP) ? GG_GOLD_MAP : 0u) | ((x & X_GCOMPASS) ? GG_GOLD_COMPASS : 0u) |
                                   ((x & X_DRING) ? GG_DIAMOND_RING : 0u) |
                                   (((x & X_DYNAMITE) && game_profile_is_remix()) ? GG_DYNAMITE : 0u));
    if ((x & X_BAG_QUIVER) && game_profile_is_remix()) {
        /* Bag and Quiver: the bomb cap is the saved MaxBombs cell; the
         * arrow cap is item_arrow_ammo_cap() reading the flag. */
        GG_FLAG_GOLD = (unsigned char)(GG_FLAG_GOLD | GG_BAG_QUIVER);
        INV(0x067Cu) = GG_BAG_QUIVER_CAP;
    }
    fairy_actions_reset();
    roomrom_uw_room_render_invalidate();
}

/* Fresh-file baseline (save_game_register_mode): level-one sword only. */
static void fresh_inventory(void)
{
    unsigned short i;
    for (i = 0u; i < SAVE_ITEMS_BYTES; ++i) F_ram_0657_R6(i) = 0u;
    INV(0x0657u) = 1u;            /* wooden sword */
    INV(0x066Fu) = 0x22u;         /* three hearts */
    INV(0x0670u) = 0xFFu;
    INV(0x067Cu) = game_profile_is_remix() ? 10u : 8u;
    for (i = 0u; i < SAVE_WORLD_FLAGS_BYTES; ++i) F_ram_067F_R2(i) = 0u;
    INV(0x0656u) = 0u;
    F_ram_052E_R2 = 0u;
    F_ram_00AC_R4 = 0u;
    F_ram_066C_R2 = 0u;
    loadout_set_c_slot(LOADOUT_SLOT_NONE);
    loadout_party_reset(0u, LOADOUT_SLOT_NONE);
    g_fairy_rewards = 0u;
    GG_FLAG_GLASS = 0u;
    GG_FLAG_GOLD = 0u;
    gg_spell_reset();
    fairy_actions_reset();
    /* nes_ram_seed_inventory_hearts copies the native heart cache back at
     * level start; keep both owners equal (death left the cache empty). */
    g_inventory.heart_values = INV(0x066Fu);
    g_inventory.heart_partial = INV(0x0670u);
    inventory_sync_from_native();
    inventory_hud_mark_dirty();
}

/* ---------------- floors ---------------- */
static void floor_begin(GgWork *w, unsigned char floor, unsigned char resume)
{
    unsigned char theme, tq;
    unsigned short i;
    w->run.identity.current_dungeon = floor;
    theme = w->run.themes[floor];
    tq = gg_floor_theme_quest(&w->run.identity, floor);
    if (!resume) { capture_inv(&w->entry_inv); w->entry_extra = live_extra(); }
    /* Base LevelInfo of the theme level as the normal installer builds it. */
    g_gg_active = 0u;
    level_info_install_uw(theme, tq);
    g_gg_active = 1u;
    w->entry_inv.remix = game_profile_is_remix();   /* T-447: not saved */
    gg_floor_generate(&w->run, floor, &w->entry_inv, w->entry_extra, &nes_ram[0x6B7Eu], &w->floor, w->image, &w->layout); /* native_ram bulk:image_ptr */
    /* Fresh floor: room flags of both UW blocks, keys stay with the party. */
    for (i = 0x06FFu; i < 0x07FFu; ++i) RAM(i) = 0u; /* native_ram bulk:dyn_range */
    for (i = 0u; i < sizeof(w->clear_drop); ++i) w->clear_drop[i] = 0u;
    w->mark_ok = 0u;
    roomrom_uw_room_render_invalidate();
    roomrom_uw_cellar_cache_drop();
    F_ram_0010_R = theme;
    F_ROOM_ID_ALT = 0xFFu;      /* no overworld return room inside a floor */
    w->run.in_crypt = 0u;
    gg_spell_cancel();
    roomrom_main_set_quest(tq);
}

/* ---------------- persistence (explicit big-endian body) ---------------- */
static const unsigned char *inv_fields(const GgInv *v, unsigned char i)
{
    const unsigned char *p = &v->sword;
    return p + i;
}
/* The save body stores the first 18 fields; `remix` (T-447) is derived. */
#define INV_FIELDS 18u
_Static_assert(sizeof(GgInv) == INV_FIELDS + 1u, "GgInv saves 18 byte fields, then remix");

static void save_run(GgWork *w)
{
    unsigned char *b = w->body;
    unsigned short n = 0u, i;
    const uint32_t seed = w->run.identity.seed, fr = w->run.frames;
    for (i = 0u; i < GG_SAVE_BODY; ++i) b[i] = 0u;
    b[n++] = (unsigned char)(seed >> 24); b[n++] = (unsigned char)(seed >> 16);
    b[n++] = (unsigned char)(seed >> 8); b[n++] = (unsigned char)seed;
    b[n++] = (unsigned char)(w->run.identity.version >> 8); b[n++] = (unsigned char)w->run.identity.version;
    b[n++] = (unsigned char)(w->run.identity.cleared_mask >> 8); b[n++] = (unsigned char)w->run.identity.cleared_mask;
    b[n++] = w->run.identity.current_dungeon;
    b[n++] = (unsigned char)(fr >> 24); b[n++] = (unsigned char)(fr >> 16);
    b[n++] = (unsigned char)(fr >> 8); b[n++] = (unsigned char)fr;
    for (i = 0u; i < GAUNTLET_DUNGEONS; ++i) {
        b[n + i] = w->run.themes[i];
        b[n + 9u + i] = w->run.boss_choice[i];
        b[n + 18u + i] = w->run.rooms[i];
        b[n + 27u + i] = w->run.shop_sold[i];
        b[n + 36u + i] = w->run.gamble_rounds[i];
    }
    n = (unsigned short)(n + 45u);
    b[n++] = w->run.deaths;
    for (i = 0u; i < INV_FIELDS; ++i) b[n++] = *inv_fields(&w->entry_inv, (unsigned char)i);
    for (i = 0u; i < SAVE_ITEMS_BYTES; ++i) b[n++] = F_ram_0657_R6(i);
    for (i = 0u; i < 256u; ++i) b[n++] = RAM(0x06FFu + i); /* native_ram bulk:dyn_range */
    b[n++] = w->entry_extra;
    b[n++] = live_extra();
    b[n++] = GG_FLAG_SPELLS;   /* appended: older records read 0 = none */
    (void)gg_save_store(w->run.slot, b);
}

/* Restore run identity/progress, inventory and room flags. Returns 0 when
 * the record does not describe this generator version. */
static unsigned char load_run(GgWork *w)
{
    const unsigned char *b = w->body;
    unsigned short n = 0u, i;
    if (!gg_save_load(w->run.slot, w->body)) return 0u;
    w->run.identity.seed = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
    w->run.identity.version = (uint16_t)((b[4] << 8) | b[5]);
    w->run.identity.cleared_mask = (uint16_t)((b[6] << 8) | b[7]);
    w->run.identity.current_dungeon = b[8];
    if (!gauntlet_run_valid(&w->run.identity)) return 0u;
    w->run.frames = ((uint32_t)b[9] << 24) | ((uint32_t)b[10] << 16) | ((uint32_t)b[11] << 8) | b[12];
    n = 13u;
    for (i = 0u; i < GAUNTLET_DUNGEONS; ++i) {
        w->run.themes[i] = b[n + i];
        w->run.boss_choice[i] = b[n + 9u + i];
        w->run.rooms[i] = b[n + 18u + i];
        w->run.shop_sold[i] = b[n + 27u + i];
        w->run.gamble_rounds[i] = b[n + 36u + i];
    }
    n = (unsigned short)(n + 45u);
    w->run.deaths = b[n++];
    w->run.armos_floor = game_profile_is_remix() ?
        (unsigned char)(2u + mix(w->run.identity.seed ^ 0xA2205u) % 6u) : 0xFFu;
    for (i = 0u; i < INV_FIELDS; ++i) ((unsigned char *)&w->entry_inv.sword)[i] = b[n++];
    for (i = 0u; i < SAVE_ITEMS_BYTES; ++i) F_ram_0657_R6(i) = b[n++];
    w->entry_extra = b[n + 256u];   /* the floor generator reads it (T-436 v2) */
    floor_begin(w, w->run.identity.current_dungeon, 1u);
    for (i = 0u; i < 256u; ++i) RAM(0x06FFu + i) = b[n++]; /* native_ram bulk:dyn_range */
    w->entry_extra = b[n++];
    apply_extra(b[n++]);
    GG_FLAG_SPELLS = (unsigned char)(b[n++] & (game_profile_is_remix() ? GG_SPELL_ALL : 0u));
    gg_spell_cancel();
    g_inventory.heart_values = INV(0x066Fu);
    g_inventory.heart_partial = INV(0x0670u);
    inventory_sync_from_native();
    inventory_hud_mark_dirty();
    w->run.phase = GG_PHASE_PLAY;
    return 1u;
}

static void go_floor(GgWork *w)
{
    (void)w;
    GAME_MODE = 0x02u; GAME_SUB = 0u; IS_UPDATING = 0u;
}

/* ---------------- text ---------------- */
static unsigned char glyph(char ch)
{
    if (ch >= '0' && ch <= '9') return (unsigned char)(ch - '0');
    if (ch >= 'A' && ch <= 'Z') return (unsigned char)(ch - 'A' + 0x0Au);
    if (ch == '-') return 0x62u;
    if (ch == '.') return 0x2Cu;
    if (ch == ',') return 0x28u;
    if (ch == '!') return 0x29u;
    if (ch == '?') return 0x2Eu;
    return 0x24u;
}
static void text(unsigned char row, unsigned char col, const char *s)
{
    unsigned char t[28], n = 0u;
    while (s[n] && n < 28u) { t[n] = glyph(s[n]); ++n; }
    roomrom_mode8_text(row, col, t, n, 0u);
}
static void clear_row(unsigned char row)
{
    text(row, 2u, "                            ");
}
static void num(char *out, unsigned short v, unsigned char width)
{
    unsigned char i;
    for (i = 0u; i < width; ++i) { out[width - 1u - i] = (char)('0' + v % 10u); v /= 10u; }
    out[width] = 0;
}

static const char *award_name(unsigned char a)
{
    switch (a) {
    case GG_IT_BOMBS: return "4 BOMBS";
    case GG_IT_WSWORD: return "WHITE SWORD";
    case 0x03u: return "MAGICAL SWORD";
    case AW_MASTER: return "MASTER SWORD";
    case AW_SWORD_UP: return "SWORD UPGRADE";
    case AW_PURPLE: return "PURPLE TUNIC";
    case AW_GSHIELD: return "GOLD SHIELD";
    case AW_GLASS: return "MAGNIFYING GLASS";
    case AW_BOOTS: return "PEGASUS BOOTS";
    case AW_SPIN: return "LIGHTNING SPIN";
    case GG_IT_RECORDER: return "RECORDER";
    case GG_IT_BCANDLE: return "BLUE CANDLE";
    case GG_IT_RCANDLE: return "RED CANDLE";
    case GG_IT_ARROWS: return "ARROWS";
    case GG_IT_SARROWS: return "SILVER ARROWS";
    case GG_IT_BOW: return "BOW";
    case GG_IT_MKEY: return "MAGIC KEY";
    case GG_IT_LADDER: return "STEPLADDER";
    case GG_IT_WAND: return "MAGICAL ROD";
    case GG_IT_BOOK: return "BOOK OF MAGIC";
    case GG_IT_BRING: return "BLUE RING";
    case GG_IT_RRING: return "RED RING";
    case GG_IT_KEY: return "KEY";
    case GG_IT_HEART: return "HEART CONTAINER";
    case GG_IT_MSHIELD: return "MAGICAL SHIELD";
    case GG_IT_BOOMERANG: return "BOOMERANG";
    case GG_IT_MBOOMERANG: return "MAGIC BOOMERANG";
    case GG_IT_POTION: return "BLUE POTION";
    case AW_RED_POTION: return "RED POTION";
    case AW_BOMBS_FULL: return "BOMBS FULL";
    case AW_RUPEES_100: return "100 RUPEES";
    case AW_HEARTS: return "REFILL HEARTS";
    case AW_HEARTS3: return "3 HEARTS";
    case AW_FAIRY: return "FAIRY";
    case AW_ARROWS10: return "10 ARROWS";
    case AW_BPOTION: return "BLUE POTION";
    case AW_RETRY: return "RUN IT BACK";
    case AW_NEWRUN: return "NEW RUN";
    case AW_QUIT: return "QUIT";
    case AW_START: return "START";
    case AW_CONTINUE: return "CONTINUE";
    case AW_SAVEQUIT: return "SAVE AND QUIT";
    case AW_ENTER_SEED: return "ENTER SEED";
    case AW_GMAP: return "GOLDEN MAP";
    case AW_GCOMPASS: return "GOLDEN COMPASS";
    case AW_DRING: return "DIAMOND RING";
    case AW_DYNAMITE: return "DYNAMITE";
    case AW_BAG_QUIVER: return "BAG AND QUIVER";
    case AW_LIGHT_ARROW: return "LIGHT ARROW";
    case AW_DIN: return "DINS FIRE";
    case AW_NAYRU: return "NAYRUS LOVE";
    case AW_FARORE: return "FARORES WIND";
    default: return "?";
    }
}

_Static_assert(X_GMAP == GG_X_GMAP && X_GCOMPASS == GG_X_GCOMPASS, "extras bits shared with the generator");

/* Is a permanent award still useful (not owned, not capped, not superseded)?
 * Z1 item ids use the generator's shared rule (gg_item_useful). */
static unsigned char useful_for(const GgInv *pv, unsigned char x, unsigned char a)
{
    const GgInv v = *pv;
    if (gia_of_item(a) != 0xFFu) a = gg_award_of_item(a);   /* T-447 shop ware ids */
    const unsigned char remix = game_profile_is_remix();
    switch (a) {
    case AW_GLASS: return (unsigned char)(remix && !(x & X_GLASS));
    case AW_BOOTS: return (unsigned char)(remix && !(x & FAIRY_BOOTS));
    case AW_SPIN: return (unsigned char)(remix && !(x & FAIRY_CHARGE));
    case AW_GMAP: return (unsigned char)!(x & X_GMAP);
    case AW_GCOMPASS: return (unsigned char)!(x & X_GCOMPASS);
    case AW_DRING: return (unsigned char)!(x & X_DRING);
    case AW_DYNAMITE: return (unsigned char)(remix && !(x & X_DYNAMITE));
    case AW_BAG_QUIVER: return (unsigned char)(remix && !(x & X_BAG_QUIVER));
    case AW_DIN: return (unsigned char)(remix && !(GG_FLAG_SPELLS & GG_SPELL_DIN));
    case AW_NAYRU: return (unsigned char)(remix && !(GG_FLAG_SPELLS & GG_SPELL_NAYRU));
    case AW_FARORE: return (unsigned char)(remix && !(GG_FLAG_SPELLS & GG_SPELL_FARORE));
    case AW_SWORD_UP: return (unsigned char)(v.sword < (game_profile_is_remix() ? 4u : 3u));
    case AW_MASTER: return (unsigned char)(game_profile_is_remix() && v.sword < 4u);
    case AW_PURPLE: return (unsigned char)(game_profile_is_remix() && v.ring < 3u);
    case AW_GSHIELD: return (unsigned char)(game_profile_is_remix() && v.shield < 2u);
    case GG_IT_ARROWS: return 0u;    /* big awards are a bow, never arrows */
    case AW_LIGHT_ARROW: return (unsigned char)(remix && v.bow && v.arrow == 2u);
    case GG_IT_BOOK: return (unsigned char)(!v.book && v.wand);
    case AW_RED_POTION: return (unsigned char)(v.potion < 2u);
    case AW_BOMBS_FULL: return (unsigned char)(v.bombs < v.max_bombs);
    case AW_HEARTS: case AW_HEARTS3: case AW_FAIRY:
        return (unsigned char)((INV(0x066Fu) & 0x0Fu) < (INV(0x066Fu) >> 4) || INV(0x0670u) != 0xFFu);
    case AW_ARROWS10: return (unsigned char)(game_profile_is_remix() && v.bow);
    case AW_BPOTION: return (unsigned char)(v.potion == 0u);   /* never beside a red potion */
    default: return a < 0x40u ? gg_item_useful(&v, x, a) : 1u;
    }
}

static unsigned char award_useful(unsigned char a)
{
    GgInv v;
    capture_inv(&v);
    return useful_for(&v, live_extra(), a);
}

static void give(unsigned char a)
{
    switch (a) {
    case AW_SWORD_UP:
        if (INV(0x0657u) >= 3u) (void)item_take_master_sword_for_player(0u);
        else item_take_item((unsigned char)(INV(0x0657u) + 1u));
        break;
    case AW_MASTER: (void)item_take_master_sword_for_player(0u); break;
    case AW_PURPLE:
        INV(0x0662u) = 3u;
        room_patch_and_cue_level_palettes_transfer();
        break;
    case AW_GSHIELD: INV(0x0676u) = 2u; break;
    case AW_GLASS: apply_extra((unsigned char)(live_extra() | X_GLASS)); break;
    case AW_BOOTS: apply_extra((unsigned char)(live_extra() | FAIRY_BOOTS)); break;
    case AW_SPIN: apply_extra((unsigned char)(live_extra() | FAIRY_CHARGE)); break;
    case AW_GMAP: apply_extra((unsigned char)(live_extra() | X_GMAP)); break;
    case AW_GCOMPASS: apply_extra((unsigned char)(live_extra() | X_GCOMPASS)); break;
    case AW_DRING: apply_extra((unsigned char)(live_extra() | X_DRING)); break;
    case AW_DYNAMITE: apply_extra((unsigned char)(live_extra() | X_DYNAMITE)); break;
    case AW_BAG_QUIVER: apply_extra((unsigned char)(live_extra() | X_BAG_QUIVER)); break;
    case AW_DIN: GG_FLAG_SPELLS = (unsigned char)(GG_FLAG_SPELLS | GG_SPELL_DIN); break;
    case AW_NAYRU: GG_FLAG_SPELLS = (unsigned char)(GG_FLAG_SPELLS | GG_SPELL_NAYRU); break;
    case AW_FARORE: GG_FLAG_SPELLS = (unsigned char)(GG_FLAG_SPELLS | GG_SPELL_FARORE); break;
    case AW_LIGHT_ARROW: INV(0x0659u) = 3u; break;   /* InvArrow 3: light arrow */
    case 0x0Cu: case 0x15u: break;   /* raft / letter: never granted */
    case GG_IT_ARROWS:               /* never a big award: a bow instead */
    case GG_IT_BOW:
        item_take_item(GG_IT_BOW);
        if (INV(0x0659u) < 1u) INV(0x0659u) = 1u;   /* usable bow: wooden arrows */
        break;
    case AW_BOMBS_FULL: INV(0x0658u) = INV(0x067Cu); break;
    case AW_RUPEES_100: inventory_rupee_credit_immediate(100u); break;
    case AW_RED_POTION: item_take_item(0x20u); break;
    case AW_BPOTION: item_take_item(GG_IT_POTION); break;
    case AW_ARROWS10: item_add_arrow_ammunition(10u); break;
    case AW_HEARTS3: {
        const unsigned char hv = INV(0x066Fu), full = (unsigned char)((hv & 0x0Fu) + 3u);
        INV(0x066Fu) = (unsigned char)((hv & 0xF0u) | (full > (hv >> 4) ? (hv >> 4) : full));
        INV(0x0670u) = 0xFFu;
        break;
    }
    case AW_FAIRY:
    case AW_HEARTS:
        INV(0x066Fu) = (unsigned char)((INV(0x066Fu) & 0xF0u) | (INV(0x066Fu) >> 4));
        INV(0x0670u) = 0xFFu;
        break;
    default: item_take_item(a); break;
    }
    g_inventory.heart_values = INV(0x066Fu);
    g_inventory.heart_partial = INV(0x0670u);
    /* Menu awards are not room lifts: no Link hold pose afterwards. */
    F_ram_0506_R2 = 0u;
    F_ram_0505_R2 = 0u;
    inventory_sync_from_native();
    inventory_hud_mark_dirty();
}

static uint32_t mix(uint32_t x)
{
    x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
    return x;
}

/* Pause-menu music (Remix, user 2026-11-05): GG_FLAG_MUSIC 1..n plays that
 * song on every floor; 0 = RANDOM, a seed-derived song per floor (same seed
 * = same songs), stepped off the previous floor's raw pick. Read by
 * audio_adapter on every dungeon-song resolve, so floor entry needs no hook.
 * RANDOM draws only title or dungeon songs (user 2026-11-06); the manual
 * selector still offers every area song. Tracks per audio_music_choice_name
 * (Redux 5..8 = build_redux_music.py dungeon_* ids, 15 = its title). */
static const unsigned char k_random_pool[] = {
    2u,  /* INGLEBARD DUNGEON */
    3u,  /* CYBERDEOUS DUNGEON */
    5u,  /* REDUX ZELDA DUNGEON */
    6u,  /* REDUX A NEW LIGHT */
    7u,  /* REDUX PERILS */
    8u,  /* REDUX TRIFORCE POWER (Redux dungeon theme) */
    15u, /* REDUX TITLE */
};
#define RANDOM_POOL_FIXED ((unsigned char)sizeof k_random_pool)
/* Optional NES-port extras, appended when linked: title, then dungeon. */
static const unsigned char k_random_nes_songs[] = { 0x80u, 0x40u };

static unsigned char random_pool(unsigned char *pool)
{
    unsigned char i, n = 0u, t;
    for (i = 0u; i < RANDOM_POOL_FIXED; i++) pool[n++] = k_random_pool[i];
    for (i = 0u; i < (unsigned char)sizeof k_random_nes_songs; i++)
        if ((t = audio_area_nes_track(k_random_nes_songs[i]))) pool[n++] = t;
    return n;
}

static unsigned char music_raw(uint32_t seed, unsigned char floor, unsigned char n)
{
    return (unsigned char)(mix(seed ^ 0x6D757369u ^ ((uint32_t)floor * 0x9E3779B9u)) % n);
}

unsigned char gg_music_track(void)
{
    GgWork *w;
    unsigned char pool[RANDOM_POOL_FIXED + sizeof k_random_nes_songs];
    unsigned char n, f, t;
    if (!g_gg_active || !game_profile_is_remix()) return 0u;
    n = audio_area_song_count();
    if (GG_FLAG_MUSIC && GG_FLAG_MUSIC <= n) return GG_FLAG_MUSIC;
    w = work();
    n = random_pool(pool);
    if (!w || n < 2u) return 0u;
    f = w->run.identity.current_dungeon;
    t = music_raw(w->run.identity.seed, f, n);
    if (f && t == music_raw(w->run.identity.seed, (unsigned char)(f - 1u), n))
        t = (unsigned char)((t + 1u) % n);
    return pool[t];
}

/* Next tier of an upgrade line for this inventory; GG_IT_NONE when capped.
 * Plain awards resolve to themselves. Original files stop at the NES tiers
 * (Magical Sword, red ring, magical shield). */
static unsigned char next_tier(const GgInv *v, unsigned char a)
{
    const unsigned char remix = game_profile_is_remix();
    switch (a) {
    case AW_SWORD_UP:
        return v->sword < 2u ? GG_IT_WSWORD : v->sword < 3u ? AW_MSWORD :
               (remix && v->sword < 4u) ? AW_MASTER : GG_IT_NONE;
    case AW_MAIL_UP:
        return v->ring < 1u ? GG_IT_BRING : v->ring < 2u ? GG_IT_RRING :
               (remix && v->ring < 3u) ? AW_PURPLE : GG_IT_NONE;
    case AW_SHIELD_UP:
        return !v->shield ? GG_IT_MSHIELD : (remix && v->shield < 2u) ? AW_GSHIELD : GG_IT_NONE;
    case AW_POTION_UP:
        return v->potion < 1u ? AW_BPOTION : v->potion < 2u ? AW_RED_POTION : GG_IT_NONE;
    case GG_IT_SARROWS:   /* arrow line: silver -> light (Remix); needs the bow */
        return !v->bow ? GG_IT_NONE : v->arrow < 2u ? GG_IT_SARROWS :
               (remix && v->arrow < 3u) ? AW_LIGHT_ARROW : GG_IT_NONE;
    default: return a;
    }
}

/* Fair base price by item value (NES shop scale), rupees. */
static unsigned char base_price(unsigned char a)
{
    switch (a) {
    case GG_IT_WSWORD: return 120u;  case AW_MSWORD: return 200u;  case AW_MASTER: return 250u;
    case GG_IT_BRING: return 150u;   case GG_IT_RRING: return 220u;  case AW_PURPLE: return 250u;
    case GG_IT_MSHIELD: return 90u;  case AW_GSHIELD: return 160u;
    case AW_BPOTION: return 40u;     case AW_RED_POTION: return 60u;
    case GG_IT_HEART: return 120u;   case GG_IT_BOOMERANG: return 60u; case GG_IT_MBOOMERANG: return 120u;
    case GG_IT_BOW: return 80u;      case GG_IT_ARROWS: return 80u;  case GG_IT_SARROWS: return 180u;
    case GG_IT_BCANDLE: return 60u;  case GG_IT_RCANDLE: return 120u; case GG_IT_RECORDER: return 90u;
    case GG_IT_WAND: return 160u;    case GG_IT_BOOK: return 110u;   case GG_IT_LADDER: return 70u;
    case GG_IT_MKEY: return 200u;    case AW_GLASS: return 100u;     case AW_BOOTS: return 130u;
    case AW_SPIN: return 150u;       case AW_GMAP: return 120u;      case AW_GCOMPASS: return 120u;
    case AW_DRING: return 180u;      case AW_BAG_QUIVER: return 150u;
    case AW_DYNAMITE: return 160u;   case AW_LIGHT_ARROW: return 220u;
    case AW_HEARTS3: return 10u;     case GG_IT_BOMBS: return 20u;   case AW_ARROWS10: return 20u;
    case AW_FAIRY: return 30u;
    default: return 50u;
    }
}
/* Random but fair: base x 0.80..1.20, to the nearest 5, 5..255. */
static unsigned char roll_price(uint32_t *s, unsigned char a)
{
    unsigned long p;
    *s = mix(*s + 0x9E37u);
    p = ((unsigned long)base_price(a) * (unsigned long)(80u + *s % 41u) + 250ul) / 500ul * 5ul;
    if (p < 5ul) p = 5ul;
    if (p > 255ul) p = 255ul;
    return (unsigned char)p;
}

/* Three distinct useful boss rewards, fixed by seed + floor + inventory. */
static void build_reward(GgWork *w)
{
    static const unsigned char pool[] = {
        GG_IT_HEART, AW_SWORD_UP, AW_MAIL_UP, AW_SHIELD_UP,
        GG_IT_BOOMERANG, GG_IT_MBOOMERANG, GG_IT_BOW, GG_IT_SARROWS,
        GG_IT_BCANDLE, GG_IT_RCANDLE, GG_IT_WAND, GG_IT_BOOK, GG_IT_LADDER,
        GG_IT_MKEY, GG_IT_RECORDER, GG_IT_HEART, AW_GLASS, AW_BOOTS, AW_SPIN,
        AW_POTION_UP, AW_GMAP, AW_GCOMPASS, AW_DRING, AW_BAG_QUIVER, AW_DYNAMITE,
        AW_DIN, AW_NAYRU, AW_FARORE
    };
    GgInv live;
    static const unsigned char bundles[] = { AW_BOMBS_FULL, AW_RUPEES_100, AW_RED_POTION, AW_HEARTS };
    uint32_t s = 0u;
    unsigned char i, n = 0u, tries;
    capture_inv(&live);
    (void)gg_stream_seed(&w->run.identity, w->run.identity.current_dungeon, GG_STREAM_REWARDS, &s);
    s = mix(s ^ 0xB055u);
    for (tries = 0u; n < 3u && tries < 60u; ++tries) {
        unsigned char a, dup = 0u;
        s = mix(s + tries);
        a = next_tier(&live, pool[s % sizeof pool]);
        if (a == GG_IT_NONE || !award_useful(a)) continue;
        for (i = 0u; i < n; ++i) if (w->opt[i] == a) dup = 1u;
        if (dup) continue;
        w->opt[n++] = a;
    }
    for (i = 0u; n < 3u && i < sizeof bundles; ++i) {
        unsigned char k, dup = 0u;
        if (bundles[i] == AW_RED_POTION && !award_useful(AW_RED_POTION)) continue;
        for (k = 0u; k < n; ++k) if (w->opt[k] == bundles[i]) dup = 1u;
        if (!dup) w->opt[n++] = bundles[i];
    }
    w->opt_count = n;
}

/* Shop room (T-436, user 2026-11-06): the old man shows three wares and
 * Link buys one by walking onto it (cave_dispatch.c / cave_remix_shop.c
 * owners; the Gauntlet shop uses the stay-open shop owner in both
 * profiles). The shelf always shows three wares, also right after a
 * purchase: two big Z1-item wares (any equipment line at its next tier, or
 * any item; never owned or superseded, gg_item_useful) and one small (bombs,
 * a fairy, arrows in Remix with a bow). A bought or no-longer-useful slot is
 * refilled at once from the floor's shop stream; no big ware left = a small
 * one. A heart container is sold at most once per floor unless nothing
 * else is left. Prices are random but fair: base value x 0.8..1.2.
 * shop_sold[floor] (saved byte, reinterpreted for T-436 v2): bit 0 = a
 * heart container was bought on this floor, bits 1..7 = purchases on this
 * floor (refill stream index). Older saves only seed a different refill. */
#define SHOP_HEART_SOLD 0x01u
#define SHOP_COUNT_SHIFT 1u
static unsigned char ware_item(unsigned char a)
{
    if (a == AW_BPOTION) return GG_IT_POTION;
    if (a == AW_RED_POTION) return 0x20u;          /* Z1 red potion */
    if (a == AW_FAIRY) return 0x23u;               /* Z1 fairy: refill */
    if (a == AW_ARROWS10) return GG_IT_ARROWS;     /* Remix ShopArrow +30 */
    if (gg_item_of_award(a) != 0xFFu) return gg_item_of_award(a);   /* T-447 own sprite */
    return a < 0x40u ? a : 0xFFu;
}

static const unsigned char k_shop_big[] = {
    GG_IT_HEART, AW_SWORD_UP, AW_MAIL_UP, AW_SHIELD_UP, AW_POTION_UP,
    GG_IT_BOOMERANG, GG_IT_MBOOMERANG, GG_IT_BOW, GG_IT_SARROWS,
    GG_IT_BCANDLE, GG_IT_RCANDLE, GG_IT_RECORDER, GG_IT_WAND, GG_IT_BOOK,
    GG_IT_LADDER, GG_IT_MKEY,
    /* T-447: Gauntlet items have their own world sprite (gg_item_art.h);
     * useful_for gates the Remix-only ones and owned ones. */
    AW_GLASS, AW_BOOTS, AW_SPIN, AW_DRING, AW_DYNAMITE, AW_BAG_QUIVER,
    AW_GMAP, AW_GCOMPASS
};
static const unsigned char k_shop_small[] = { GG_IT_BOMBS, AW_FAIRY, AW_ARROWS10 };

/* Small wares stay on the shelf even when full (refillables). */
static unsigned char shop_small_item(unsigned char it)
{
    return (unsigned char)(it == GG_IT_BOMBS || it == 0x23u || it == GG_IT_ARROWS);
}

static unsigned char shop_on_shelf(const unsigned char ware[3], unsigned char skip, unsigned char it)
{
    unsigned char i;
    for (i = 0u; i < 3u; ++i) if (i != skip && (ware[i] & 0x3Fu) == it) return 1u;
    return 0u;
}

/* A big item still placed on this floor (room or cellar, LevelBlock attr E
 * of the generated image): the shop does not sell a second one. */
static unsigned char floor_holds(const GgWork *w, unsigned char it)
{
    unsigned short k;
    if (it == GG_IT_HEART) return 0u;
    for (k = 0u; k < w->floor.gx_count; ++k) if (w->floor.gx_item[k] == it) return 1u;   /* T-447 */
    for (k = 0u; k < 128u; ++k) if ((w->image[512u + k] & 0x1Fu) == it) return 1u;
    return 0u;
}

/* Fill ware[slot] / price[slot] from the floor's shop stream; the other
 * slots stay and are never duplicated (big wares). */
static void shop_fill_slot(const GgWork *w, unsigned char ware[3], unsigned char price[3], unsigned char slot)
{
    const unsigned char f = w->run.identity.current_dungeon;
    const unsigned char sold = w->run.shop_sold[f];
    const unsigned char x = live_extra();
    GgInv v;
    uint32_t s = 0u;
    unsigned char pass, k, a, it;
    capture_inv(&v);
    (void)gg_stream_seed(&w->run.identity, f, GG_STREAM_SHOP, &s);
    {   /* T-442: second shop of a floor = its own stream (first unchanged). */
        const unsigned char si = shop_index(w, (unsigned char)F_ram_00EB_R);
        if (si) s = mix(s ^ ((uint32_t)si * 0x27D4EB2Fu));
    }
    s = mix(s ^ ((uint32_t)(sold >> SHOP_COUNT_SHIFT) * 0x9E3779B9u) ^ ((uint32_t)(slot + 1u) * 0x85EBCA6Bu));
    if (slot < 2u) {
        for (pass = 0u; pass < 2u; ++pass) {      /* pass 1 admits a second heart */
            for (k = 0u; k < 2u * (unsigned char)sizeof k_shop_big; ++k) {
                /* Seeded probes first, then every entry once (never empty). */
                const unsigned char idx = k < sizeof k_shop_big ?
                    (unsigned char)(mix(s + k) % sizeof k_shop_big) : (unsigned char)(k - sizeof k_shop_big);
                a = next_tier(&v, k_shop_big[idx]);
                if (a == GG_IT_NONE) continue;
                it = ware_item(a);
                if (it == 0xFFu || !useful_for(&v, x, a) || shop_on_shelf(ware, slot, it) || floor_holds(w, it)) continue;
                if (a == GG_IT_HEART && (sold & SHOP_HEART_SOLD) && !pass) continue;
                s = mix(s + k + 7u);
                ware[slot] = it;
                price[slot] = roll_price(&s, a);
                return;
            }
        }
    }
    for (k = 0u; k < 8u; ++k) {
        s = mix(s + 0x51u + k);
        a = k_shop_small[s % sizeof k_shop_small];
        if (a == AW_ARROWS10 && !(game_profile_is_remix() && v.bow)) continue;
        ware[slot] = ware_item(a);
        price[slot] = roll_price(&s, a);
        return;
    }
    ware[slot] = GG_IT_BOMBS;
    price[slot] = roll_price(&s, GG_IT_BOMBS);
}

/* Refill every empty or no-longer-useful slot; returns a changed-slot mask. */
static unsigned char shop_refill(const GgWork *w, unsigned char ware[3], unsigned char price[3])
{
    const unsigned char x = live_extra();
    GgInv v;
    unsigned char i, mask = 0u;
    capture_inv(&v);
    for (i = 0u; i < 3u; ++i) {
        const unsigned char it = (unsigned char)(ware[i] & 0x3Fu);
        if (it != 0x3Fu && (shop_small_item(it) || useful_for(&v, x, it))) continue;
        ware[i] = 0x3Fu;
        mask = (unsigned char)(mask | (1u << i));
    }
    for (i = 0u; i < 3u; ++i)
        if (mask & (1u << i)) shop_fill_slot(w, ware, price, i);
    return mask;
}

/* T-443 Compass / Golden Compass marks (user 2026-11-06). A big item is
 * one of the generator's treasure pool (want_treasure); the boss heart and
 * the Triforce are not marked. Read from the installed floor image, so every
 * room item (clear reward, mini-boss gift, any extra treasure room) and every
 * item cellar (marked on the room whose stairs lead down) counts until the
 * item is taken (room flag $10, the cellar's own room for a cellar). Shop and
 * gambling rooms follow gg_room_cave_person. */
#define GG_BIG_ITEMS ((1ul << GG_IT_BOOMERANG) | (1ul << GG_IT_MBOOMERANG) | (1ul << GG_IT_BOW) | \
                      (1ul << GG_IT_SARROWS) | (1ul << GG_IT_BCANDLE) | (1ul << GG_IT_RCANDLE) | \
                      (1ul << GG_IT_LADDER) | (1ul << GG_IT_BRING) | (1ul << GG_IT_RRING) | \
                      (1ul << GG_IT_WSWORD) | (1ul << GG_IT_HEART) | (1ul << GG_IT_MSHIELD) | \
                      (1ul << GG_IT_WAND) | (1ul << GG_IT_BOOK) | (1ul << GG_IT_MKEY) | (1ul << GG_IT_RECORDER) | \
                      (1ul << GG_IT_GX))   /* T-447 Gauntlet items */

static unsigned char big_item_left(const GgWork *w, unsigned char room)
{
    const unsigned char it = (unsigned char)(w->image[512u + room] & 0x1Fu);
    return (unsigned char)(((GG_BIG_ITEMS >> it) & 1ul) && !uw_map_room_item_taken(room));
}

static void marks_build(GgWork *w, unsigned char *m)
{
    const unsigned char *const info = w->image + GG_BLOCK_BYTES;
    unsigned char c, i;
    for (c = 0u; c < GG_CELLS; ++c) {
        const unsigned char room = GG_ROOM_ID(c);
        unsigned char k = GG_MARK_NONE;
        if (w->floor.src[c]) {
            const unsigned char person = gg_room_cave_person(room);
            if (person == GG_CAVE_SHOP) k = GG_MARK_SHOP;
            else if (person == GG_CAVE_GAMBLE) k = GG_MARK_GAMBLE;
            else if (room != info[0x3Eu] && big_item_left(w, room)) k = GG_MARK_ITEM;
        }
        m[c] = k;
    }
    for (i = 0u; i < 10u; ++i) {
        const unsigned char cellar = info[0x34u + i];
        unsigned char a;
        if (cellar >= 0x80u) continue;
        a = w->image[cellar];
        if (a >= 0x80u || (a & 0x08u) || m[GG_CELL_OF(a)] != GG_MARK_NONE) continue;
        if (big_item_left(w, cellar)) m[GG_CELL_OF(a)] = GG_MARK_ITEM;
    }
}

const unsigned char *gg_marks(unsigned char *epoch)
{
    GgWork *w = g_gg_active ? work() : 0;
    unsigned char room, bits, c, m[GG_CELLS], diff = 0u;
    if (!w) return 0;
    room = (unsigned char)F_ram_00EB_R;
    bits = (unsigned char)((uw_map_room_item_taken(room) ? 0x10u : 0u) |
                           (w->run.identity.current_dungeon & 0x0Fu) | (w->run.in_crypt ? 0x20u : 0u));
    if (!w->mark_ok || room != w->mark_room || bits != w->mark_bits) {
        marks_build(w, m);
        for (c = 0u; c < GG_CELLS; ++c)
            if (m[c] != w->mark[c]) { w->mark[c] = m[c]; diff = 1u; }
        if (diff || !w->mark_ok) ++w->mark_epoch;
        w->mark_room = room; w->mark_bits = bits; w->mark_ok = 1u;
    }
    if (epoch) *epoch = w->mark_epoch;
    return w->mark;
}

unsigned char gg_room_cave_person(unsigned char room)
{
    GgWork *w = g_gg_active ? work() : 0;
    unsigned char r;
    if (!w || room >= 0x80u || (room & 0x08u)) return 0u;
    /* T-442: floors 4+ may hold several shops / gambling rooms. */
    r = w->floor.role[GG_CELL_OF(room)];
    if (r == GG_ROLE_SHOP) return GG_CAVE_SHOP;
    if (r == GG_ROLE_GAMBLE) return GG_CAVE_GAMBLE;
    return 0u;
}

/* T-442: 0-based index of shop room `room` among the floor's shops (cell
 * order), so a second shop on floors 4+ draws its own wares. */
static unsigned char shop_index(const GgWork *w, unsigned char room)
{
    unsigned char c, k = 0u;
    if (room >= 0x80u || (room & 0x08u)) return 0u;
    for (c = 0u; c < GG_CELL_OF(room); ++c) if (w->floor.role[c] == GG_ROLE_SHOP) ++k;
    return k;
}

unsigned char gg_shop_here(void)
{
    return (unsigned char)(g_gg_active &&
                           gg_room_cave_person((unsigned char)F_ram_00EB_R) == GG_CAVE_SHOP);
}

void gg_shop_stock(unsigned char ware[3], unsigned char price[3])
{
    GgWork *w = g_gg_active ? work() : 0;
    unsigned char i;
    for (i = 0u; i < 3u; ++i) { ware[i] = 0x3Fu; price[i] = 0u; }
    if (w) (void)shop_refill(w, ware, price);
}

unsigned char gg_shop_refill(unsigned char ware[3], unsigned char price[3])
{
    GgWork *w = gg_shop_here() ? work() : 0;
    return w ? shop_refill(w, ware, price) : 0u;
}

void gg_shop_bought(unsigned char item)
{
    GgWork *w = gg_shop_here() ? work() : 0;
    unsigned char *sold;
    if (!w) return;
    sold = &w->run.shop_sold[w->run.identity.current_dungeon];
    *sold = (unsigned char)((((*sold >> SHOP_COUNT_SHIFT) + 1u) << SHOP_COUNT_SHIFT) |
                            (*sold & SHOP_HEART_SOLD) | (item == GG_IT_HEART ? SHOP_HEART_SOLD : 0u));
}

/* Gauntlet shop / gambling rooms (user 2026-11-06: walk anywhere): no
 * cave-style line below the old man; his body and both fires are solid
 * 16x16 boxes. Clears the move bits [0F] (as ResetMovingDir) when the step
 * would enter a box Link is not already in. Runs in Link's walker for every
 * player (the multiplayer loop swaps each player's position into it). */
static unsigned char box_hit(unsigned char ax, unsigned char ay, unsigned char bx, unsigned char by)
{
    const int dx = (int)ax - (int)bx, dy = (int)ay - (int)by;
    return (unsigned char)(dx > -16 && dx < 16 && dy > -16 && dy < 16);
}

void gg_cave_bodies_block(void)
{
    const unsigned char d = (unsigned char)(F_ram_000F_R & 0x0Fu);
    unsigned char x, y, nx, ny, slot;
    if (!g_gg_active || !d || !gg_room_cave_person((unsigned char)F_ram_00EB_R)) return;
    x = (unsigned char)F_ram_0070_R4(0u);
    y = (unsigned char)F_ram_0084_R4(0u);
    nx = (unsigned char)(x + ((d & 0x01u) ? 2u : 0u) - ((d & 0x02u) ? 2u : 0u));
    ny = (unsigned char)(y + ((d & 0x04u) ? 2u : 0u) - ((d & 0x08u) ? 2u : 0u));
    for (slot = 1u; slot <= 3u; ++slot) {
        const unsigned char t = (unsigned char)ENEMY_TYPE(slot);
        const unsigned char bx = (unsigned char)F_ram_0070_R4(slot), by = (unsigned char)F_ram_0084_R4(slot);
        if (slot == 1u ? t < 0x6Au : t != 0x40u) continue;   /* person / StandingFire */
        if (box_hit(nx, ny, bx, by) && !box_hit(x, y, bx, by)) { F_ram_000F_R = 0u; return; }
    }
}

static unsigned char row_of(unsigned char i) { return (unsigned char)(10u + 2u * i); }

static void draw_menu(GgWork *w)
{
    char line[29], seed[9];
    unsigned char i;
    const unsigned char f = w->run.identity.current_dungeon;
    gauntlet_seed_text(w->run.identity.seed, seed);
    for (i = 3u; i < 28u; ++i) clear_row(i);
    switch (w->run.menu) {
    case M_INTRO:
        text(4u, 8u, "GANONS GAUNTLET");
        line[0] = 'F'; line[1] = 'L'; line[2] = 'O'; line[3] = 'O'; line[4] = 'R'; line[5] = ' ';
        num(&line[6], (unsigned short)(f + 1u), 1u);
        text(6u, 12u, line);
        text(8u, 9u, "SEED "); text(8u, 14u, seed);
        break;
    case M_PAUSE:
        text(4u, 9u, "GANONS GAUNTLET");
        text(6u, 9u, "SEED "); text(6u, 14u, seed);
        break;
    case M_DEATH:
        text(4u, 11u, "GAME OVER");
        text(6u, 9u, "SEED "); text(6u, 14u, seed);
        break;
    case M_REWARD:
        text(4u, 7u, "CHOOSE ONE REWARD");
        break;
    case M_VICTORY: {
        char t[6];
        unsigned long sec = w->run.frames / 60u;
        text(4u, 9u, "GAUNTLET CLEAR!");
        text(6u, 9u, "SEED "); text(6u, 14u, seed);
        num(t, (unsigned short)(sec / 60u > 999u ? 999u : sec / 60u), 3u);
        text(8u, 9u, "TIME "); text(8u, 14u, t);
        num(t, (unsigned short)(sec % 60u), 2u);
        text(8u, 18u, t);
        text(10u, 9u, "FLOORS 9");
        for (i = 0u; i < GAUNTLET_DUNGEONS; ++i)
            if (w->run.boss_choice[i]) text((unsigned char)(17u + i), 9u, award_name(w->run.boss_choice[i]));
        break;
    }
    case M_SEED: {
        /* Eight hex digits; the heart cursor sits under the edited digit
         * (draw_cursor). Original seed is kept in opt[0..3] so B cancels. */
        text(4u, 10u, "ENTER SEED");
        text(10u, 9u, "SEED "); text(10u, 14u, seed);
        text(14u, 6u, "LEFT RIGHT  DIGIT");
        text(16u, 6u, "UP DOWN     VALUE");
        text(18u, 6u, "A START     PLAY");
        text(20u, 6u, "B           BACK");
        break;
    }
    default: break;
    }
    if (w->run.menu == M_VICTORY) { w->opt[0] = AW_QUIT; w->opt_count = 1u; }
    for (i = 0u; i < w->opt_count; ++i) {
        unsigned char r = (unsigned char)(w->run.menu == M_VICTORY ? 14u : row_of(i));
        text(r, 9u, award_name(w->opt[i]));
    }
}

static void draw_cursor(GgWork *w)
{
    unsigned char r = (unsigned char)(w->run.menu == M_VICTORY ? 14u :
                                      w->run.menu == M_SEED ? 11u : row_of(w->cursor));
    F_ram_0201_R = 0xF3u;
    F_ram_0202_R = 0x02u;
    /* Seed editor: under the edited digit (text col 14 + index). */
    F_ram_0203_R = (unsigned char)(w->run.menu == M_SEED ? (14u + w->run.menu_arg) * 8u : 0x38u);
    F_ram_0200_R = (unsigned char)(r * 8u - 1u);
    roomrom_mode8_cursor();
}

static void open_menu(GgWork *w, unsigned char kind)
{
    gg_spell_cancel();   /* every run screen ends live spell effects */
    /* T-440: any run screen opened in the crypt (reward, death, pause
     * Save and Quit) leaves it: the boss family and cave state go now, as
     * the stairs walk-out would, so no crypt owner survives into the next
     * floor load (mode 3 Sub8 then installs the dungeon scene). */
    if (cave_current_id() == CAVE_ID_MAUSOLEUM) {
        mausoleum_boss_reset();
        cave_exit();
    }
    w->run.menu = kind;
    w->cursor = 0u;
    switch (kind) {
    case M_INTRO:
        if (w->run.phase == GG_PHASE_NONE && gg_save_exists(w->run.slot)) {
            w->opt[0] = AW_CONTINUE; w->opt[1] = AW_NEWRUN; w->opt_count = 2u;
        } else { w->opt[0] = AW_START; w->opt_count = 1u; }
        /* T-435 (user 2026-11-05): seeds can be typed once this file has
         * cleared Ganon's Gauntlet. */
        if (save_game_gauntlet_cleared(w->run.slot) &&
            (w->opt[0] == AW_CONTINUE ||          /* saved run: before CONTINUE */
             (w->run.identity.cleared_mask == 0u && w->run.identity.current_dungeon == 0u &&
              w->run.frames == 0u)))              /* fresh run, before floor 1 */
            w->opt[w->opt_count++] = AW_ENTER_SEED;
        break;
    case M_SEED: {
        const uint32_t s0 = w->run.identity.seed;
        /* Return target on B: the saved-run intro (CONTINUE/NEW RUN) or START. */
        const unsigned char had_continue = (unsigned char)(w->opt[0] == AW_CONTINUE);
        w->opt[0] = (unsigned char)(s0 >> 24); w->opt[1] = (unsigned char)(s0 >> 16);
        w->opt[2] = (unsigned char)(s0 >> 8); w->opt[3] = (unsigned char)s0;
        w->opt[4] = had_continue;
        w->run.menu_arg = 0u;
        w->opt_count = 0u;
        break;
    }
    case M_DEATH: w->opt[0] = AW_RETRY; w->opt[1] = AW_NEWRUN; w->opt[2] = AW_QUIT; w->opt_count = 3u; break;
    case M_PAUSE: w->opt[0] = AW_CONTINUE; w->opt[1] = AW_SAVEQUIT; w->opt[2] = AW_RETRY; w->opt[3] = AW_NEWRUN; w->opt_count = 4u; break;
    case M_REWARD: build_reward(w); break;
    default: w->opt_count = 1u; break;
    }
    GAME_MODE = 0x08u; GAME_SUB = 0u; IS_UPDATING = 0u;
    w->drawn = 0u;
}

static void start_run(GgWork *w, uint32_t seed)
{
    gauntlet_run_begin(&w->run.identity, seed);
    gg_floor_themes(&w->run.identity, w->run.themes);
    w->run.frames = 0u;
    for (unsigned char i = 0u; i < GAUNTLET_DUNGEONS; ++i) {
        w->run.boss_choice[i] = 0u; w->run.rooms[i] = 0u;
        w->run.shop_sold[i] = 0u; w->run.gamble_rounds[i] = 0u;
    }
    w->run.phase = GG_PHASE_PLAY;
    /* MD Remix runs fight Gold Armos (T-315 crypt) in place of one boss,
     * floors 3..8, fixed by the seed. Original files keep NES bosses. */
    w->run.armos_floor = game_profile_is_remix() ?
        (unsigned char)(2u + mix(seed ^ 0xA2205u) % 6u) : 0xFFu;
    w->run.in_crypt = 0u;
    GG_FLAG_MUSIC = 0u;   /* every new run starts on RANDOM; not saved */
    fresh_inventory();
    open_menu(w, M_INTRO);
}

unsigned char gg_begin(unsigned char slot)
{
    GgWork *w;
    uint32_t seed;
    s_quitting = 0u;
    if (scene_workspace_owner() != SCENE_NONE ||
        scene_workspace_acquire(SCENE_GAUNTLET) != SCENE_OK) { g_gg_active = 0u; return 0u; }
    g_gg_active = 1u;
    w = work();
    if (!w) { g_gg_active = 0u; return 0u; }
    w->run.slot = slot;
    w->run.mode = game_profile_is_remix();
    seed = mix((uint32_t)vtimer * 2654435761u ^ ((uint32_t)GG_HVCOUNTER << 16) ^ F_ram_0015_R);
    start_run(w, seed);
    if (gg_save_load(slot, w->body)) {
        /* Show the saved run's seed and floor; CONTINUE restores it all. */
        w->run.identity.seed = ((uint32_t)w->body[0] << 24) | ((uint32_t)w->body[1] << 16) |
                               ((uint32_t)w->body[2] << 8) | w->body[3];
        if (w->body[8] < GAUNTLET_DUNGEONS) w->run.identity.current_dungeon = w->body[8];
        w->run.phase = GG_PHASE_NONE;   /* intro offers CONTINUE RUN / NEW RUN */
        open_menu(w, M_INTRO);
        w->run.phase = GG_PHASE_PLAY;
    }
    return 1u;
}

static void quit_run(void)
{
    if (scene_workspace_release_begin(SCENE_GAUNTLET) == SCENE_OK) s_quitting = 1u;
    else { g_gg_active = 0u; GAME_MODE = 0x00u; GAME_SUB = 1u; IS_UPDATING = 1u; }
}

static void leave_screen(void)
{
    /* NES UpdateMode8 handle_activated: ResetPlayerState, clock off,
     * SilenceAllSound, so no death/game-over song survives the screen. */
    F_ram_00AC_R4 = 0u;
    F_ram_066C_R2 = 0u;
    (void)core_silence_all_sound();
}

static void activate(GgWork *w)
{
    const unsigned char a = w->opt[w->cursor];
    const unsigned char f = w->run.identity.current_dungeon;
    leave_screen();
    switch (w->run.menu) {
    case M_INTRO:
        if (a == AW_ENTER_SEED) { open_menu(w, M_SEED); return; }
        /* Fresh entropy: a fixed XOR toggled saved runs between two seeds. */
        if (a == AW_NEWRUN) { start_run(w, mix(w->run.identity.seed ^ (uint32_t)vtimer * 2654435761u ^ ((uint32_t)GG_HVCOUNTER << 16))); return; }
        if (a == AW_CONTINUE) {
            if (!load_run(w)) { start_run(w, w->run.identity.seed); return; }
        } else {
            floor_begin(w, f, 0u);
            save_run(w);      /* autosave at the floor boundary */
        }
        go_floor(w);
        /* Back in play: a later GameMode 8 (death, pad-2 menu, pause
         * Save and Quit) must open the run screen, not this intro. */
        w->run.menu = M_NONE;
        return;
    case M_PAUSE:
        if (a == AW_CONTINUE) {
            GAME_MODE = 0x03u; GAME_SUB = 0u; IS_UPDATING = 0u;   /* floor entrance */
            w->run.menu = M_NONE;
            return;
        }
        if (a == AW_SAVEQUIT) { save_run(w); quit_run(); return; }
        /* fall through: Run It Back / New Run as on the death screen */
    case M_DEATH:
        if (a == AW_QUIT) { gg_save_erase(w->run.slot); quit_run(); return; }
        if (w->run.menu == M_DEATH && w->run.deaths < 255u) ++w->run.deaths;
        if (a == AW_NEWRUN) start_run(w, w->run.identity.seed + 0x9E3779B9u);
        else start_run(w, w->run.identity.seed);   /* Run It Back: same seed */
        return;
    case M_REWARD:
        give(a);
        w->run.boss_choice[f] = a;
        w->run.reward_pending = 0u;
        if (f >= 8u) {
            w->run.phase = GG_PHASE_VICTORY;
            save_game_gauntlet_mark_cleared(w->run.slot);   /* T-435 seed entry */
            open_menu(w, M_VICTORY);
            return;
        }
        w->run.identity.cleared_mask |= (uint16_t)(1u << f);
        w->run.identity.current_dungeon = (unsigned char)(f + 1u);
        open_menu(w, M_INTRO);
        return;
    case M_VICTORY:
        gg_save_erase(w->run.slot);
        quit_run();
        return;
    default: break;
    }
    draw_menu(w);
}

/* T-435 seed editor: Left/Right pick a digit, Up/Down change it (wraps),
 * A/Start begins a fresh run on that seed, B returns unchanged. */
static void seed_input(GgWork *w)
{
    const unsigned char b = BUTTONS;
    uint32_t s = w->run.identity.seed;
    if (b & (BTN_START | BTN_A)) {
        leave_screen();
        start_run(w, s);            /* intro shows START with this seed */
        return;
    }
    if (b & BTN_B) {
        w->run.identity.seed = ((uint32_t)w->opt[0] << 24) | ((uint32_t)w->opt[1] << 16) |
                               ((uint32_t)w->opt[2] << 8) | w->opt[3];
        w->run.phase = w->opt[4] ? GG_PHASE_NONE : GG_PHASE_PLAY;
        open_menu(w, M_INTRO);
        w->run.phase = GG_PHASE_PLAY;
        return;
    }
    if (b & BTN_LEFT) w->run.menu_arg = (unsigned char)((w->run.menu_arg + 7u) & 7u);
    if (b & BTN_RIGHT) w->run.menu_arg = (unsigned char)((w->run.menu_arg + 1u) & 7u);
    if (b & (BTN_UP | BTN_DOWN)) {
        const unsigned char shift = (unsigned char)((7u - w->run.menu_arg) * 4u);
        uint32_t d = (s >> shift) & 15u;
        d = (b & BTN_UP) ? ((d + 1u) & 15u) : ((d + 15u) & 15u);
        s = (s & ~((uint32_t)15u << shift)) | (d << shift);
        w->run.identity.seed = s;
    }
    if (b & (BTN_LEFT | BTN_RIGHT | BTN_UP | BTN_DOWN)) draw_menu(w);
    draw_cursor(w);
}

unsigned char gg_menu_update(void)
{
    GgWork *w;
    if (!g_gg_active) return 0u;
    if (s_quitting) {
        if (scene_workspace_release_poll(SCENE_GAUNTLET) != SCENE_BUSY) {
            s_quitting = 0u;
            g_gg_active = 0u;
            GAME_MODE = 0x00u; GAME_SUB = 1u; IS_UPDATING = 1u;
        }
        return 1u;
    }
    w = work();
    if (!w) return 0u;
    if (w->run.menu == M_NONE)   /* death (no hearts left) or pause Save and Quit */
        open_menu(w, ((INV(0x066Fu) & 0x0Fu) == 0u && INV(0x0670u) == 0u) ? M_DEATH : M_PAUSE);
    if (!IS_UPDATING) {
        if (GAME_SUB == 0u) {
            roomrom_mode8_blank();
            transfer_buf_nt_cleared();
            room_patch_and_cue_level_palettes_transfer();
            room_clear_room_history();
            GAME_SUB = 1u;
            return 1u;
        }
        draw_menu(w);
        roomrom_mode8_show();
        GAME_SUB = 0u;
        IS_UPDATING = 1u;
        draw_cursor(w);
        return 1u;
    }
    if (w->run.menu == M_SEED) { seed_input(w); return 1u; }
    if (BUTTONS & (BTN_SELECT | BTN_DOWN)) w->cursor = (unsigned char)((w->cursor + 1u) % w->opt_count);
    if (BUTTONS & BTN_UP) w->cursor = (unsigned char)(w->cursor ? w->cursor - 1u : w->opt_count - 1u);
    if (BUTTONS & (BTN_START | BTN_A)) activate(w);
    if (GAME_MODE == 0x08u && g_gg_active && !s_quitting) draw_cursor(w);
    return 1u;
}

unsigned char gg_on_floor_cleared(void)
{
    GgWork *w;
    if (!g_gg_active || !(w = work())) return 0u;
    w->run.rooms[w->run.identity.current_dungeon] = w->floor.room_count;
    w->run.reward_pending = 1u;
    open_menu(w, M_REWARD);
    return 1u;
}

unsigned char gg_on_victory(void)
{
    GgWork *w;
    if (!g_gg_active || !(w = work())) return 0u;
    if (w->run.phase == GG_PHASE_VICTORY) return 1u;
    w->run.rooms[8] = w->floor.room_count;
    w->run.reward_pending = 1u;
    open_menu(w, M_REWARD);
    return 1u;
}

void gg_play_tick(unsigned char room, short link_x, short link_y, unsigned char link_dir)
{
    GgWork *w;
    if (!g_gg_active || !(w = work())) return;
    w->run.frames++;
    gg_spell_tick();
    if (w->run.in_crypt && F_ram_0010_R == 0u && cave_current_id() == 0u &&
        room != 0x41u && GAME_MODE == 0x05u) {
        /* Crypt floors never open the overworld: back to the graveyard. */
        F_ROOM_ID_ALT = 0x41u;
        GAME_MODE = 0x02u; GAME_SUB = 0u; IS_UPDATING = 0u;
        return;
    }
    if (w->run.in_crypt) {
        if (F_ram_0010_R == 0u && cave_current_id() == 0u && room == 0x41u) {
            if (RAM(0x067Fu + 0x41u) & 0x10u) { /* native_ram bulk:dyn_addr */
                /* Fallback: outside after the defeat (room41 item bit $10,
                 * mausoleum_boss reward_begin_defeat). */
                w->run.in_crypt = 0u;
                (void)gg_on_floor_cleared();
            } else if (GAME_MODE == 0x05u) {
                /* T-440 (user 2026-11-06): the crypt stairs lead straight
                 * into the fight. Landed in the graveyard: enter the open
                 * grave's stairs ($41 (128,141), T-315) on the next cave
                 * check (re-requested each tick until the entry starts). */
                roomrom_main_request_cave_entry(128u, 141u);
            }
        } else if (cave_current_id() == CAVE_ID_MAUSOLEUM) {
            /* Gold Armos down (no Master Sword under the Gauntlet): the
             * floor reward menu opens in the crypt; open_menu leaves it. */
            if (mausoleum_boss_reward_phase() == MBR_TAKEN) {
                w->run.in_crypt = 0u;
                (void)gg_on_floor_cleared();
            }
        }
        return;
    }
    if (F_ram_0010_R == 0u) return;
    if (w->floor.boss_kind == GG_BOSS_ARMOS && room == w->floor.boss &&
        (link_x & 15) == 0 && (link_y & 15) == 13) {
        const unsigned char tile = collision_get_collidable_tile_still(0u);
        if (tile >= 0x70u && tile < 0x74u) {
            /* Crypt stairs: the graveyard with its grave already open; the
             * party walks down into the existing Gold Armos encounter. */
            RAM(0x067Fu + 0x41u) = (unsigned char)((RAM(0x067Fu + 0x41u) | 0x20u) & (unsigned char)~0x10u); /* native_ram bulk:dyn_addr */
            w->run.in_crypt = 1u;
            /* T-440: the graveyard load ends in the grave's cave entry and
             * is never shown (main.c InitMode3 Sub8 cover). */
            roomrom_main_request_cave_entry(128u, 141u);
            F_ROOM_ID_ALT = 0x41u;
            F_ram_0010_R = 0u;
            GAME_MODE = 0x02u; GAME_SUB = 0u; IS_UPDATING = 0u;
            return;
        }
    }
    (void)link_x; (void)link_y; (void)link_dir;
}

/* Farore's Wind (gauntlet_spells.c): only inside a floor, in play, never
 * in the Gold Armos crypt and not from the start room itself. */
unsigned char gg_floor_warp_ok(void)
{
    GgWork *w = g_gg_active ? work() : 0;
    return (unsigned char)(w && !w->run.in_crypt && GAME_MODE == 0x05u &&
                           F_ram_0010_R != 0u && (unsigned char)F_ram_00EB_R != w->floor.start);
}

unsigned char gg_shop_room(void)
{
    GgWork *w = g_gg_active ? work() : 0;
    return w ? w->floor.shop : GG_NO_ROOM;
}

/* Dynamite: wall slot `dir` (DOOR_DIR E,W,S,N) of generated room `room`
 * may be blown open only when the room behind it is a used cell of this
 * floor, neither side's doorway port is blocked by room tiles (catalog
 * port_comp 3), and neither side has stairs beside that doorway (T-439
 * stair_doors: stairs never touch a door). */
unsigned char gg_wall_blastable(unsigned char room, unsigned char dir)
{
    static const signed char k_step[4] = { 1, -1, 16, -16 };
    GgWork *w = g_gg_active ? work() : 0;
    unsigned char next, side;
    if (!w || dir > 3u || room >= 0x80u || (room & 0x08u)) return 0u;
    next = (unsigned char)(room + k_step[dir]);
    if (next >= 0x80u || (next & 0x08u)) return 0u;
    for (side = 0u; side < 2u; ++side) {
        const unsigned char r = side ? next : room;
        const unsigned char d = side ? (unsigned char)(dir ^ 1u) : dir;
        const unsigned short k = w->floor.src[GG_CELL_OF(r)];
        const GgSrcRoom *c;
        if (!k) return 0u;
        c = &gg_catalog[k - 1u];
        if (((c->port_comp >> (2u * d)) & 3u) == 3u) return 0u;
        if (c->stair_doors & GG_PORT(d)) return 0u;
    }
    return 1u;
}

/* Room-clear small drop (gauntlet_clear_drop.c, user 2026-11-06): once per
 * generated combat room per floor install. Start, boss, mini-boss, exit,
 * shop, gamble and cellar rooms never qualify. Roll = run seed (rewards
 * stream) mixed with the room, so seeded runs repeat. */
unsigned char gg_clear_drop_claim(unsigned char room, unsigned char *roll)
{
    GgWork *w = g_gg_active ? work() : 0;
    const GgFloor *f;
    unsigned char cell, bit;
    uint32_t s;
    if (!w || room >= 0x80u || (room & 0x08u)) return 0u;
    f = &w->floor;
    if (room == f->start || room == f->boss || room == f->exit) return 0u;
    cell = GG_CELL_OF(room);
    if (f->role[cell] != GG_ROLE_NONE) return 0u;   /* shops, gambling, mini-bosses, island (T-442) */
    if (!f->src[cell]) return 0u;
    bit = (unsigned char)(1u << (cell & 7u));
    if (w->clear_drop[cell >> 3] & bit) return 0u;
    w->clear_drop[cell >> 3] |= bit;
    if (gg_stream_seed(&w->run.identity, f->floor, GG_STREAM_REWARDS, &s) != GG_OK)
        s = w->run.identity.seed;
    *roll = (unsigned char)(mix(s ^ ((uint32_t)room << 16) ^ 0xC1EA0D05u) >> 8);
    return 1u;
}

const unsigned char *gg_level_block(void)
{
    GgWork *w = g_gg_active ? work() : 0;
    return w ? w->image : 0;
}
const unsigned char *gg_level_info(void)
{
    GgWork *w = g_gg_active ? work() : 0;
    return w ? w->image + GG_BLOCK_BYTES : 0;
}

unsigned char gg_source_room(unsigned char room, unsigned char *quest,
                             unsigned char *level, unsigned char *src_room)
{
    GgWork *w;
    const GgSrcRoom *r;
    unsigned char cell;
    if (!g_gg_active || !(w = work()) || room >= 128u || (room & 0x08u)) return 0u;
    cell = GG_CELL_OF(room);
    if (!w->floor.src[cell]) return 0u;
    r = &gg_catalog[w->floor.src[cell] - 1u];
    *quest = (unsigned char)((r->qlv >> 7) + 1u);
    *level = (unsigned char)(r->qlv & 0x0Fu);
    *src_room = r->room;
    return 1u;
}

unsigned char gg_seed_text(char *out)
{
    GgWork *w;
    if (!out || !g_gg_active || !(w = work())) return 0u;
    gauntlet_seed_text(w->run.identity.seed, out);
    return 1u;
}

unsigned char gg_floor_number(void)
{
    GgWork *w;
    if (!g_gg_active || !(w = work())) return 0u;
    return (unsigned char)(w->run.identity.current_dungeon + 1u);
}

unsigned char gg_ganon_sword_finish(void)
{
    return (unsigned char)(g_gg_active && F_ram_0010_R == 9u);
}

const unsigned char *gg_wall_face(unsigned char dir)
{
    /* Wall art at the LayOutDoors face cells; identical in both maps
     * (verified from the captured blobs of every type-1 doorway). */
    static const unsigned char k_wall[4][12] = {
        { 0xDF,0xDF,0xDF,0xDF,0xF5,0xF5,0xDF,0xDF,0xDF,0xDF,0xF5,0xF5 },
        { 0xF5,0xF5,0xDE,0xDE,0xDE,0xDE,0xF5,0xF5,0xDE,0xDE,0xDE,0xDE },
        { 0xDD,0xDD,0xF5,0xDD,0xDD,0xF5,0xDD,0xDD,0xF5,0xDD,0xDD,0xF5 },
        { 0xF5,0xDC,0xDC,0xF5,0xDC,0xDC,0xF5,0xDC,0xDC,0xF5,0xDC,0xDC },
    };
    return dir < 4u ? k_wall[dir] : 0;
}

/* T-442: 1 when `room` is the current floor's water-island item room. */
unsigned char gg_island_room(unsigned char room)
{
    GgWork *w = g_gg_active ? work() : 0;
    if (!w || room >= 0x80u || (room & 0x08u)) return 0u;
    return (unsigned char)(w->floor.role[GG_CELL_OF(room)] == GG_ROLE_ISLAND);
}

/* T-442: the magic boomerang fetches the island room's item in both
 * profiles (Remix already lets it take every room item, T-418). */
unsigned char gg_island_boomerang(void)
{
    return (unsigned char)(g_gg_active && INV(0x0675u) != 0u && gg_island_room((unsigned char)F_ram_00EB_R));
}

/* T-447: Gauntlet item ids (gg_item_art.h, art index order) <-> awards.
 * A room item or shop ware with one of these ids is a world object with its
 * own sprite; taking it grants the award. */
static const unsigned char k_gia_award[GIA_COUNT] = {
    AW_GLASS, AW_BOOTS, AW_SPIN, AW_DRING, AW_DYNAMITE, AW_BAG_QUIVER,
    AW_LIGHT_ARROW, AW_GMAP, AW_GCOMPASS, AW_GSHIELD, AW_PURPLE
};

/* Gauntlet item id -> award (caller checked gia_of_item). */
unsigned char gg_award_of_item(unsigned char item_id)
{
    return k_gia_award[gia_of_item(item_id)];
}

/* Award -> Gauntlet item id, 0xFF when the award has no world item. */
unsigned char gg_item_of_award(unsigned char a)
{
    unsigned char i;
    for (i = 0u; i < GIA_COUNT; ++i) if (k_gia_award[i] == a) return gia_item(i);
    return 0xFFu;
}

void gg_award_ext_item(unsigned char item_id)
{
    const unsigned char g = gia_of_item(item_id);
    const unsigned char pickup = (unsigned char)F_ram_0505_R2, timer = (unsigned char)F_ram_0506_R2;
    if (g == 0xFFu) return;
    give(k_gia_award[g]);
    /* give() is the menu path (no hold pose); TakeItem keeps its lift. */
    F_ram_0505_R2 = pickup;
    F_ram_0506_R2 = timer;
}

/* T-447: room item id of `room` as loaded (boss_framework.c, LevelBlock attr
 * E & $1F): GG_IT_GX in a Gauntlet floor names a Gauntlet item id. */
unsigned char gg_room_item(unsigned char room, unsigned char item)
{
    GgWork *w;
    unsigned char k;
    if (item != GG_IT_GX || !g_gg_active || !(w = work())) return item;
    for (k = 0u; k < w->floor.gx_count; ++k)
        if (w->floor.gx_room[k] == room) return w->floor.gx_item[k];
    return GG_IT_NONE;
}
