/* NES source: NONE (authorized console-generated Gauntlet topology).
 * Drained C: NONE (does not replace room/door/combat owners).
 * Coverage: NONE (new mode).
 * Stance: GREENFIELD. Replaces the 16-room 4x4 prototype with the 8x8
 * floor graph the room-id/map owners support (T-265 Task3).
 */
#include "gauntlet_layout.h"

static uint32_t rnd(uint32_t *s)
{
    /* xorshift32; a zero seed is remapped so the stream never sticks. */
    uint32_t x = *s ? *s : 0x6D2B79F5u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}
static unsigned char below(uint32_t *s, unsigned char n)
{
    return (unsigned char)((rnd(s) >> 8) % n);
}

unsigned char gg_cell_step(unsigned char cell, unsigned char dir)
{
    if (cell >= GG_CELLS) return GG_NO_ROOM;
    switch (dir) {
    case 0: return (cell & 7u) < 7u ? (unsigned char)(cell + 1u) : GG_NO_ROOM;
    case 1: return (cell & 7u) ? (unsigned char)(cell - 1u) : GG_NO_ROOM;
    case 2: return cell < 56u ? (unsigned char)(cell + 8u) : GG_NO_ROOM;
    default: return cell >= 8u ? (unsigned char)(cell - 8u) : GG_NO_ROOM;
    }
}

static void link_cells(GgLayout *l, unsigned char a, unsigned char dir)
{
    unsigned char b = gg_cell_step(a, dir);
    l->ports[a] |= GG_PORT(dir);
    l->ports[b] |= GG_PORT(dir ^ 1u);
}

static unsigned char try_generate(uint32_t *s, unsigned char rooms,
                                  unsigned char exit_north, GgLayout *l)
{
    unsigned char order[GG_CELLS];
    unsigned char n = 0u, i, tries;
    unsigned char boss = GG_NO_ROOM, best = 0u;
    for (i = 0u; i < GG_CELLS; ++i) {
        l->ports[i] = 0u; l->loops[i] = 0u;
        l->depth[i] = 0xFFu; l->parent_dir[i] = 0xFFu;
    }
    l->start = (unsigned char)(56u + 2u + below(s, 4u));
    l->depth[l->start] = 0u;
    order[n++] = l->start;
    /* Grow rooms-1 cells (exit leaf added after). Bias toward recently
     * added cells for long winding routes, sometimes any cell for branches. */
    for (tries = 0u; n < (unsigned char)(rooms - 1u) && tries < 250u; ++tries) {
        unsigned char from, dir, to;
        if (below(s, 100u) < 55u) from = order[n - 1u - below(s, n < 4u ? n : 4u)];
        else from = order[below(s, n)];
        dir = below(s, 4u);
        if (dir == 2u && below(s, 100u) < 70u) dir = 3u;   /* prefer north */
        to = gg_cell_step(from, dir);
        if (to == GG_NO_ROOM || l->depth[to] != 0xFFu) continue;
        if (from == l->start && dir == 2u) continue;
        link_cells(l, from, dir);
        l->depth[to] = (unsigned char)(l->depth[from] + 1u);
        l->parent_dir[to] = (unsigned char)(dir ^ 1u);
        order[n++] = to;
    }
    if (n < (unsigned char)(rooms - 1u)) return 0u;
    /* Boss: deepest leaf (not start) with a free exit neighbour. */
    for (i = 1u; i < n; ++i) {
        unsigned char c = order[i], d;
        if (l->ports[c] != GG_PORT(l->parent_dir[c])) continue;
        if (boss != GG_NO_ROOM && l->depth[c] <= best) continue;
        for (d = 0u; d < 4u; ++d) {
            unsigned char e;
            if (exit_north && d != 3u) continue;
            e = gg_cell_step(c, d);
            if (e == GG_NO_ROOM || l->depth[e] != 0xFFu) continue;
            best = l->depth[c]; boss = c;
            break;
        }
    }
    if (boss == GG_NO_ROOM || best < 2u) return 0u;
    l->boss = boss;
    {
        unsigned char d;
        for (d = 0u; d < 4u; ++d) {
            unsigned char e;
            if (exit_north && d != 3u) continue;
            e = gg_cell_step(boss, d);
            if (e != GG_NO_ROOM && l->depth[e] == 0xFFu) break;
        }
        l->exit = gg_cell_step(boss, d);
        link_cells(l, boss, d);
        l->depth[l->exit] = (unsigned char)(best + 1u);
        l->parent_dir[l->exit] = (unsigned char)(d ^ 1u);
    }
    l->count = (unsigned char)(n + 1u);
    /* Loops: link adjacent grown cells, never start/boss/exit. */
    {
        unsigned char want = (unsigned char)(rooms / 6u), made = 0u;
        for (tries = 0u; made < want && tries < 120u; ++tries) {
            unsigned char c = order[1u + below(s, (unsigned char)(n - 1u))];
            unsigned char d = below(s, 4u), e = gg_cell_step(c, d);
            if (e == GG_NO_ROOM || l->depth[e] == 0xFFu) continue;
            if (c == boss || e == boss || e == l->start || e == l->exit) continue;
            if (l->ports[c] & GG_PORT(d)) continue;
            link_cells(l, c, d);
            l->loops[c] |= GG_PORT(d);
            l->loops[e] |= GG_PORT(d ^ 1u);
            ++made;
        }
    }
    return gg_layout_valid(l);
}

static void fallback(unsigned char rooms, GgLayout *l)
{
    /* Serpentine from the bottom row upward; boss is the last grown cell and
     * the exit sits north of it (that row is still empty). Always valid. */
    unsigned char i, cells[GG_CELLS], n = 0u, row, k;
    for (i = 0u; i < GG_CELLS; ++i) {
        l->ports[i] = 0u; l->loops[i] = 0u; l->depth[i] = 0xFFu; l->parent_dir[i] = 0xFFu;
    }
    for (row = 7u; n < (unsigned char)(rooms - 1u) && row >= 1u; --row)
        for (k = 0u; k < 8u && n < (unsigned char)(rooms - 1u); ++k)
            cells[n++] = (unsigned char)(row * 8u + (((7u - row) & 1u) ? 7u - k : k));
    l->start = cells[0];
    l->depth[cells[0]] = 0u;
    for (i = 1u; i < n; ++i) {
        unsigned char a = cells[i - 1u], b = cells[i], d;
        for (d = 0u; d < 4u; ++d) if (gg_cell_step(a, d) == b) break;
        link_cells(l, a, d);
        l->depth[b] = (unsigned char)(l->depth[a] + 1u);
        l->parent_dir[b] = (unsigned char)(d ^ 1u);
    }
    l->boss = cells[n - 1u];
    l->exit = gg_cell_step(l->boss, 3u);
    link_cells(l, l->boss, 3u);
    l->depth[l->exit] = (unsigned char)(l->depth[l->boss] + 1u);
    l->parent_dir[l->exit] = 2u;
    l->count = (unsigned char)(n + 1u);
}

void gg_layout_generate(uint32_t seed, unsigned char rooms,
                        unsigned char exit_north, GgLayout *out)
{
    uint32_t s = seed;
    unsigned char attempt;
    if (rooms < 6u) rooms = 6u;
    if (rooms > 52u) rooms = 52u;
    for (attempt = 0u; attempt < 64u; ++attempt)
        if (try_generate(&s, rooms, exit_north, out)) return;
    fallback(rooms, out);
}

unsigned char gg_layout_valid(const GgLayout *l)
{
    unsigned char seen[GG_CELLS], stack[GG_CELLS], sp = 0u, n = 0u, c, d;
    for (c = 0u; c < GG_CELLS; ++c) {
        seen[c] = 0u;
        for (d = 0u; d < 4u; ++d) {
            unsigned char e;
            if (!(l->ports[c] & GG_PORT(d))) continue;
            e = gg_cell_step(c, d);
            if (e == GG_NO_ROOM || !(l->ports[e] & GG_PORT(d ^ 1u))) return 0u;
        }
    }
    if (l->start >= GG_CELLS || (l->ports[l->start] & GG_PORT(2u))) return 0u;
    if (l->ports[l->exit] != GG_PORT(l->parent_dir[l->exit])) return 0u;
    seen[l->start] = 1u; stack[sp++] = l->start;
    while (sp) {
        c = stack[--sp]; ++n;
        for (d = 0u; d < 4u; ++d)
            if (l->ports[c] & GG_PORT(d)) {
                unsigned char e = gg_cell_step(c, d);
                if (!seen[e]) { seen[e] = 1u; stack[sp++] = e; }
            }
    }
    return (unsigned char)(n == l->count);
}
