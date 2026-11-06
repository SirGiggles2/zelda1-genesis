/* NES source: Z_07.asm:Link_EndMoveAndAnimate; approved P11.14 divergence.
 * Drained C: sprite_render.c placement; mp_sprite_runtime.c composition.
 * Coverage: PARTIAL custom presentation, no simulation writes.
 * Stance: EXTEND. */
#include "ground_shadow.h"
#include "render_abi.h"
#include "sprite_slots.h"
/* Two horizontal tiles, transparent except the approved10x5 ellipse. PAL2[5]
 * holds native dark gray, outside the NES blue ramp0..3. */
static const unsigned char shadow_chr[64] = {
0,0,0,0,0,0,5,85,0,0,85,85,0,5,85,85,0,0,85,85,0,0,5,85,0,0,0,0,0,0,0,0,0,0,0,0,85,80,0,0,85,85,0,0,85,85,80,0,85,85,0,0,85,80,0,0,0,0,0,0,0,0,0,0
};
_Static_assert(GROUND_SHADOW_TILE + 2u <= 1536u, "shadows below VDP tables");
void ground_shadow_upload(void)
{
    render_chr_upload(GROUND_SHADOW_TILE * 32u, shadow_chr, sizeof shadow_chr);
}
unsigned short ground_shadow_append(unsigned short first, unsigned short last,
    const ground_shadow_actor_t *actors, unsigned char count)
{
    return world_decor_append(first,last,actors,count,RENDER_SPRITE_SIZE(2,1),
        RENDER_TILE_ATTR_FULL(RENDER_PAL2,0,0,0,GROUND_SHADOW_TILE));
}
unsigned short world_decor_append(unsigned short first,unsigned short last,
    const ground_shadow_actor_t *actors,unsigned char count,
    unsigned char size,unsigned short attr)
{
    unsigned char tail, i;
    if (last > 63u) last = 63u;
    if (first > last || first <= ROOMROM_SPRITE_SLOT_ENEMY_FIRST || count == 0u) return first;
    if (count > 4u) count = 4u;
    /* Native sweeps retain their hidden terminator, including WHOLE and
     * captured-hand relinks. SMART/NES rotation is the only exception:
     * last->ENEMY_FIRST and (start-1)->0. Reuse that producer contract in
     * constant time instead of walking an already-validated gameplay chain.
     * Every visible fixed player half is protected by the ordinary limiter.
     * The VDP admits this optional tail after ALL gameplay descriptors. */
    tail = (unsigned char)(first - 1u);
    if (g_render_sat_cache[tail].link != 0u) {
        unsigned char start = g_render_sat_cache[ROOMROM_SPRITE_SLOT_ENEMY_FIRST - 1u].link;
        if (start <= ROOMROM_SPRITE_SLOT_ENEMY_FIRST || start >= first) return first;
        tail = (unsigned char)(start - 1u);
        if (g_render_sat_cache[tail].link != 0u) return first;
    }
    for (i = 0u; i < count && first <= last; ++i) {
        const ground_shadow_actor_t *a = &actors[i];
        const render_sprite_entry_t *body;
        short x, y;
        if (a->body_slot >= first ||
            a->x <= -16 || a->x >= 256 || a->y < 48 || a->y > 216) continue;
        body = &g_render_sat_cache[a->body_slot];
        x = (short)((body->x & 511u) - 128);
        y = (short)((body->y & 511u) - 128);
        if (x <= -16 || x >= 256 || y + 16 <= 48 || y >= 224) continue;
        render_set_sprite_inline(first, a->x, a->y, size, attr, 0u);
        g_render_sat_cache[tail].link = (unsigned char)first;
        tail = (unsigned char)first++;
    }
    return first;
}
