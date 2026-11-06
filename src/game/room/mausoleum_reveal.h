#ifndef MAUSOLEUM_REVEAL_H
#define MAUSOLEUM_REVEAL_H
/* T-315 Master Sword reveal light (user 2026-11-04). Pure timeline shared by
 * the reward controller (mausoleum_boss.c), the room CRAM owner
 * (mausoleum.c) and the sprite owner (enemy_render.c).
 *
 * Tick 0 is the floor-open -> light transition, the same tick that requests
 * the Master Sword fanfare (tools/audio/build_master_sword_song.py: bars 1-5
 * at 126 BPM, bar 6 at 112 BPM, bar 7 at 96 BPM). At 60 ticks/s:
 *   bar 1   0..114  timpani swell     -> glow at the slot, pillar rises
 *   bar 2   114     brass call starts -> pillar at full height
 *   bar 4   343     held G5           -> sword condenses at the top of the beam
 *   bar 6   571     Bb5 fff climax    -> sword strikes the pedestal: white flash
 *   bar 6.3 667..   triplet pickup    -> three sparkle pops on the hilt
 *   bar 7   700     final tonic hit   -> gold flash, pillar collapses
 *   790             end               -> pedestal state (MBR_READY)
 * Party stays held for the whole sequence. */
#define MB_REVEAL_FULL      114u
#define MB_REVEAL_CONDENSE  343u
#define MB_REVEAL_DESCEND   400u
#define MB_REVEAL_IMPACT    571u
#define MB_REVEAL_TRIPLET   667u
#define MB_REVEAL_FINAL     700u
#define MB_REVEAL_COLLAPSED 760u
#define MB_REVEAL_END       790u

/* Pedestal sprite top (NES sprite space, before ROOMROM_PLAY_SPRITE_DY):
 * V-flipped 2x3 Master Sword, blade tip on the plinth slot. */
#define MB_PEDESTAL_SWORD_X 120
#define MB_PEDESTAL_SWORD_Y 138
#define MB_REVEAL_SWORD_TOP 64
/* Light origin: plinth slot centre. */
#define MB_REVEAL_CX 128
#define MB_REVEAL_CY 158
#define MB_REVEAL_BEAM_MAX 96u

/* Pillar height in pixels (0..96): rises with the bar-1 swell. */
static inline unsigned char mb_reveal_beam_height(unsigned short tick) {
    if (tick < 24u || tick >= MB_REVEAL_COLLAPSED) return 0u;
    if (tick >= MB_REVEAL_FULL) return MB_REVEAL_BEAM_MAX;
    /* 96px over 90 ticks ~= 17/16 px per tick (shift, no divide). */
    return (unsigned char)(((tick - 24u) * 17u) >> 4);
}

/* Pillar width level 0..3 (8/16/24/32 px). */
static inline unsigned char mb_reveal_beam_width(unsigned short tick) {
    if (tick < MB_REVEAL_FULL) {
        const unsigned short grown = tick < 24u ? 0u : (tick - 24u) / 16u;
        return grown > 3u ? 3u : (unsigned char)grown;
    }
    if (tick < MB_REVEAL_FINAL) return 3u;
    if (tick >= MB_REVEAL_COLLAPSED) return 0u;
    tick -= MB_REVEAL_FINAL;
    return tick < 20u ? 3u : tick < 40u ? 2u : 1u;
}

/* Sword sprite top while revealed, or -1 when not drawn this tick.
 * Flickers into being high in the beam, then plunges with ease-in. */
static inline short mb_reveal_sword_y(unsigned short tick) {
    if (tick < MB_REVEAL_CONDENSE) return -1;
    if (tick < MB_REVEAL_DESCEND) {
        const unsigned short density = (tick - MB_REVEAL_CONDENSE) * 4u /
                                       (MB_REVEAL_DESCEND - MB_REVEAL_CONDENSE);
        return density > (tick & 3u) ? MB_REVEAL_SWORD_TOP : -1;
    }
    if (tick < MB_REVEAL_IMPACT) {
        /* Ease-in: 74 * k^2 / 171^2 ~= k^2 * 83 >> 15 (16x16 multiplies). */
        const unsigned short k = (unsigned short)(tick - MB_REVEAL_DESCEND);
        return (short)(MB_REVEAL_SWORD_TOP +
            (short)(((unsigned long)(unsigned short)(k * k) * 83u) >> 15));
    }
    return MB_PEDESTAL_SWORD_Y;
}

/* Glow level 0..3 for the room-owned gold/stone colors; 4 = white-out.
 * Once the sword is in the beam the gold stays deep (<= 1) so the white
 * blade keeps its contrast; it still pulses on the beat. */
static inline unsigned char mb_reveal_glow(unsigned short tick) {
    /* Beat position: 7/200 beats per tick (126 BPM). */
    const unsigned short beat = (unsigned short)((tick * 7u) % 200u);
    if (tick < MB_REVEAL_FULL) return (unsigned char)(tick * 4u / MB_REVEAL_FULL);
    if (tick < MB_REVEAL_CONDENSE) return beat < 50u ? 3u : beat < 120u ? 2u : 1u;
    if (tick >= MB_REVEAL_IMPACT && tick < MB_REVEAL_IMPACT + 12u) return 4u;
    if (tick >= MB_REVEAL_FINAL && tick < MB_REVEAL_FINAL + 6u) return 4u;
    if (tick >= MB_REVEAL_COLLAPSED) return 0u;
    return beat < 60u ? 1u : 0u;
}

/* Expanding sparkle ring after a hit, or 0 when inactive. */
static inline unsigned char mb_reveal_ring(unsigned short tick) {
    if (tick >= MB_REVEAL_IMPACT && tick < MB_REVEAL_IMPACT + 28u)
        return (unsigned char)(6u + (tick - MB_REVEAL_IMPACT) * 3u);
    if (tick >= MB_REVEAL_FINAL && tick < MB_REVEAL_FINAL + 22u)
        return (unsigned char)(6u + (tick - MB_REVEAL_FINAL) * 3u);
    return 0u;
}
#endif
