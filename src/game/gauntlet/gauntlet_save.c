/* NES source: NONE (Gauntlet run persistence has no NES counterpart).
 * Drained C: NONE. Uses the existing sram_options_io byte accessor.
 * Coverage: NONE. Stance: GREENFIELD (T-265 Task10).
 *
 * Image layout (448 bytes): 'G','R','1',serial, len_hi,len_lo, body[412],
 * sum_hi,sum_lo (16-bit sum of header+body), ..., commit $A5 at byte 447.
 * Writes: commit byte cleared first, body, sum, then commit; the other
 * image keeps the previous complete record through any interruption. */
#include "gauntlet_save.h"
#include "gauntlet_types.h"

extern void sram_options_io_read_at(unsigned int offset, unsigned char *buf, unsigned int size);
extern void sram_options_io_write_at(unsigned int offset, const unsigned char *buf, unsigned int size);

#define IMG(slot, i) (GG_SAVE_BASE + ((unsigned int)(slot) * 2u + (i)) * GG_SAVE_IMAGE_BYTES)
#define HDR 6u
_Static_assert(HDR + GG_SAVE_BODY + 2u < GG_SAVE_IMAGE_BYTES - 1u, "Gauntlet image fits");
_Static_assert(GG_SAVE_BASE + 6u * GG_SAVE_IMAGE_BYTES <= 0x1F80u, "inside the audited reservation");

static unsigned char rd(unsigned int a)
{
    unsigned char v;
    sram_options_io_read_at(a, &v, 1u);
    return v;
}

/* Returns serial+1 of a complete image, 0 if invalid. */
static unsigned short image_valid(unsigned char slot, unsigned char i)
{
    const unsigned int base = IMG(slot, i);
    unsigned char hdr[HDR];
    unsigned short sum = 0u, k;
    if (rd(base + GG_SAVE_IMAGE_BYTES - 1u) != 0xA5u) return 0u;
    sram_options_io_read_at(base, hdr, HDR);
    if (hdr[0] != 'G' || hdr[1] != 'R' || hdr[2] != '1') return 0u;
    if (((unsigned short)hdr[4] << 8 | hdr[5]) != GG_SAVE_BODY) return 0u;
    for (k = 0u; k < HDR + GG_SAVE_BODY; ++k) sum = (unsigned short)(sum + rd(base + k));
    if (rd(base + HDR + GG_SAVE_BODY) != (unsigned char)(sum >> 8) ||
        rd(base + HDR + GG_SAVE_BODY + 1u) != (unsigned char)sum) return 0u;
    return (unsigned short)(hdr[3] + 1u);
}

static signed char newest(unsigned char slot)
{
    unsigned short a = image_valid(slot, 0u), b = image_valid(slot, 1u);
    if (!a && !b) return -1;
    if (!a) return 1;
    if (!b) return 0;
    /* Serial wraps: b newer when (b - a) mod 256 is in 1..127. */
    return (signed char)((unsigned char)(b - a) - 1u < 127u ? 1 : 0);
}

unsigned char gg_save_exists(unsigned char slot)
{
    return (unsigned char)(slot < 3u && newest(slot) >= 0);
}

unsigned char gg_save_load(unsigned char slot, unsigned char *body)
{
    signed char i;
    if (slot >= 3u || !body) return 0u;
    i = newest(slot);
    if (i < 0) return 0u;
    sram_options_io_read_at(IMG(slot, (unsigned char)i) + HDR, body, GG_SAVE_BODY);
    return 1u;
}

unsigned char gg_save_store(unsigned char slot, const unsigned char *body)
{
    signed char cur;
    unsigned char target, serial = 0u, hdr[HDR], zero = 0u, done = 0xA5u, s2[2];
    unsigned short sum = 0u, k;
    unsigned int base;
    if (slot >= 3u || !body) return 0u;
    cur = newest(slot);
    target = (unsigned char)(cur == 0 ? 1u : 0u);
    if (cur >= 0) serial = (unsigned char)(rd(IMG(slot, (unsigned char)cur) + 3u) + 1u);
    base = IMG(slot, target);
    hdr[0] = 'G'; hdr[1] = 'R'; hdr[2] = '1'; hdr[3] = serial;
    hdr[4] = (unsigned char)(GG_SAVE_BODY >> 8); hdr[5] = (unsigned char)GG_SAVE_BODY;
    for (k = 0u; k < HDR; ++k) sum = (unsigned short)(sum + hdr[k]);
    for (k = 0u; k < GG_SAVE_BODY; ++k) sum = (unsigned short)(sum + body[k]);
    s2[0] = (unsigned char)(sum >> 8); s2[1] = (unsigned char)sum;
    sram_options_io_write_at(base + GG_SAVE_IMAGE_BYTES - 1u, &zero, 1u);
    sram_options_io_write_at(base, hdr, HDR);
    sram_options_io_write_at(base + HDR, body, GG_SAVE_BODY);
    sram_options_io_write_at(base + HDR + GG_SAVE_BODY, s2, 2u);
    sram_options_io_write_at(base + GG_SAVE_IMAGE_BYTES - 1u, &done, 1u);
    return (unsigned char)(image_valid(slot, target) != 0u);
}

void gg_save_erase(unsigned char slot)
{
    unsigned char zero = 0u;
    if (slot >= 3u) return;
    sram_options_io_write_at(IMG(slot, 0u) + GG_SAVE_IMAGE_BYTES - 1u, &zero, 1u);
    sram_options_io_write_at(IMG(slot, 1u) + GG_SAVE_IMAGE_BYTES - 1u, &zero, 1u);
}
