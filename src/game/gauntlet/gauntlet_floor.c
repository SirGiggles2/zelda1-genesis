/* NES source: Z_05 LayOutDoors/FindDoorAttrByDoorBit/CheckSecretTrigger,
 *             Z_01 GetShortcutOrItemXYForRoom, Variables.inc LevelInfo_*.
 * Drained C: NONE (new mode). The emitted LevelBlock/LevelInfo image is
 *             consumed unchanged by the existing door/enemy/item/map owners.
 * Coverage: NONE (no NES Gauntlet counterpart).
 * Stance: GREENFIELD generator over source-authenticated Q1/Q2 rooms
 *         (gauntlet_catalog, T-266). No combat RNG is consumed.
 *
 * Solvability rules (constructive, not sampled):
 *  - Every tree edge is open, a shutter on the side of a room whose clear
 *    opens it (trigger 7), or a key lock. Bomb walls / false walls appear
 *    only on loop edges, so no bomb is ever required.
 *  - Locks split the tree into zones; each lock's key is the reward of a
 *    room in its parent zone. Keys reachable = opened + boundary locks, so
 *    any spending order leaves a key for every reachable closed lock.
 *  - Ports a room uses all share one walkable region of the captured
 *    room (catalog flood), and every reward sits in that region.
 *  - Stairs never touch a doorway (T-439): a room is refused for a cell
 *    when any wall that will carry a door of any type (tree port, loop
 *    edge, start entrance) is in its catalog stair_doors mask. Another
 *    room is picked from the same seeded stream, so floors stay
 *    deterministic per seed.
 *  - Boss weapon needs (recorder for Digdogger, a bow for Gohma (its
 *    pickup carries wooden arrows),
 *    bombs for Dodongo) are placed before the boss when not owned.
 *  - Water-island item room (T-442): a source room whose item square
 *    (6,3) is an island ringed by one square of water; foes removed, the
 *    big item present from entry. Placed (about 1 floor in 4) only when
 *    the floor-entry party owns the magic boomerang, the step ladder or
 *    the Old Man's Diamond Ring, each of which reaches it.
 *  - Floors 4+ (GG_MULTI_FLOOR): 1-2 shops, 1-2 gambling rooms (gambling
 *    floors), 1-2 mini-bosses and 1-3 item cellars, each count on its own
 *    stream copy so floors 1-3 keep their single rooms.
 */
#include "gauntlet_floor.h"
#include "gauntlet_layout.h"
#include "gauntlet_catalog.h"
/* T-447: treasure-taken bits by item id; Gauntlet item ids reach $2F. */
typedef unsigned long long gg_mask_t;

#define DT_OPEN 0u
#define DT_WALL 1u
#define DT_FALSE 2u
#define DT_BOMB 4u
#define DT_KEY 5u
#define DT_SHUTTER 7u

static uint32_t rnd(uint32_t *s)
{
    uint32_t x = *s ? *s : 0x2545F491u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}
static unsigned char below(uint32_t *s, unsigned char n)
{
    return n ? (unsigned char)((rnd(s) >> 8) % n) : 0u;
}

/* Enemy CHR bank (PatternBlockUWSP127/358/469) and boss bank
 * (UWSPBoss1257/3468/9) per internal level, Z_06 level CHR tables. */
static const unsigned char k_grp[10]  = { 0, 0, 0, 1, 2, 1, 2, 0, 1, 2 };
static const unsigned char k_bank[10] = { 0, 0, 0, 1, 1, 0, 1, 0, 1, 2 };

static unsigned char src_level(const GgSrcRoom *r) { return (unsigned char)(r->qlv & 0x0Fu); }
static unsigned char src_monster(const GgSrcRoom *r)
{
    return (unsigned char)((r->attr[2] & 0x3Fu) | ((r->attr[3] & 0x80u) >> 1));
}
static unsigned char port_comp(const GgSrcRoom *r, unsigned char dir)
{
    return (unsigned char)((r->port_comp >> (2u * dir)) & 3u);
}
/* Region shared by every port in `ports`, 3 = none. */
static unsigned char ports_region(const GgSrcRoom *r, unsigned char ports)
{
    unsigned char d, k = 0xFFu;
    for (d = 0u; d < 4u; ++d) {
        unsigned char c;
        if (!(ports & GG_PORT(d))) continue;
        c = port_comp(r, d);
        if (c == 3u) return 3u;
        if (k == 0xFFu) k = c;
        else if (k != c) return 3u;
    }
    return k == 0xFFu ? 3u : k;
}
static unsigned char item_pos(const GgSrcRoom *r, unsigned char region)
{
    unsigned char i;
    for (i = 0u; i < 4u; ++i)
        if (((r->pos_comp >> (2u * i)) & 3u) == region) return i;
    return 0xFFu;
}
/* Stairs usable in this placement: visible or push-revealed stairs and the
 * emerge square both inside the region the room's doorways use. */
static unsigned char stairs_ok(const GgSrcRoom *r, unsigned char region)
{
    const unsigned char st = r->stairs;
    return (unsigned char)((st & 3u) && ((st >> 2) & 3u) == region && ((st >> 4) & 3u) == region);
}

static unsigned char boss_kind(unsigned char monster)
{
    if (monster == 0x31u || monster == 0x32u) return GG_BOSS_DODONGO;
    if (monster == 0x38u || monster == 0x39u) return GG_BOSS_DIGDOGGER;
    if (monster == 0x33u || monster == 0x34u) return GG_BOSS_GOHMA;
    if (monster == 0x3Eu) return GG_BOSS_GANON;
    return GG_BOSS_NORMAL;
}
static unsigned char is_boss_monster(unsigned char m)
{
    return (unsigned char)((m >= 0x31u && m <= 0x34u) || m == 0x38u || m == 0x39u ||
                           m == 0x3Cu || m == 0x3Du || m == 0x3Eu || (m >= 0x42u && m <= 0x45u));
}

void gg_floor_themes(const GauntletRun *run, unsigned char out[GAUNTLET_DUNGEONS])
{
    /* Difficulty order (user 2026-11-05): levels 1..8 ascend, then one
     * left-to-right pass of seeded adjacent swaps. A level moves at most
     * one floor earlier, so floor 1 is level 1 or 2 and floor f is never
     * harder than level f + 2. Floor 9 is level 9. */
    uint32_t s = 0u;
    unsigned char i;
    (void)gg_stream_seed(run, 0u, GG_STREAM_ENEMIES, &s);
    s ^= 0xA5A5A5A5u;
    for (i = 0u; i < 8u; ++i) out[i] = (unsigned char)(i + 1u);
    for (i = 0u; i < 7u; ++i)
        if (below(&s, 2u)) { unsigned char t = out[i]; out[i] = out[i + 1u]; out[i + 1u] = t; }
    out[8] = 9u;
}

unsigned char gg_floor_has_gamble(const GauntletRun *run, unsigned char floor)
{
    uint32_t s = 0u;
    unsigned char order[GAUNTLET_DUNGEONS], i, k;
    if (floor >= GAUNTLET_DUNGEONS) return 0u;
    (void)gg_stream_seed(run, 0u, GG_STREAM_GAMBLING, &s);
    for (i = 0u; i < GAUNTLET_DUNGEONS; ++i) order[i] = i;
    for (i = GAUNTLET_DUNGEONS - 1u; i > 0u; --i) {
        unsigned char j = (unsigned char)(below(&s, (unsigned char)(i + 1u)) % GAUNTLET_DUNGEONS), t = order[i];
        order[i] = order[j]; order[j] = t;
    }
    k = (unsigned char)(2u + below(&s, 3u));
    for (i = 0u; i < k; ++i) if (order[i] == floor) return 1u;
    return 0u;
}

unsigned char gg_floor_theme_quest(const GauntletRun *run, unsigned char floor)
{
    uint32_t s = 0u;
    (void)gg_stream_seed(run, floor, GG_STREAM_ENEMIES, &s);
    return (unsigned char)(((s >> 7) & 1u) + 1u);
}

#define ROLE_NORMAL 0u
#define ROLE_START 1u
#define ROLE_BOSS 2u
#define ROLE_EXIT 3u
#define ROLE_CRYPT 4u
#define ROLE_MINIBOSS 5u
#define ROLE_SHOP 6u
/* Crypt entrance from any CHR group: used only when the floor's own group
 * has no crypt room whose stairs clear this cell's doors (T-439). The
 * crypt is foe-free (cc = 0), so the enemy CHR bank group does not apply. */
#define ROLE_CRYPT_ANY 7u
/* Water-island item room (T-442): catalog island rooms only. Foes are
 * removed, so the CHR group does not apply (as ROLE_CRYPT_ANY). */
#define ROLE_ISLAND 8u
/* Shop and gambling rooms: UnderworldPerson $4C (catalog Q1 L1 room $41's
 * old man). Room data cannot name a cave person (UW object ids >= $62 are
 * object lists), so the old man becomes the NES cave shop or money game
 * when he initializes (enemy_loop.c, gg_room_cave_person, T-436). */
#define GG_SHOP_PERSON 0x4Cu
/* Difficulty of a source room: internal level, Q2 rooms rank three levels
 * harder (Q2 L1 enemies match Q1 L4). Floor band (user 2026-11-05: scale
 * with each floor, floor 1 not too hard): floor f admits rooms rated
 * lo..hi with hi = max(f + 2, theme) and lo = f - 2; floor 9 is level 9. */
static unsigned char room_rating(const GgSrcRoom *r)
{
    return (unsigned char)(src_level(r) + ((r->qlv & 0x80u) ? 3u : 0u));
}
static unsigned char in_band(const GgSrcRoom *r, unsigned char theme, unsigned char floor)
{
    const unsigned char d = room_rating(r);
    unsigned char hi = (unsigned char)(floor + 2u), lo = (unsigned char)(floor >= 2u ? floor - 2u : 0u);
    if (theme == 9u) return 1u;
    if (hi < theme) hi = theme;
    return (unsigned char)(d >= lo && d <= hi);
}

static unsigned char room_fits(const GgSrcRoom *r, unsigned char role, unsigned char theme,
                               unsigned char ports, unsigned char doors,
                               const unsigned char *stair_budget, unsigned char strict)
{
    const unsigned char lv = src_level(r), k = r->kind;
    if (ports_region(r, ports) == 3u) return 0u;
    if (r->stair_doors & doors) return 0u;   /* T-439: no door beside stairs */
    switch (role) {
    case ROLE_BOSS:
        /* Gohma needs a bow (carries arrows), Digdogger the recorder: they are
         * placed on this floor when missing, never assumed. */
        if (!(k & GG_K_BOSS) || !is_boss_monster(src_monster(r))) return 0u;
        if (theme == 9u) return (unsigned char)(lv == 9u);
        return (unsigned char)(lv != 9u && k_grp[lv] == k_grp[theme] && k_bank[lv] == k_bank[theme]);
    case ROLE_MINIBOSS:
        /* Second boss: same CHR banks, sword is enough (no Dodongo,
         * Digdogger, Gohma, Ganon), never the floor's own boss room. */
        return (unsigned char)((k & GG_K_BOSS) && is_boss_monster(src_monster(r)) &&
            boss_kind(src_monster(r)) == GG_BOSS_NORMAL && lv != 9u && theme != 9u &&
            k_grp[lv] == k_grp[theme] && k_bank[lv] == k_bank[theme]);
    case ROLE_EXIT:
        if (!(k & GG_K_TRIFORCE)) return 0u;
        if (theme == 9u) return (unsigned char)(lv == 9u);
        return (unsigned char)(lv != 9u && k_grp[lv] == k_grp[theme]);
    case ROLE_SHOP: {
        /* NES person room (old man + fire pair), plain talkers only: no
         * grumble ($36), bomb seller ($4F) or life-or-money ($51). */
        const unsigned char m = src_monster(r);
        if ((k & (GG_K_PERSON | GG_K_FOES | GG_K_STAIRS | GG_K_BOSS | GG_K_TRIFORCE)) != GG_K_PERSON) return 0u;
        if (m < 0x4Bu || m > 0x52u || m == 0x4Fu || m == 0x51u) return 0u;
        return (unsigned char)(k_grp[lv] == k_grp[theme]);
    }
    case ROLE_ISLAND:
        /* The island must be one ladder square from the region these
         * doorways use (catalog island bit per region). */
        return (unsigned char)((r->island >> ports_region(r, ports)) & 1u);
    case ROLE_CRYPT:
    case ROLE_CRYPT_ANY:
        /* Gold Armos crypt entrance: visible stairs in the doorway region. */
        return (unsigned char)((k & GG_K_STAIRS) && (r->stairs & 3u) == 1u &&
                               stairs_ok(r, ports_region(r, ports)) &&
                               (role == ROLE_CRYPT_ANY || k_grp[lv] == k_grp[theme]));
    default:
        if (k & (GG_K_BOSS | GG_K_TRIFORCE | GG_K_PERSON | GG_K_SPECIAL)) return 0u;
        if (boss_kind(src_monster(r)) != GG_BOSS_NORMAL) return 0u;   /* Gohma/Digdogger/Dodongo: boss role only */
        if ((k & GG_K_STAIRS) && (role != ROLE_NORMAL || !*stair_budget ||
            !stairs_ok(r, ports_region(r, ports)))) return 0u;
        if (k_grp[lv] != k_grp[theme]) return 0u;
        if ((r->attr[5] & 7u) == 4u || (r->attr[5] & 7u) == 6u) return 0u;
        if (item_pos(r, ports_region(r, ports)) == 0xFFu) return 0u;
        if (role == ROLE_START && (k & GG_K_FOES) && strict && !(k & GG_K_START)) return 0u;
        return 1u;
    }
}

/* Pick a catalog room for a role. Returns index or 0xFFFF. Passes, first
 * non-empty wins: unused in band, any in band, unused, any. */
static unsigned short pick_room(uint32_t *s, unsigned char role, unsigned char theme,
                                unsigned char ports, unsigned char doors, const unsigned char *used,
                                const GgInv *inv, unsigned char floor,
                                const unsigned char *stair_budget)
{
    static const unsigned char k_pass_unused[4] = { 1u, 0u, 1u, 0u };
    static const unsigned char k_pass_band[4] = { 1u, 1u, 0u, 0u };
    unsigned short i, n = 0u, pickn, fallback = 0xFFFFu;
    unsigned char pass;
    (void)inv;
    for (pass = 0u; pass < 4u; ++pass) {
        n = 0u;
        for (i = 0u; i < gg_catalog_count; ++i) {
            const GgSrcRoom *r = &gg_catalog[i];
            if (k_pass_unused[pass] && (used[i >> 3] & (1u << (i & 7u)))) continue;
            if (k_pass_band[pass] && !in_band(r, theme, floor)) continue;
            if (!room_fits(r, role, theme, ports, doors, stair_budget, (unsigned char)(pass == 0u))) continue;
            if (fallback == 0xFFFFu) fallback = i;
            ++n;
        }
        if (n) break;
    }
    if (!n) return fallback;
    pickn = (unsigned short)((rnd(s) >> 8) % n);
    for (i = 0u; i < gg_catalog_count; ++i) {
        const GgSrcRoom *r = &gg_catalog[i];
        if (k_pass_unused[pass] && (used[i >> 3] & (1u << (i & 7u)))) continue;
        if (k_pass_band[pass] && !in_band(r, theme, floor)) continue;
        if (!room_fits(r, role, theme, ports, doors, stair_budget, (unsigned char)(pass == 0u))) continue;
        if (pickn-- == 0u) return i;
    }
    return fallback;
}

/* Zone of each cell: index of the nearest lock edge above it (0 = root). */
static void compute_zones(const GgLayout *l, const unsigned char dt[GG_CELLS][4],
                          unsigned char zone[GG_CELLS])
{
    unsigned char order[GG_CELLS], n = 0u, i, c, d, depth;
    for (c = 0u; c < GG_CELLS; ++c) zone[c] = 0xFFu;
    /* Tree cells by increasing depth: a child takes its parent's zone,
     * or its own cell index + 1 when the tree edge into it is locked. */
    for (depth = 0u; depth < GG_CELLS && n < l->count; ++depth)
        for (c = 0u; c < GG_CELLS; ++c) if (l->depth[c] == depth) order[n++] = c;
    for (i = 0u; i < n; ++i) {
        c = order[i];
        if (c == l->start) { zone[c] = 0u; continue; }
        d = l->parent_dir[c];
        {
            unsigned char p = gg_cell_step(c, d);
            zone[c] = (dt[c][d] == DT_KEY) ? (unsigned char)(c + 1u) : zone[p];
        }
    }
}

/* Generated room id of a person room (shop or gambling): no foes, items,
 * shutters or key locks. */
static unsigned char person_room(const GgFloor *f, unsigned char room)
{
    unsigned char r;
    if (room >= 0x80u || (room & 0x08u)) return 0u;
    r = f->role[GG_CELL_OF(room)];
    return (unsigned char)(r == GG_ROLE_SHOP || r == GG_ROLE_GAMBLE);
}

/* Cell `c` is a person room's cell or one of its tree ancestors (start
 * excluded), for every shop and gambling room of the floor. */
static unsigned char on_person_path(const GgLayout *l, const GgFloor *f, unsigned char c)
{
    unsigned char p, x, n;
    for (p = 0u; p < GG_CELLS; ++p) {
        if (f->role[p] != GG_ROLE_SHOP && f->role[p] != GG_ROLE_GAMBLE) continue;
        x = p;
        for (n = 0u; n < GG_CELLS && x != l->start && x < GG_CELLS; ++n) {
            if (x == c) return 1u;
            x = gg_cell_step(x, l->parent_dir[x]);
        }
    }
    return 0u;
}

/* Cells free for a special room: in the tree at depth >= min_depth, not
 * start/boss/exit, no role yet, not the boss's parent when avoid_bp (its
 * Dodongo bombs and shutter); leaf_only = dead ends only. Cell order. */
static unsigned char special_cells(const GgLayout *l, const GgFloor *f, unsigned char min_depth,
                                   unsigned char leaf_only, unsigned char avoid_bp,
                                   unsigned char cand[GG_CELLS])
{
    const unsigned char bp = gg_cell_step(l->boss, l->parent_dir[l->boss]);
    unsigned char c, nc = 0u;
    for (c = 0u; c < GG_CELLS; ++c) {
        const unsigned char p = l->ports[c];
        if (l->depth[c] == 0xFFu || l->depth[c] < min_depth || c == l->start || c == l->boss ||
            c == l->exit || f->role[c] != GG_ROLE_NONE || (avoid_bp && c == bp)) continue;
        if (leaf_only && !(p && !(p & (unsigned char)(p - 1u)))) continue;
        cand[nc++] = c;
    }
    return nc;
}

/* Up to `extra` more rooms of `role` on free dead ends (floors 4+). */
static void add_special(uint32_t *s, const GgLayout *l, GgFloor *f, unsigned char role,
                        unsigned char min_depth, unsigned char extra)
{
    unsigned char cand[GG_CELLS], nc;
    while (extra--) {
        nc = special_cells(l, f, min_depth, 1u, 1u, cand);
        if (!nc) return;
        f->role[cand[below(s, nc)]] = role;
    }
}

/* Generated room id of the first cell holding `role`, 255 = none. */
static unsigned char first_role(const GgFloor *f, unsigned char role)
{
    unsigned char c;
    for (c = 0u; c < GG_CELLS; ++c) if (f->role[c] == role) return GG_ROOM_ID(c);
    return GG_NO_ROOM;
}

static void put_door(unsigned char dt[GG_CELLS][4], unsigned char c, unsigned char d,
                     unsigned char here, unsigned char there)
{
    unsigned char e = gg_cell_step(c, d);
    dt[c][d] = here;
    if (e != GG_NO_ROOM) dt[e][d ^ 1u] = there;
}

/* Reward-capable cell in `zone` without an item yet; 255 = none. */
static unsigned char free_reward_cell(uint32_t *s, const GgFloor *f, const GgLayout *l,
                                      const unsigned char zone[GG_CELLS], unsigned char want_zone,
                                      unsigned char foes_only)
{
    unsigned char c, n = 0u, k;
    for (c = 0u; c < GG_CELLS; ++c) {
        if (!f->src[c] || f->item[c] != GG_IT_NONE) continue;
        if (c == l->start || c == l->boss || c == l->exit || person_room(f, GG_ROOM_ID(c))) continue;
        if (want_zone != 0xFFu && zone[c] != want_zone) continue;
        if (foes_only && !(gg_catalog[f->src[c] - 1u].kind & GG_K_FOES)) continue;
        ++n;
    }
    if (!n) return GG_NO_ROOM;
    k = below(s, n);
    for (c = 0u; c < GG_CELLS; ++c) {
        if (!f->src[c] || f->item[c] != GG_IT_NONE) continue;
        if (c == l->start || c == l->boss || c == l->exit || person_room(f, GG_ROOM_ID(c))) continue;
        if (want_zone != 0xFFu && zone[c] != want_zone) continue;
        if (foes_only && !(gg_catalog[f->src[c] - 1u].kind & GG_K_FOES)) continue;
        if (k-- == 0u) return c;
    }
    return GG_NO_ROOM;
}

/* A leaf cell (one port) for treasure; falls back to any free cell. */
static unsigned char treasure_cell(uint32_t *s, const GgFloor *f, const GgLayout *l)
{
    unsigned char c, n = 0u, k;
    for (c = 0u; c < GG_CELLS; ++c) {
        unsigned char p = l->ports[c];
        if (!f->src[c] || f->item[c] != GG_IT_NONE || c == l->start || c == l->boss || c == l->exit ||
            person_room(f, GG_ROOM_ID(c))) continue;
        if (p && !(p & (unsigned char)(p - 1u))) ++n;
    }
    if (!n) return free_reward_cell(s, f, l, 0, 0xFFu, 0u);
    k = below(s, n);
    for (c = 0u; c < GG_CELLS; ++c) {
        unsigned char p = l->ports[c];
        if (!f->src[c] || f->item[c] != GG_IT_NONE || c == l->start || c == l->boss || c == l->exit ||
            person_room(f, GG_ROOM_ID(c))) continue;
        if (p && !(p & (unsigned char)(p - 1u)) && k-- == 0u) return c;
    }
    return GG_NO_ROOM;
}

static unsigned char gx_useful(const GgInv *v, unsigned char extra, unsigned char g);

unsigned char gg_item_useful(const GgInv *v, unsigned char extra, unsigned char item)
{
    switch (item) {
    case GG_IT_BOMBS: return (unsigned char)(v->bombs < v->max_bombs);
    case 0x01u: return (unsigned char)(v->sword < 1u);        /* wood sword */
    case GG_IT_WSWORD: return (unsigned char)(v->sword < 2u);
    case 0x03u: return (unsigned char)(v->sword < 3u);         /* magical sword */
    case GG_IT_RECORDER: return (unsigned char)!v->recorder;
    case GG_IT_BCANDLE: return (unsigned char)(v->candle < 1u);
    case GG_IT_RCANDLE: return (unsigned char)(v->candle < 2u);
    case GG_IT_ARROWS: return (unsigned char)(v->bow && v->arrow < 1u);
    case GG_IT_SARROWS: return (unsigned char)(v->bow && v->arrow < 2u);   /* light = 3 */
    case GG_IT_BOW: return (unsigned char)!v->bow;
    case GG_IT_MKEY: return (unsigned char)!v->mkey;
    case 0x0Cu: case 0x15u: return 0u;                         /* raft, letter */
    case GG_IT_LADDER: return (unsigned char)!v->ladder;
    case GG_IT_WAND: return (unsigned char)!v->wand;
    case GG_IT_BOOK: return (unsigned char)!v->book;
    case GG_IT_BRING: return (unsigned char)(v->ring < 1u);    /* red 2, purple 3 */
    case GG_IT_RRING: return (unsigned char)(v->ring < 2u);
    case GG_IT_COMPASS: return (unsigned char)!(extra & GG_X_GCOMPASS);
    case GG_IT_MAP: return (unsigned char)!(extra & GG_X_GMAP);
    case GG_IT_HEART: return (unsigned char)(v->heart_max < 16u);
    case GG_IT_MSHIELD: return (unsigned char)!v->shield;       /* gold 2 */
    case GG_IT_BOOMERANG: return (unsigned char)(!v->boomerang && !v->mboomerang);
    case GG_IT_MBOOMERANG: return (unsigned char)!v->mboomerang;
    case GG_IT_POTION: return (unsigned char)(v->potion == 0u); /* blue: none owned */
    case 0x20u: return (unsigned char)(v->potion < 2u);         /* red potion */
    default: {
        const unsigned char g = gia_of_item(item);   /* T-447 Gauntlet items */
        return g != 0xFFu ? gx_useful(v, extra, g) : 1u;
    }
    }
}

unsigned char gg_floor_room_item(const GgFloor *f, const unsigned char *image, unsigned char room)
{
    const unsigned char it = (unsigned char)(image[512u + room] & 0x1Fu);
    unsigned char k;
    if (it != GG_IT_GX) return it;
    for (k = 0u; k < f->gx_count; ++k) if (f->gx_room[k] == room) return f->gx_item[k];
    return GG_IT_NONE;
}

/* T-447: is Gauntlet item art index `g` (gg_item_art.h) a useful treasure
 * for this inventory? Same rules as gauntlet_runtime.c useful_for/next_tier:
 * Remix-only items need a Remix file; tiers only follow their predecessor. */
static unsigned char gx_useful(const GgInv *v, unsigned char extra, unsigned char g)
{
    switch (g) {
    case GIA_GLASS: return (unsigned char)(v->remix && !(extra & GG_X_GLASS));
    case GIA_BOOTS: return (unsigned char)(v->remix && !(extra & GG_X_BOOTS));
    case GIA_SPIN: return (unsigned char)(v->remix && !(extra & GG_X_SPIN));
    case GIA_DRING: return (unsigned char)!(extra & GG_X_DRING);
    case GIA_DYNAMITE: return (unsigned char)(v->remix && !(extra & GG_X_DYNAMITE));
    case GIA_BAG_QUIVER: return (unsigned char)(v->remix && !(extra & GG_X_BAG_QUIVER));
    case GIA_LIGHT_ARROW: return (unsigned char)(v->remix && v->bow && v->arrow == 2u);
    case GIA_GMAP: return (unsigned char)!(extra & GG_X_GMAP);
    case GIA_GCOMPASS: return (unsigned char)!(extra & GG_X_GCOMPASS);
    case GIA_GSHIELD: return (unsigned char)(v->remix && v->shield == 1u);
    case GIA_PURPLE: return (unsigned char)(v->remix && v->ring == 2u);
    default: return 0u;
    }
}

/* Small stand-in when every big item is owned or capped (never rupees). */
static unsigned char small_treasure(const GgInv *inv)
{
    return inv->potion == 0u ? GG_IT_POTION : GG_IT_BOMBS;
}

static unsigned char want_treasure_x(uint32_t *s, const GgInv *inv, unsigned char extra,
                                     gg_mask_t *taken, unsigned char *hearts, unsigned char allow_heart)
{
    /* Any treasure on any floor, uniform from the seed (user 2026-11-05:
     * "any item anywhere"); owned or capped entries are skipped. Upgrade
     * lines are strict: a second tier appears only once the first is
     * owned at floor entry. Plain arrows are never a treasure (user
     * 2026-11-05): the bow pickup carries wooden arrows. */
    static const unsigned char pool[] = {
        GG_IT_BOOMERANG, GG_IT_BOW, GG_IT_BCANDLE, GG_IT_LADDER,
        GG_IT_BRING, GG_IT_WSWORD, GG_IT_HEART, GG_IT_MSHIELD, GG_IT_WAND,
        GG_IT_MBOOMERANG, GG_IT_BOOK, GG_IT_RCANDLE, GG_IT_RRING, GG_IT_MKEY,
        GG_IT_SARROWS, GG_IT_RECORDER
    };
    unsigned char cand[sizeof pool + GIA_COUNT], n = 0u, i;
    for (i = 0u; i < sizeof pool; ++i) {
        const unsigned char it = pool[i];
        unsigned char have = (unsigned char)!gg_item_useful(inv, extra, it);
        /* Strict lines: the second tier only once the first is owned. */
        switch (it) {
        case GG_IT_MBOOMERANG: if (!inv->boomerang) have = 1u; break;
        case GG_IT_SARROWS: if (inv->arrow != 1u) have = 1u; break;
        case GG_IT_RCANDLE: if (inv->candle != 1u) have = 1u; break;
        case GG_IT_RRING: if (inv->ring != 1u) have = 1u; break;
        case GG_IT_HEART: if (!*hearts || !allow_heart) have = 1u; break;   /* 16-container cap */
        default: break;
        }
        /* One of each per floor (heart containers may repeat up to the cap). */
        if (it != GG_IT_HEART && (*taken & ((gg_mask_t)1u << it))) have = 1u;
        if (!have) cand[n++] = it;
    }
    /* T-447: Gauntlet items are treasures too (their own world sprite). */
    for (i = 0u; i < GIA_COUNT; ++i)
        if (gx_useful(inv, extra, i) && !(*taken & ((gg_mask_t)1u << gia_item(i))))
            cand[n++] = gia_item(i);
    i = n ? cand[below(s, n)] : (*hearts ? GG_IT_HEART : small_treasure(inv));
    if (i == GG_IT_HEART) --*hearts;
    *taken |= (gg_mask_t)1u << i;
    return i;
}

static unsigned char want_treasure(uint32_t *s, const GgInv *inv, unsigned char extra,
                                   gg_mask_t *taken, unsigned char *hearts)
{
    return want_treasure_x(s, inv, extra, taken, hearts, 1u);
}

/* Own stream for the cellar coin: a non-linear hash of the floor's reward
 * seed (rnd is linear, so a plain xor would correlate with the item pick). */
static uint32_t coin_seed(uint32_t x)
{
    x ^= 0xC0C0A5A5u;
    x ^= x >> 16; x *= 0x85EBCA6Bu; x ^= x >> 13; x *= 0xC2B2AE35u; x ^= x >> 16;
    return x ? x : 1u;
}

/* Item cellar (user 2026-11-06): an exact 50/50 coin from its own stream,
 * heart container or a big item from the useful pool. At 16 hearts (no
 * budget left) always the big item; with no useful big item left, a heart
 * container under the cap, else a small item (never rupees). */
static unsigned char want_cellar(uint32_t *coin, uint32_t *s, const GgInv *inv, unsigned char extra,
                                 gg_mask_t *taken, unsigned char *hearts)
{
    if (below(coin, 2u) && *hearts) { --*hearts; return GG_IT_HEART; }
    return want_treasure_x(s, inv, extra, taken, hearts, 0u);
}

/* T-447: LevelBlock attr E item bits for `item` in `room`: a Gauntlet item
 * id becomes GG_IT_GX and is recorded (gg_room_item resolves it). */
static unsigned char gx_attr(GgFloor *f, unsigned char room, unsigned char item)
{
    if (gia_of_item(item) == 0xFFu) return (unsigned char)(item & 0x1Fu);
    if (f->gx_count >= GG_GX_MAX) return GG_IT_HEART;   /* unreachable: < 16 treasures */
    f->gx_room[f->gx_count] = room;
    f->gx_item[f->gx_count++] = item;
    return GG_IT_GX;
}

void gg_floor_generate(const GgRunState *run, unsigned char floor,
                       const GgInv *inv, unsigned char extra,
                       const unsigned char *info_src, GgFloor *f,
                       unsigned char *image, GgLayout *l)
{
    /* Heart containers this floor may still hold (user 2026-11-06: none at
     * 16; a container picked up mid-floor counts against the same budget). */
    unsigned char hearts = (unsigned char)(inv->heart_max < 16u ? 16u - inv->heart_max : 0u);
    unsigned char boss_item = GG_IT_HEART;
    uint32_t coin = 0u;   /* item-cellar heart coin: its own stream */
    unsigned char dt[GG_CELLS][4];
    unsigned char zone[GG_CELLS];
    unsigned char used[64];
    unsigned char region[GG_CELLS];
    uint32_t s = 0u, rs = 0u;
    unsigned char rooms = 9u, c, d, i, theme;
    unsigned char stair_budget;
    gg_mask_t taken = 0u;
    unsigned char cellar_room[10], cellar_item[10], ncell = 0u;
    unsigned short k;

    theme = run->themes[floor];
    if (theme < 1u || theme > 9u) theme = (unsigned char)(floor + 1u);
    (void)gg_floor_room_count(&run->identity, floor, &rooms);
    (void)gg_stream_seed(&run->identity, floor, GG_STREAM_LAYOUT, &s);
    (void)gg_stream_seed(&run->identity, floor, GG_STREAM_REWARDS, &rs);
    gg_layout_generate(s, rooms, (unsigned char)(theme == 9u), l);

    for (i = 0u; i < sizeof used; ++i) used[i] = 0u;
    stair_budget = (unsigned char)(1u + floor / 2u);
    if (stair_budget > 5u) stair_budget = 5u;
    for (c = 0u; c < GG_CELLS; ++c) {
        f->src[c] = 0u; f->item[c] = GG_IT_NONE; region[c] = 0u; f->role[c] = GG_ROLE_NONE;
        for (d = 0u; d < 4u; ++d) dt[c][d] = DT_WALL;
    }
    if (floor >= GG_MULTI_FLOOR && stair_budget < 5u) ++stair_budget;   /* room for 1-3 item cellars */
    f->floor = floor;
    f->theme = theme;
    f->theme_quest = gg_floor_theme_quest(&run->identity, floor);
    f->start = GG_ROOM_ID(l->start);
    f->boss = GG_ROOM_ID(l->boss);
    f->exit = GG_ROOM_ID(l->exit);
    f->shop = GG_NO_ROOM;
    f->gamble = GG_NO_ROOM;
    f->island = GG_NO_ROOM;
    f->room_count = l->count;

    /* Mini-boss: a dead-end room from floor 2 on (about 60%). */
    f->miniboss = GG_NO_ROOM;
    f->hard_room = GG_NO_ROOM;
    if (floor >= 1u && theme != 9u && below(&rs, 100u) < 60u) {
        unsigned char cand[GG_CELLS], nc = special_cells(l, f, 2u, 1u, 0u, cand);
        if (nc) f->role[cand[below(&rs, nc)]] = GG_ROLE_MINIBOSS;
    }
    /* Floors 4+: 1-2 mini-bosses in all (own stream copy). */
    if (floor >= GG_MULTI_FLOOR && theme != 9u) {
        uint32_t ms = rs ^ 0x3D17A9C1u;
        const unsigned char want = (unsigned char)(1u + below(&ms, 2u));
        const unsigned char have = (unsigned char)(first_role(f, GG_ROLE_MINIBOSS) != GG_NO_ROOM);
        if (want > have) add_special(&ms, l, f, GG_ROLE_MINIBOSS, 2u, (unsigned char)(want - have));
    }

    /* Shop (user 2026-11-05: a shop room on every floor): a dead end off
     * the tree, never start/boss/exit/mini-boss; any other room only when
     * the layout has no free dead end. Own stream copy so the reward
     * stream is not advanced. Keys never lock its path (lock pass). */
    {
        uint32_t ss = rs ^ 0x5B0F5B0Fu;
        unsigned char cand[GG_CELLS], nc = special_cells(l, f, 1u, 1u, 1u, cand);
        if (!nc) nc = special_cells(l, f, 1u, 0u, 1u, cand);
        if (nc) f->role[cand[below(&ss, nc)]] = GG_ROLE_SHOP;
        /* Floors 4+: a second shop half the time (user 2026-11-06). */
        if (floor >= GG_MULTI_FLOOR) add_special(&ss, l, f, GG_ROLE_SHOP, 1u, below(&ss, 2u));
    }

    /* Gambling room (T-436, user 2026-11-06): on gambling floors a second
     * person room holds the NES money-making game, placed by the shop's
     * rules (dead end first) on its own stream copy. */
    if (gg_floor_has_gamble(&run->identity, floor)) {
        uint32_t gs = rs ^ 0x6A3B6A3Bu;
        unsigned char cand[GG_CELLS], nc = special_cells(l, f, 1u, 1u, 1u, cand);
        if (!nc) nc = special_cells(l, f, 1u, 0u, 1u, cand);
        if (nc) f->role[cand[below(&gs, nc)]] = GG_ROLE_GAMBLE;
        if (floor >= GG_MULTI_FLOOR) add_special(&gs, l, f, GG_ROLE_GAMBLE, 1u, below(&gs, 2u));
    }
    f->shop = first_role(f, GG_ROLE_SHOP);
    f->gamble = first_role(f, GG_ROLE_GAMBLE);

    /* Water-island item room (T-442, user 2026-11-06): about one floor in
     * four, only while the party can reach the item: the magic boomerang
     * fetches it, the step ladder bridges the one-square moat, the Diamond
     * Ring pulls it ashore. A dead end first, else any free room. Own
     * stream copy: floors without an island are unchanged. */
    if (theme != 9u && (inv->mboomerang || inv->ladder || (extra & GG_X_DRING))) {
        uint32_t is = rs ^ 0x15A7D0F1u;
        if (below(&is, 4u) == 0u) {
            unsigned char cand[GG_CELLS], nc = special_cells(l, f, 1u, 1u, 1u, cand);
            if (!nc) nc = special_cells(l, f, 1u, 0u, 1u, cand);
            if (nc) f->role[cand[below(&is, nc)]] = GG_ROLE_ISLAND;
        }
    }

    /* Room choice per cell, constrained by the ports it uses. */
    for (c = 0u; c < GG_CELLS; ++c) {
        unsigned char role = ROLE_NORMAL, doors;
        if (l->depth[c] == 0xFFu) continue;
        if (c == l->exit && floor == run->armos_floor) continue;   /* crypt replaces the exit */
        if (c == l->start) role = ROLE_START;
        else if (c == l->boss) role = (floor == run->armos_floor) ? ROLE_CRYPT : ROLE_BOSS;
        else if (c == l->exit) role = ROLE_EXIT;
        else if (f->role[c] == GG_ROLE_MINIBOSS) role = ROLE_MINIBOSS;
        else if (f->role[c] == GG_ROLE_ISLAND) role = ROLE_ISLAND;
        else if (person_room(f, GG_ROOM_ID(c))) role = ROLE_SHOP;
        /* Every wall that gets a door of any type: tree ports, loop edges
         * (open/bomb/false, assigned below) and the start entrance. */
        doors = (unsigned char)(l->ports[c] | l->loops[c] | (c == l->start ? GG_PORT(2) : 0u));
        if (role == ROLE_CRYPT)   /* the exit doorway becomes plain wall (no exit room) */
            doors = (unsigned char)(doors & ~GG_PORT(l->parent_dir[l->exit] ^ 1u));
        /* The start room's south doorway is the entrance shutter (not a
         * layout port): it must share the region of the used doorways. */
        k = pick_room(&s, role, theme,
                      (unsigned char)(l->ports[c] | (role == ROLE_START ? GG_PORT(2) : 0u)), doors,
                      used, inv, floor, &stair_budget);
        if (k == 0xFFFFu && role == ROLE_CRYPT)
            k = pick_room(&s, ROLE_CRYPT_ANY, theme, l->ports[c], doors, used, inv, floor, &stair_budget);
        if (k == 0xFFFFu && (role == ROLE_MINIBOSS || role == ROLE_ISLAND)) f->role[c] = GG_ROLE_NONE;
        if (k == 0xFFFFu) k = pick_room(&s, ROLE_NORMAL, theme, l->ports[c], doors, used, inv, floor, &stair_budget);
        if (k == 0xFFFFu) {
            /* Catalog row 0 (Q1L1, fully connected), else the first row
             * whose stairs touch none of this cell's doors. */
            for (k = 0u; k < gg_catalog_count && (gg_catalog[k].stair_doors & doors); ++k) {}
            if (k >= gg_catalog_count) k = 0u;
        }
        used[k >> 3] |= (unsigned char)(1u << (k & 7u));
        if ((gg_catalog[k].kind & GG_K_STAIRS) && stair_budget) --stair_budget;
        f->src[c] = (unsigned short)(k + 1u);
        region[c] = ports_region(&gg_catalog[k], l->ports[c]);
        if (region[c] == 3u) region[c] = 0u;
        for (d = 0u; d < 4u; ++d) if (l->ports[c] & GG_PORT(d)) dt[c][d] = DT_OPEN;
    }
    f->boss_kind = floor == run->armos_floor ? GG_BOSS_ARMOS :
                   boss_kind(src_monster(&gg_catalog[f->src[l->boss] - 1u]));
    /* Boss-required items are never also a treasure on this floor. */
    taken |= ((gg_mask_t)1u << GG_IT_RECORDER) * (f->boss_kind == GG_BOSS_DIGDOGGER && !inv->recorder);
    taken |= ((gg_mask_t)1u << GG_IT_BOW) * (f->boss_kind == GG_BOSS_GOHMA);
    /* The boss room's heart container comes first; at the cap the room
     * holds a big item instead (never rupees). */
    if (f->boss_kind != GG_BOSS_ARMOS && theme != 9u) {
        if (hearts) --hearts;
        else boss_item = want_treasure(&rs, inv, extra, &taken, &hearts);
    }
    /* The mini-bosses' clear gifts are reserved now so keys never take
     * them, then the island's big item (T-442): never owned or superseded
     * (want_treasure), another treasure or a heart container otherwise. */
    for (c = 0u; c < GG_CELLS; ++c)
        if (f->role[c] == GG_ROLE_MINIBOSS) f->item[c] = want_treasure(&rs, inv, extra, &taken, &hearts);
    for (c = 0u; c < GG_CELLS; ++c)
        if (f->role[c] == GG_ROLE_ISLAND) f->item[c] = want_treasure(&rs, inv, extra, &taken, &hearts);
    f->miniboss = first_role(f, GG_ROLE_MINIBOSS);
    f->island = first_role(f, GG_ROLE_ISLAND);

    /* Fixed doors: start south shutter never opens (no secret trigger),
     * boss entrance/exit shutters open on the boss's clear. */
    dt[l->start][2] = DT_SHUTTER;
    /* Bosses that need a found weapon keep an open entrance: the party may
     * retreat to fetch it; a closing shutter could trap them inside. */
    if (f->boss_kind == GG_BOSS_NORMAL || f->boss_kind == GG_BOSS_GANON)
        dt[l->boss][l->parent_dir[l->boss]] = DT_SHUTTER;
    if (f->boss_kind == GG_BOSS_ARMOS) {
        dt[l->boss][l->parent_dir[l->exit] ^ 1u] = DT_WALL;   /* no exit room */
        f->exit = GG_NO_ROOM;
    } else {
        put_door(dt, l->boss, (unsigned char)(l->parent_dir[l->exit] ^ 1u), DT_SHUTTER, DT_OPEN);
    }

    /* Loop edges: open, bomb wall or false wall (never the only route). */
    for (c = 0u; c < GG_CELLS; ++c)
        for (d = 0u; d < 4u; ++d) {
            unsigned char e, t, r;
            if (!(l->loops[c] & GG_PORT(d))) continue;
            e = gg_cell_step(c, d);
            if (e < c) continue;
            r = below(&s, 10u);
            t = r < 4u ? DT_OPEN : r < 7u ? DT_BOMB : DT_FALSE;
            put_door(dt, c, d, t, t);
        }

    /* Shutters on tree edges out of combat rooms (clearing opens them). */
    for (c = 0u; c < GG_CELLS; ++c) {
        unsigned char p;
        if (l->depth[c] == 0xFFu || c == l->start || c == l->boss || c == l->exit) continue;
        if (person_room(f, GG_ROOM_ID(c))) continue;   /* person doors never shutter */
        d = l->parent_dir[c];
        p = gg_cell_step(c, d);
        /* The island room has no foes (T-442): a shutter there never opens. */
        if (p == l->start || person_room(f, GG_ROOM_ID(p)) || f->role[p] == GG_ROLE_ISLAND ||
            !(gg_catalog[f->src[p] - 1u].kind & GG_K_FOES)) continue;
        if (below(&s, 100u) < 30u) put_door(dt, p, (unsigned char)(d ^ 1u), DT_SHUTTER, DT_OPEN);
    }

    /* Key locks on tree edges, then keys in each lock's parent zone. */
    {
        unsigned char want = (unsigned char)(1u + floor / 2u), made = 0u, tries;
        if (want > 5u) want = 5u;
        for (tries = 0u; made < want && tries < 64u; ++tries) {
            unsigned char p;
            c = below(&s, GG_CELLS);
            if (l->depth[c] == 0xFFu || l->depth[c] < 2u || c == l->boss || c == l->exit) continue;
            if (on_person_path(l, f, c))
                continue;   /* shops and gambling reachable without keys */
            d = l->parent_dir[c];
            p = gg_cell_step(c, d);
            if (person_room(f, GG_ROOM_ID(p))) continue;   /* no lock on a person door */
            if (dt[c][d] != DT_OPEN || dt[p][d ^ 1u] != DT_OPEN) continue;
            put_door(dt, c, d, DT_KEY, DT_KEY);
            ++made;
        }
        compute_zones(l, (const unsigned char (*)[4])dt, zone);
        for (c = 0u; c < GG_CELLS; ++c) {
            unsigned char p, kc;
            if (l->depth[c] == 0xFFu || c == l->start) continue;
            d = l->parent_dir[c];
            if (dt[c][d] != DT_KEY) continue;
            p = gg_cell_step(c, d);
            kc = free_reward_cell(&rs, f, l, zone, zone[p], 0u);
            if (kc == GG_NO_ROOM) { put_door(dt, c, d, DT_OPEN, DT_OPEN); continue; }
            f->item[kc] = GG_IT_KEY;
        }
        compute_zones(l, (const unsigned char (*)[4])dt, zone);
    }

    /* Boss requirements, placed anywhere before the boss when missing;
     * never duplicated as a treasure on the same floor. */
    if (f->boss_kind == GG_BOSS_DIGDOGGER && !inv->recorder) {
        c = free_reward_cell(&rs, f, l, zone, 0xFFu, 0u);
        if (c != GG_NO_ROOM) f->item[c] = GG_IT_RECORDER;
    }
    if (f->boss_kind == GG_BOSS_GOHMA) {
        /* A bow only: its pickup also grants wooden arrows (Gauntlet). */
        if (!inv->bow || !inv->arrow) { c = free_reward_cell(&rs, f, l, zone, 0xFFu, 0u); if (c != GG_NO_ROOM) f->item[c] = GG_IT_BOW; }
        for (i = 0u; i < 3u; ++i) {   /* arrows cost rupees */
            c = free_reward_cell(&rs, f, l, zone, 0xFFu, 1u);
            if (c != GG_NO_ROOM) f->item[c] = GG_IT_RUPEE5;
        }
    }
    if (f->boss_kind == GG_BOSS_DODONGO) {
        unsigned char p = gg_cell_step(l->boss, l->parent_dir[l->boss]);
        if (p != l->start && f->item[p] == GG_IT_NONE) f->item[p] = GG_IT_BOMBS;
        for (i = 0u; i < 2u; ++i) {
            c = free_reward_cell(&rs, f, l, zone, 0xFFu, 1u);
            if (c != GG_NO_ROOM) f->item[c] = GG_IT_BOMBS;
        }
    }

    /* Stairs: pair stair rooms that share an emerge square into passages,
     * the rest lead to item cellars holding a treasure. */
    {
        unsigned char stair[8], ns = 0u, paired[8], nitem = 0u, want_items = 0u;
        if (floor >= GG_MULTI_FLOOR) {   /* floors 4+: 1-3 item cellars (own stream copy) */
            uint32_t cs = rs ^ 0x2C3E11A5u;
            want_items = (unsigned char)(1u + below(&cs, 3u));
        }
        for (c = 0u; c < GG_CELLS && ns < 8u; ++c)
            if (f->src[c] && c != l->boss && (gg_catalog[f->src[c] - 1u].kind & GG_K_STAIRS)) { paired[ns] = 0u; stair[ns++] = c; }
        for (i = 0u; i < ns && ncell < 10u; ++i) {
            unsigned char j, partner = 0xFFu;
            const GgSrcRoom *ri = &gg_catalog[f->src[stair[i]] - 1u];
            if (paired[i]) continue;
            for (j = (unsigned char)(i + 1u); j < ns; ++j)
                if (!paired[j] && gg_catalog[f->src[stair[j]] - 1u].emerge == ri->emerge) { partner = j; break; }
            paired[i] = 1u;
            cellar_room[ncell] = stair[i];
            if (partner != 0xFFu && nitem >= want_items && below(&s, 100u) < 70u) {
                paired[partner] = 1u;
                cellar_item[ncell] = stair[partner];   /* passage: B endpoint cell */
            } else {
                cellar_item[ncell] = 0xFFu;             /* item cellar */
                ++nitem;
            }
            ++ncell;
        }
    }

    /* Treasures (item cellars first), map and compass, then a supply for
     * every other combat room. */
    {
        /* Treasure sources vary (user 2026-11-05): mini-boss gift (already
         * placed), at most one crowded room per floor whose clear drops it,
         * basements (always a treasure), then dead ends. */
        unsigned char want = (unsigned char)(1u + (floor >= 2u) + (floor >= 5u)), n;
        for (c = 0u; c < GG_CELLS; ++c)   /* mini-boss gifts and the island count */
            if ((f->role[c] == GG_ROLE_MINIBOSS || f->role[c] == GG_ROLE_ISLAND) && want) --want;
        if (want && below(&rs, 100u) < 55u) {
            unsigned char best = GG_NO_ROOM, bestc = 0u;
            for (c = 0u; c < GG_CELLS; ++c) {
                const GgSrcRoom *r;
                unsigned char cnt;
                if (!f->src[c] || f->item[c] != GG_IT_NONE || c == l->start || c == l->boss || c == l->exit) continue;
                if (person_room(f, GG_ROOM_ID(c))) continue;
                r = &gg_catalog[f->src[c] - 1u];
                if (!(r->kind & GG_K_FOES) || (r->kind & GG_K_STAIRS)) continue;
                cnt = (unsigned char)(r->attr[2] >> 6);   /* LevelInfo_FoeCounts index: 3,5,6,8 */
                if (cnt >= 2u && (best == GG_NO_ROOM || cnt > bestc || (cnt == bestc && below(&rs, 2u)))) {
                    best = c; bestc = cnt;
                }
            }
            if (best != GG_NO_ROOM) {
                f->item[best] = want_treasure(&rs, inv, extra, &taken, &hearts);
                f->hard_room = GG_ROOM_ID(best);
                --want;
            }
        }
        /* Every item cellar holds a big item (user 2026-11-06: never
         * rupees or bombs down stairs); it counts toward the budget. */
        for (n = 0u; n < ncell; ++n) {
            if (cellar_item[n] != 0xFFu) continue;
            if (!coin) { (void)gg_stream_seed(&run->identity, floor, GG_STREAM_REWARDS, &coin); coin = coin_seed(coin); }
            cellar_item[n] = (unsigned char)(0x80u | want_cellar(&coin, &rs, inv, extra, &taken, &hearts));
            if (want) --want;
        }
        for (i = 0u; i < want; ++i) {
            c = treasure_cell(&rs, f, l);
            if (c != GG_NO_ROOM) f->item[c] = want_treasure(&rs, inv, extra, &taken, &hearts);
        }
    }
    /* Map and compass; with the golden one owned, a big item instead. */
    c = free_reward_cell(&rs, f, l, zone, 0xFFu, 1u);
    if (c != GG_NO_ROOM)
        f->item[c] = gg_item_useful(inv, extra, GG_IT_MAP) ? GG_IT_MAP : want_treasure(&rs, inv, extra, &taken, &hearts);
    c = free_reward_cell(&rs, f, l, zone, 0xFFu, 1u);
    if (c != GG_NO_ROOM)
        f->item[c] = gg_item_useful(inv, extra, GG_IT_COMPASS) ? GG_IT_COMPASS : want_treasure(&rs, inv, extra, &taken, &hearts);
    for (c = 0u; c < GG_CELLS; ++c) {
        unsigned char r;
        if (!f->src[c] || f->item[c] != GG_IT_NONE || c == l->start || c == l->boss || c == l->exit) continue;
        if (!(gg_catalog[f->src[c] - 1u].kind & GG_K_FOES)) continue;
        r = below(&rs, 100u);
        f->item[c] = r < 45u ? GG_IT_RUPEE5 : r < 72u ? GG_IT_BOMBS : r < 84u ? GG_IT_RUPEE :
                     r < 94u ? GG_IT_KEY : GG_IT_POTION;
        if (f->item[c] == GG_IT_POTION && !gg_item_useful(inv, extra, GG_IT_POTION)) f->item[c] = GG_IT_RUPEE5;
        if (f->item[c] == GG_IT_BOMBS && inv->bombs >= inv->max_bombs && inv->max_bombs) f->item[c] = GG_IT_RUPEE5;
    }

    /* Emit LevelBlockAttrs A..F. */
    f->gx_count = 0u;
    for (k = 0u; k < GG_BLOCK_BYTES; ++k) image[k] = 0u;
    for (k = 0u; k < 128u; ++k) {
        image[k] = (unsigned char)((DT_WALL << 5) | (DT_WALL << 2));
        image[128u + k] = (unsigned char)((DT_WALL << 5) | (DT_WALL << 2));
        image[512u + k] = GG_IT_NONE;
    }
    for (c = 0u; c < GG_CELLS; ++c) {
        const GgSrcRoom *r;
        unsigned char room, a, b, cc, dd, e, ff, pos, trig;
        if (!f->src[c]) continue;
        r = &gg_catalog[f->src[c] - 1u];
        room = GG_ROOM_ID(c);
        a = (unsigned char)((dt[c][3] << 5) | (dt[c][2] << 2) | (r->attr[0] & 3u));
        b = (unsigned char)((dt[c][1] << 5) | (dt[c][0] << 2) | (r->attr[1] & 3u));
        cc = r->attr[2];
        dd = r->attr[3];
        e = r->attr[4];
        ff = r->attr[5];
        if (c == l->exit || (c == l->boss && theme == 9u)) {
            /* Source exit/finale rooms keep their own item and trigger. */
            pos = item_pos(r, region[c]);
            if (pos == 0xFFu) pos = 0u;
            ff = (unsigned char)((ff & 0xC8u) | (pos << 4) | (ff & 7u));
        } else if (c == l->boss && f->boss_kind == GG_BOSS_ARMOS) {
            /* Crypt entrance: quiet room, the stairs lead to Gold Armos. */
            cc = 0u; dd = (unsigned char)(dd & 0x7Fu);
            e = (unsigned char)((e & 0x80u) | GG_IT_NONE);
            ff = (unsigned char)(ff & 0xC8u);
        } else if (c == l->boss) {
            /* Heart container appears and shutters open when the boss falls. */
            pos = item_pos(r, region[c]);
            if (pos == 0xFFu) pos = 0u;
            e = (unsigned char)((e & 0xE0u) | gx_attr(f, room, boss_item));
            ff = (unsigned char)((ff & 0xC8u) | (pos << 4) | 7u);
        } else if (f->role[c] == GG_ROLE_ISLAND) {
            /* Water-island item room (T-442): no foes, the big item at
             * position 0 ($89, island square (6,3)) from entry: trigger 0
             * keeps ObjState[$13] active (Z_05 CreateRoomObjects). */
            cc = 0u; dd = (unsigned char)(dd & 0x7Fu);
            e = (unsigned char)((e & 0xE0u) | gx_attr(f, room, f->item[c]));
            ff = (unsigned char)(ff & 0xC8u);
        } else if (person_room(f, room)) {
            /* Shop / gambling: the old man (cave person at init, fire pair
             * from SetUpCommonCaveObjects), no foes, no item, no trigger. */
            pos = item_pos(r, region[c]);
            if (pos == 0xFFu) pos = 0u;
            cc = (unsigned char)(GG_SHOP_PERSON & 0x3Fu);
            dd = (unsigned char)(dd | 0x80u);   /* monster bit 6 */
            e = (unsigned char)((e & 0xE0u) | GG_IT_NONE);
            ff = (unsigned char)((ff & 0xC8u) | (pos << 4));
        } else {
            if (c == l->start) {
                cc = 0u; dd = (unsigned char)(dd & 0x7Fu);   /* no foes at entry */
            }
            pos = item_pos(r, region[c]);
            if (pos == 0xFFu) pos = 0u;
            trig = (r->kind & GG_K_FOES) && c != l->start ? 7u : 0u;
            if ((r->kind & GG_K_STAIRS) && (r->stairs & 3u) == 2u) {
                /* Push-block stairs: the block is the secret; no foes. */
                trig = 5u; cc = 0u; dd = (unsigned char)(dd & 0x7Fu);
            }
            if (f->item[c] == GG_IT_NONE && trig == 7u) trig = 1u; /* shutters still open */
            e = (unsigned char)((e & 0xE0u) | gx_attr(f, room, f->item[c]));
            ff = (unsigned char)((ff & 0xC8u) | (pos << 4) | trig);
        }
        image[room] = a;
        image[128u + room] = b;
        image[256u + room] = cc;
        image[384u + room] = dd;
        image[512u + room] = e;
        image[640u + room] = ff;
    }

    /* LevelInfo: theme base, then the generated floor's fields. */
    {
        unsigned char *info = image + GG_BLOCK_BYTES;
        static const unsigned char pos[4] = { GG_ITEM_POS_0, GG_ITEM_POS_1, GG_ITEM_POS_2, GG_ITEM_POS_3 };
        unsigned char tr, col, j = 0u;
        for (k = 0u; k < GG_INFO_BYTES; ++k) info[k] = info_src ? info_src[k] : 0u;
        for (i = 0u; i < 4u; ++i) info[0x29u + i] = pos[i];
        info[0x2Du] = 4u;       /* SubmenuMapRotation: grid cols 0..7 at sheet cols 4..11 */
        info[0x2Eu] = 0xA0u;    /* StatusBarMapXOffset: HUD cols 22..29 */
        info[0x2Fu] = f->start;
        info[0x30u] = f->exit == GG_NO_ROOM ? f->boss : f->exit;
        info[0x33u] = (unsigned char)(floor + 1u);   /* LEVEL-n shows the floor */
        for (i = 0u; i < 10u; ++i) info[0x34u + i] = 0xFFu;
        /* Cellars live in grid columns 8..15: off the floor map and the
         * HUD/pause masks. Attributes A/B = endpoint rooms, C = emerge. */
        for (i = 0u; i < ncell; ++i) {
            const unsigned char room = (unsigned char)((i & 7u) * 16u + 8u + (i >> 3));
            const unsigned char a_room = GG_ROOM_ID(cellar_room[i]);
            const unsigned char passage = (unsigned char)!(cellar_item[i] & 0x80u);
            const unsigned char b_room = passage ? GG_ROOM_ID(cellar_item[i]) : a_room;
            const unsigned char want_kind = passage ? 2u : 1u;
            unsigned char q;
            const GgSrcCellar *sc = &gg_cellars[0];
            for (q = 0u; q < gg_cellar_count; ++q) if (gg_cellars[q].kind == want_kind) { sc = &gg_cellars[q]; break; }
            image[room] = a_room;
            image[128u + room] = b_room;
            image[256u + room] = gg_catalog[f->src[cellar_room[i]] - 1u].emerge;
            image[384u + room] = sc->attr[3];
            image[512u + room] = passage ? (unsigned char)((sc->attr[4] & 0xE0u) | GG_IT_NONE)
                                         : (unsigned char)((sc->attr[4] & 0xE0u) |
                                                           gx_attr(f, room, (unsigned char)(cellar_item[i] & 0x7Fu)));
            /* Item position index 0 = $89, the spot every source item
             * cellar uses (its own LevelInfo slot differs per level). */
            image[640u + room] = (unsigned char)(sc->attr[5] & 0xCFu);
            info[0x34u + i] = room;
        }
        info[0x3Eu] = f->boss;
        for (i = 0u; i < 16u; ++i) info[0x3Fu + i] = 0u;
        for (c = 0u; c < GG_CELLS; ++c)
            if (f->src[c]) info[0x3Fu + (unsigned char)(((c & 7u) + 4u) & 15u)] |= (unsigned char)(0x80u >> (c >> 3));
        /* StatusBarMapTransferBuf: 4 rows x 8 tiles, two rooms per tile. */
        for (tr = 0u; tr < 4u; ++tr) {
            unsigned short addr = (unsigned short)(0x2060u + tr * 32u + 22u);
            info[0x4Fu + j++] = (unsigned char)(addr >> 8);
            info[0x4Fu + j++] = (unsigned char)addr;
            info[0x4Fu + j++] = 8u;
            for (col = 0u; col < 8u; ++col) {
                unsigned char up = f->src[(unsigned char)(tr * 16u + col)] != 0u;
                unsigned char lo = f->src[(unsigned char)(tr * 16u + 8u + col)] != 0u;
                info[0x4Fu + j++] = up ? (lo ? 0xFFu : 0x67u) : (lo ? 0xFBu : 0x24u);
            }
        }
        info[0x4Fu + j] = 0xFFu;
    }
}
