/* NES source: NONE (authorized Gauntlet run lifecycle, P11.16).
 * Drained C: NONE (new mode; existing quest/death owners stay separate).
 * Coverage: NONE (no NES Gauntlet counterpart).
 * Stance: GREENFIELD (run identity only, not room/combat implementation).
 */
#include "gauntlet_types.h"

void gauntlet_run_begin(GauntletRun *run, uint32_t seed)
{
    if (!run) return;
    run->seed = seed;
    run->version = GAUNTLET_GENERATOR_VERSION;
    run->cleared_mask = 0;
    run->current_dungeon = 0;
}
uint8_t gauntlet_run_valid(const GauntletRun *run)
{
    return run && run->version == GAUNTLET_GENERATOR_VERSION &&
        run->current_dungeon < GAUNTLET_DUNGEONS &&
        (run->cleared_mask & (uint16_t)~0x01FFu) == 0;
}
uint8_t gauntlet_run_retry(GauntletRun *run)
{
    if (!gauntlet_run_valid(run)) return 0;
    gauntlet_run_begin(run, run->seed);
    return 1;
}
uint8_t gauntlet_run_new(GauntletRun *run)
{
    if (!gauntlet_run_valid(run)) return 0;
    /* Odd increment visits every 32-bit seed once, including zero.
     * This is run identity, deliberately independent of combat RNG. */
    gauntlet_run_begin(run, run->seed + 0x9E3779B9u);
    return 1;
}
uint8_t gauntlet_dungeon_seed(const GauntletRun *run, uint8_t dungeon, uint32_t *out)
{
    uint32_t value;
    if (!out || !gauntlet_run_valid(run) || dungeon >= GAUNTLET_DUNGEONS) return 0;
    /* Bijective 32-bit mixer: distinct indices have distinct streams.
     * Explicit widths preserve the host/68000 contract. */
    value = run->seed + 0x9E3779B9u * (uint32_t)(dungeon + 1u);
    value ^= (uint32_t)run->version << 16;
    value ^= value >> 16;
    value *= 0x85EBCA6Bu;
    value ^= value >> 13;
    value *= 0xC2B2AE35u;
    value ^= value >> 16;
    *out = value;
    return 1;
}
void gauntlet_seed_text(uint32_t seed, char *out)
{
    static const char digits[] = "0123456789ABCDEF";
    uint8_t i;
    if (!out) return;
    for (i = 0; i < 8; ++i) {
        out[7u-i] = digits[seed & 15u];
        seed >>= 4;
    }
    out[8] = 0;
}

/* Tagged streams are independent of call/visit order and combat RNG.
 * The odd input stride and bijective finalizer keep all45 floor/tag
 * inputs distinct for each seed and generator version. */
GgResult gg_stream_seed(const GauntletRun *run, uint8_t floor, uint8_t tag, uint32_t *out)
{
    uint32_t value;
    if (!out || !gauntlet_run_valid(run) || floor>=GAUNTLET_DUNGEONS ||
        tag<GG_STREAM_LAYOUT || tag>GG_STREAM_GAMBLING) return GG_BAD_INPUT;
    value=run->seed+0x9E3779B9u*((uint32_t)floor*5u+tag);
    value^=(uint32_t)run->version<<16;
    value^=value>>16; value*=0x85EBCA6Bu;
    value^=value>>13; value*=0xC2B2AE35u;
    value^=value>>16;
    *out=value;
    return GG_OK;
}
GgResult gg_floor_room_count(const GauntletRun *run, uint8_t floor, uint8_t *out)
{
    /* Spec2026-11-01 proposals scaled to the 8x8 grid every existing map,
     * HUD and room-id owner supports (64 cells, start row and loops need
     * spare cells). Strictly increasing per seed via the prefix rule. */
    static const uint8_t low[9]={9,12,16,20,25,30,35,40,46};
    static const uint8_t high[9]={11,15,19,24,29,34,39,45,52};
    uint8_t previous=0, index;
    if (!out || !gauntlet_run_valid(run) || floor>=GAUNTLET_DUNGEONS) return GG_BAD_INPUT;
    /* Recompute the short prefix instead of using visit-order state.
     * A shared boundary is raised above the preceding count. */
    for (index=0; index<=floor; ++index) {
        uint32_t seed;
        uint8_t minimum=low[index];
        (void)gg_stream_seed(run,index,GG_STREAM_LAYOUT,&seed);
        if (minimum<=previous) minimum=(uint8_t)(previous+1u);
        previous=(uint8_t)(minimum+seed%(uint32_t)(high[index]-minimum+1u));
    }
    *out=previous;
    return GG_OK;
}
