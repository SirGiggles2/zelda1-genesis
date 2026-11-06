/*
 * Render adapter implementation (S1 Phase D/F).
 *
 * Phase D: forwards render_set_plane_a_word / render_load_palette /
 *   render_chr_upload to existing vdp_ helpers in intro_common.c.
 * Phase F3: adds raw VDP streaming helpers used by intro_title.c after
 *   its local VDP macros are removed.  These inline the same MMIO writes
 *   the title file used to do directly; the adapter is the IO primitive
 *   layer per spec Section 4.
 * Phase F4: consolidates all vdp_* IO primitives from intro_common.c into
 *   this file.  Renames them to render_* per the long-term clean naming
 *   convention.  extern vdp_dma_to_vram / vdp_load_cram forwarders removed.
 *
 * Phase S11+ swap: replace the VDP_CTRL_LONG / VDP_DATA_WORD lines with
 * SGDK VDP_*, DMA_*, PAL_* calls.
 */

#include "render_adapter.h"

/* Phase 12.2 SGDK-1 cleanup: adapter MAY include <genesis.h>; only
 * src/game/ + src/frontend/ are forbidden from direct SGDK. Used by
 * the Window-plane HUD wrappers below. */
#include <genesis.h>
#include "frame_pipeline.h"

/* T-393: every main-thread VDP port access first lets a committed frame
 * publish (V-Int), keeping publish order and port ownership exclusive. */
#define FP_SYNC() frame_pipeline_wait()
#include "platform_abi.h"  /* function-like RAM replaces SGDK's RAM constant */

/* VDP MMIO addresses used by all helpers below. */
#define VDP_DATA_WORD (*(volatile unsigned short *)0x00C00000)
#define VDP_CTRL_WORD (*(volatile unsigned short *)0x00C00004)
#define VDP_CTRL_LONG (*(volatile unsigned long  *)0x00C00004)

/* Z80 bus control registers. */
#define Z80_BUSREQ_WORD (*(volatile unsigned short *)0x00A11100)

/* VDP plane A nametable base for the native title / engine layouts. */
#define PLANE_A_BASE 0xC000u

/* VDP plane B nametable base — used by PR-2 V scroll staging.
 * engine 64x32 layout post PR-2: BGA @ $C000, Window @ $D000,
 * BGB @ $E000. Title H32 layout sets BGB via reg 4 = $07 ($E000) too. */
#define PLANE_B_BASE 0xE000u

/* Phase Q v2 (2026-05-19): DMA byte-count telemetry storage. Defined
 * up here so the static inline accumulator helper is visible to every
 * upload primitive below. Public getters at end of file. */
static unsigned long s_dma_current_frame_bytes = 0UL;
static unsigned long s_dma_peak_frame_bytes = 0UL;
static unsigned long s_dma_total_uploads = 0UL;

static inline void dma_stats_record(unsigned long bytes)
{
    s_dma_current_frame_bytes += bytes;
    s_dma_total_uploads++;
}

/* CRAM color words per palette. */
#define CRAM_COLORS_PER_PAL 16u

/* Active nametable row stride in bytes. Title runs H32/V32 (32 tiles per
 * row = 64 bytes); engine runs 64x64 (64 tiles per row = 128 bytes).
 * CombinedDebug links one render ABI, so the stride has to follow the mode. */
static unsigned short s_plane_row_stride_bytes = 64u;
static unsigned char s_circle_black_hold;

static void render_set_autoinc_word(void)
{
    VDP_CTRL_WORD = 0x8F02;
}

/* ---- IO primitives (moved in from intro_common.c, F4) ---- */

void render_display_enable(unsigned char on)
{
    FP_SYNC();
    if (on && s_circle_black_hold) return;
    /* Reg 1: $8134 = display OFF (VBlank IRQ, DMA, M5); $8174 = display ON. */
    VDP_CTRL_WORD = on ? (unsigned short)0x8174 : (unsigned short)0x8134;
}

void render_vscroll_set(unsigned short value)
{
    FP_SYNC();
    /* VSRAM write to slot 0 (plane A vscroll). */
    VDP_CTRL_LONG = 0x40000010UL;
    VDP_DATA_WORD = value;
}

void render_vscroll_reset(void)
{
    FP_SYNC();
    /* Both planes' full-screen vscroll words (VSRAM slots 0 = A, 1 = B),
     * with interrupts off so a VBlank handler cannot move the VDP address
     * between the control and data writes. */
    SYS_disableInts();
    render_set_autoinc_word();
    VDP_CTRL_LONG = 0x40000010UL;
    VDP_DATA_WORD = 0u;
    VDP_DATA_WORD = 0u;
    SYS_enableInts();
}

void render_scene_scroll_set(short horizontal, short vertical)
{
    FP_SYNC();
    VDP_setHorizontalScroll(BG_A, horizontal);
    VDP_setHorizontalScroll(BG_B, horizontal);
    VDP_setVerticalScroll(BG_A, vertical);
    VDP_setVerticalScroll(BG_B, vertical);
}

void render_plane_write_row(unsigned short plane_base, unsigned short row,
                            const unsigned short *cells, unsigned short count)
{
    FP_SYNC();
    /* plane_base = $C000 (A) or $E000 (B). */
    unsigned short addr = (unsigned short)(plane_base + row * s_plane_row_stride_bytes);
    VDP_CTRL_LONG = 0x40000000UL
                  | ((unsigned long)(addr & 0x3FFFu) << 16)
                  | ((addr >> 14) & 0x0003u);
    while (count--) VDP_DATA_WORD = *cells++;
}

void render_mode_set_v32(void)
{
    FP_SYNC();
    /* VDP Reg 16 = $9000 (H32 x V32). Row stride = 64 bytes. */
    s_plane_row_stride_bytes = 64u;
    VDP_CTRL_WORD = 0x9000;
}

void render_mode_set_v64(void)
{
    FP_SYNC();
    /* VDP Reg 16 = $9011 (H64 x V64). Matches gameplay default. */
    s_plane_row_stride_bytes = 128u;
    VDP_CTRL_WORD = 0x9011;
}

void render_mode_set_h64v32(void)
{
    FP_SYNC();
    /* VDP Reg 16 = $9001 (H64 x V32). engine PR-2 64x32 plane mode:
     * 64-wide stride (128 B/row) but 4 KB plane size, freeing 192 tiles
     * vs V64. */
    s_plane_row_stride_bytes = 128u;
    VDP_CTRL_WORD = 0x9001;
}

void render_z80_bus_grab(void)
{
    /* Hold Z80 bus so 68K has uncontended VRAM access. */
    Z80_BUSREQ_WORD = 0x0100;
    while ((Z80_BUSREQ_WORD & 0x0100) != 0) { /* wait BUSACK */ }
}

void render_z80_bus_release(void)
{
    Z80_BUSREQ_WORD = 0x0000;
}

void render_irq_mask(void)
{
    FP_SYNC();
    __asm__ volatile ("ori.w #0x0700,%sr");
}

void render_irq_unmask(void)
{
    __asm__ volatile ("andi.w #0xF8FF,%sr");
}

void render_wait_vblank(void)
{
    /* Wait for VBlank rising edge: drain through any in-progress vblank,
     * then spin until status bit 3 is set again. Used by frontends that
     * do not run from VBlankISR. */
    while ( (VDP_CTRL_WORD & 0x0008));
    while (!(VDP_CTRL_WORD & 0x0008));
}

void render_window_v_set(unsigned char value)
{
    FP_SYNC();
    /* VDP Reg 18: window vertical position byte. value=0 disables the
     * Window plane vertically; non-zero sets row count (high bit chooses
     * up vs down direction). genesis_shell.asm uses 0x9208 for 8-row top
     * window during transpiled gameplay HUD; intro_main resets to 0x9200. */
    VDP_CTRL_WORD = (unsigned short)(0x9200u | value);
}

void render_sat_clear(void)
{
    FP_SYNC();
    /* SAT lives at VRAM $FC00 in our genesis_shell.asm boot (VDP reg 5 =
     * $7E for H32 mode, 80 sprite slots * 8 bytes each = 640 bytes).
     * Zero every slot. Slot 0 with y=0 link=0 attr=0 x=0 is the standard
     * "end of sprite list" terminator and produces an off-screen sprite. */
    render_vram_open_write(0xFC00u);
    /* 640 bytes = 320 words. */
    unsigned short i;
    for (i = 0; i < 320u; i++) {
        VDP_DATA_WORD = 0;
    }
}

/* CRAM read access:
 *   VDP control word $00000020 = CD bits for CRAM read at byte addr 0.
 *   Auto-increment (VDP reg 15 = 2) drives sequential reads. After
 *   genesis_shell.asm boot, auto-inc is locked at 2.
 * CRAM write access:
 *   $C0000000 base for CRAM write at offset 0 (existing render_cram_open
 *   formula). */

static unsigned short s_fade_snapshot[64];

/* CRAM shadow + PPUMASK grayscale (T-114/T-080).
 *
 * Every gameplay CRAM write goes through this adapter, so the shadow holds
 * the intended colors. While a grayscale table is set, each write (and a
 * full re-upload on the edge) goes to CRAM through the table: grayscale is
 * a display post-process on the NES, palette writes during it still land.
 * Replaces a 64-word VDP read-back per edge (~35 scanlines in a busy UW
 * room, which pushed bomb-flash frames over budget). */
static unsigned short s_cram_shadow[64];

static const unsigned short *s_cram_gray = (const unsigned short *)0;

static unsigned short cram_out(unsigned short w)
{
    if (s_cram_gray == (const unsigned short *)0) return w;
    return s_cram_gray[((w >> 1) & 0x7u) | ((w >> 2) & 0x38u) | ((w >> 3) & 0x1C0u)];
}

/* T-168: in gameplay CRAM goes out in VBlank, as the NES only writes its
 * palette in the NMI. A CRAM write while the VDP draws changes the colors
 * from that line down for one frame (and shows a CRAM dot streak): room
 * transitions wrote palettes at lines 17-178 (probe $01FA). Deferred mode:
 * writes update the shadow and s_cram_dma, and one CRAM DMA per frame is
 * queued for SGDK's VBlank process (the buffer is read then, so later
 * writes in the same frame are included). The front ends (title, File
 * Select) wait for VBlank themselves and never run that process: they
 * keep immediate writes (render_cram_defer(0)). */
static unsigned short s_cram_dma[64];
static unsigned char s_cram_defer = 0u;
static unsigned long s_cram_queued_vt = 0xFFFFFFFFul;
static unsigned long s_cram_queued_gen;

static void cram_queue(void)
{
    /* T-393: a frame-pipeline commit empties the queue inside one vtimer;
     * the generation makes the next update queue its colors again. */
    if (s_cram_queued_vt == vtimer && s_cram_queued_gen == frame_pipeline_commits) return;
    DMA_queueDma(DMA_CRAM, s_cram_dma, 0u, 64u, 2u);
    s_cram_queued_vt = vtimer;
    s_cram_queued_gen = frame_pipeline_commits;
}

/* Store count colors from start_slot: shadow always; the VDP now
 * (immediate mode) or at the next VBlank (deferred). */
static void cram_store(unsigned short start_slot, const unsigned short *src,
                       unsigned short count)
{
    unsigned short slot = start_slot;
    if (s_cram_defer) {
        while (count--) {
            s_cram_shadow[slot & 0x3Fu] = *src;
            s_cram_dma[slot++ & 0x3Fu] = cram_out(*src++);
        }
        cram_queue();
        return;
    }
    FP_SYNC();
    render_set_autoinc_word();
    VDP_CTRL_LONG = 0xC0000000UL
                  | (((unsigned long)(start_slot * 2u) & 0x3FFFu) << 16);
    while (count--) {
        s_cram_shadow[slot++ & 0x3Fu] = *src;
        VDP_DATA_WORD = cram_out(*src++);
    }
}

/* Re-send the whole shadow through the grayscale table (deferred or now). */
static void cram_resend_all(void)
{
    unsigned char i;
    if (s_cram_defer) {
        for (i = 0u; i < 64u; i++) s_cram_dma[i] = cram_out(s_cram_shadow[i]);
        cram_queue();
        return;
    }
    FP_SYNC();
    render_set_autoinc_word();
    VDP_CTRL_LONG = 0xC0000000UL;
    for (i = 0u; i < 64u; i++) VDP_DATA_WORD = cram_out(s_cram_shadow[i]);
}

void render_cram_defer(unsigned char on)
{
    if (s_cram_defer && !on) {
        s_cram_defer = 0u;
        cram_resend_all();          /* the front end draws at once */
        return;
    }
    if (!s_cram_defer && on) {
        unsigned char i;
        for (i = 0u; i < 64u; i++) s_cram_dma[i] = cram_out(s_cram_shadow[i]);
        s_cram_queued_vt = 0xFFFFFFFFul;
    }
    s_cram_defer = on;
}

void render_cram_set_grayscale(const unsigned short *word_to_gray)
{
    s_cram_gray = word_to_gray;
    cram_resend_all();
}

void render_cram_fade_capture(void)
{
    unsigned char i;
    if (s_cram_defer) {             /* the VDP may still hold last frame's */
        for (i = 0; i < 64u; i++) s_fade_snapshot[i] = s_cram_shadow[i];
        return;
    }
    FP_SYNC();
    VDP_CTRL_LONG = 0x00000020UL;
    for (i = 0; i < 64u; i++) {
        s_fade_snapshot[i] = VDP_DATA_WORD;
    }
}

void render_cram_fade_apply(unsigned char step, unsigned char total)
{
    if (total == 0u) return;
    if (step > total) step = total;
    unsigned short remaining = (unsigned short)(total - step);
    unsigned char i;
    unsigned short faded[64];
    for (i = 0; i < 64u; i++) {
        unsigned short c = s_fade_snapshot[i];
        /* Each channel: 4-bit value in low 4 of nibble, even-step encoded
         * (0, 2, 4, 6, 8, 10, 12, 14). Mask off the high bit of each nibble
         * since CRAM ignores it on read but the snapshot may carry junk. */
        unsigned short b = (c >> 8) & 0x000Eu;
        unsigned short g = (c >> 4) & 0x000Eu;
        unsigned short r = (c >> 0) & 0x000Eu;
        b = (unsigned short)((b * remaining) / total) & 0x000Eu;
        g = (unsigned short)((g * remaining) / total) & 0x000Eu;
        r = (unsigned short)((r * remaining) / total) & 0x000Eu;
        faded[i] = (unsigned short)((b << 8) | (g << 4) | r);
    }
    cram_store(0u, faded, 64u);
}

void render_cram_read(unsigned short *dst, unsigned short count)
{
    unsigned short i = 0u;
    if (s_cram_defer) {             /* intended colors (maybe not sent yet) */
        while (count--) *dst++ = s_cram_shadow[i++ & 0x3Fu];
        return;
    }
    FP_SYNC();
    render_set_autoinc_word();
    VDP_CTRL_LONG = 0x00000020UL;
    while (count--) *dst++ = VDP_DATA_WORD;
}

/* ---- Internal DMA / CRAM helpers (were extern'd from intro_common.c) ---- */

/* CPU-based VRAM upload. Writes len bytes from src to VRAM[dst..dst+len-1].
 * Slower than DMA. Interrupts MUST be masked during the loop — VBlank/NMI
 * handler doing its own VDP_CTRL writes mid-stream would clobber our
 * auto-increment address register, scattering ~2 KB of bytes to wrong
 * VRAM slots. Observed via atlas byte-audit: bank-swap of 17024-byte BG
 * sparse blob left a 2304-byte hole at slots 436..507 every first swap
 * because the VBlank handler interrupted us. Mask IPL to 7 for the loop. */
static void vram_dma_upload(const unsigned char *bytes, unsigned short dst,
                            unsigned short len)
{
    FP_SYNC();
    SYS_disableInts();

    /* T-118: word-aligned sources (nearly all CHR blobs) go through a
     * real 68k->VRAM DMA (the 68000 is halted for the transfer; SGDK
     * splits at the 128 KB source bank boundary). The byte loop below was
     * ~7 instructions per word and, with interrupts masked, stretched a
     * dungeon-entry CHR swap over dozens of frames. Odd-address sources
     * keep the byte path (word reads there would address-error). */
    if ((((unsigned long)bytes) & 1UL) == 0UL && len >= 2u) {
        DMA_doDma(DMA_VRAM, (void *)bytes, dst, (unsigned short)(len >> 1), 2);
        if ((len & 1u) != 0u) {
            render_set_autoinc_word();
            VDP_CTRL_LONG = 0x40000000UL
                          | ((unsigned long)((dst + len - 1u) & 0x3FFFu) << 16)
                          | (((dst + len - 1u) >> 14) & 0x0003u);
            VDP_DATA_WORD = (unsigned short)((unsigned short)bytes[len - 1u] << 8);
        }
        SYS_enableInts();
        return;
    }

    render_set_autoinc_word();

    /* Open VRAM write at dst. */
    unsigned long cmd = 0x40000000UL | ((unsigned long)(dst & 0x3FFFu) << 16)
                                     | ((dst >> 14) & 0x0003u);
    VDP_CTRL_LONG = cmd;

    for (unsigned short i = 0; i + 1u < len; i = (unsigned short)(i + 2u)) {
        unsigned short hi = bytes[i];
        unsigned short lo = bytes[i + 1u];
        VDP_DATA_WORD = (unsigned short)((hi << 8) | lo);
    }

    if ((len & 1u) != 0u) {
        VDP_DATA_WORD = (unsigned short)((unsigned short)bytes[len - 1u] << 8);
    }

    SYS_enableInts();
}

/* ---- Phase D public API ---- */

/* T-172: NES name-table transfers reach VRAM in the NMI that starts the
 * next frame; the transfer-buffer drain runs at the end of a Genesis tick,
 * so its cells showed one frame early (t166_l1_oldman t836 text, t057_grumble
 * t791 blank lines). While deferring, single-cell plane writes queue here
 * and render_plane_defer_flush (next tick, in VBlank) writes them. A full
 * queue flushes early rather than dropping a cell. */
#define PLANE_DEFER_MAX 192u
static unsigned short s_pd_addr[PLANE_DEFER_MAX];
static unsigned short s_pd_word[PLANE_DEFER_MAX];
static unsigned char s_pd_count;
static unsigned char s_pd_on;

static void plane_word_now(unsigned short addr, unsigned short word)
{
    FP_SYNC();
    VDP_CTRL_LONG = 0x40000000UL
                  | ((unsigned long)(addr & 0x3FFFu) << 16)
                  | ((addr >> 14) & 0x0003u);
    VDP_DATA_WORD = word;
}

static void window_move_flush(void);
static unsigned char s_wm_pending;
static void pause_scene_flush(void);
static unsigned char s_ps_pending;
static unsigned char s_menu_restore_pending;
static unsigned short s_menu_restore_rows;
static unsigned short s_ps_col, s_ps_room_col, s_ps_room_row;
static unsigned short s_pf_base, s_pf_count;
static short s_pf_vertical;
static void startup_triangle_flush(void);

void render_plane_defer_flush(void)
{
    FP_SYNC();
    unsigned char i;
    if (s_wm_pending) window_move_flush();
    if (s_ps_pending) pause_scene_flush();
    if (s_pf_count && !s_ps_pending) {
        /* NES source: Z_05 MovePositionMarkers and NMI scroll/OAM publish.
         * Drained C: inventory_render.c pause strip/SAT owner.
         * Coverage: PARTIAL(pause publication); Stance: EXTEND.
         * Active-display SAT writes reached sprite evaluation one frame
         * before the new full-screen scroll. Publish the complete pair. */
        DMA_doDma(DMA_VRAM,vdpSpriteCache,s_pf_base,(u16)(s_pf_count*4u),2);
        s_pf_count=0u;
    }
    if (s_menu_restore_pending) {
        s_menu_restore_pending = 0u;
        VDP_setWindowOnTop(s_menu_restore_rows);
    }
    for (i = 0u; i < s_pd_count; ++i) plane_word_now(s_pd_addr[i], s_pd_word[i]);
    s_pd_count = 0u;
    startup_triangle_flush();
    render_scene_handoff_vblank();
}

void render_plane_defer(unsigned char on)
{
    s_pd_on = on;
}

static void plane_word(unsigned short addr, unsigned short word)
{
    if (s_pd_on) {
        if (s_pd_count >= PLANE_DEFER_MAX) render_plane_defer_flush();
        s_pd_addr[s_pd_count] = addr;
        s_pd_word[s_pd_count] = word;
        s_pd_count = (unsigned char)(s_pd_count + 1u);
        return;
    }
    plane_word_now(addr, word);
}

void render_set_plane_a_word(unsigned short col, unsigned short row,
                             unsigned short word)
{
    plane_word((unsigned short)(PLANE_A_BASE + row * s_plane_row_stride_bytes + col * 2u),
               word);
}

void render_set_plane_b_word(unsigned short col, unsigned short row,
                             unsigned short word)
{
    plane_word((unsigned short)(PLANE_B_BASE + row * s_plane_row_stride_bytes + col * 2u),
               word);
}

void render_load_palette(unsigned short idx, const unsigned short *src)
{
    cram_store((unsigned short)((idx * 16u) & 0x3Fu), src, CRAM_COLORS_PER_PAL);
}

void render_chr_upload(unsigned short vram_addr,
                       const unsigned char *src,
                       unsigned short byte_count)
{
    /* vram_dma_upload takes BYTE count and byte-reads the source. Genesis
     * ROM byte assets can legally link at odd addresses; word-reading them
     * would address-error on 68000. */
    vram_dma_upload(src, vram_addr, byte_count);
    dma_stats_record((unsigned long)byte_count);
}

/* ---- Phase F3 raw streaming helpers ---- */

/* Open a VRAM write port at the given byte address.
 * Control word format: 0x40000000 | (addr[13:0] << 16) | addr[15:14]
 * (same formula intro_title.c used in its local vram_write_open). */
void render_vram_open_write(unsigned short vram_addr)
{
    FP_SYNC();
    render_set_autoinc_word();
    VDP_CTRL_LONG = 0x40000000UL
                  | ((unsigned long)(vram_addr & 0x3FFFu) << 16)
                  | ((vram_addr >> 14) & 0x0003u);
}

/* Stream one word to the currently open VRAM target. */
void render_vram_write_word(unsigned short word)
{
    VDP_DATA_WORD = word;
}

/* Stream count words from src[] to the currently open VRAM target. */
void render_vram_write_words(const unsigned short *src, unsigned short count)
{
    while (count--) VDP_DATA_WORD = *src++;
}

/* Open CRAM write cursor at byte-offset slot*2.
 * Control word format: 0xC0000000 | (byteaddr[13:0] << 16) | byteaddr[15:14].
 * slot is the palette-color index (0..63). */
void render_cram_open_write(unsigned short slot)
{
    FP_SYNC();
    unsigned long addr = (unsigned long)slot * 2u;
    render_set_autoinc_word();
    VDP_CTRL_LONG = 0xC0000000UL
                  | ((addr & 0x3FFFu) << 16)
                  | ((addr >> 14) & 0x0003u);
}

/* Open CRAM at slot and write one color word. */
void render_cram_write_color(unsigned short slot, unsigned short value)
{
    cram_store((unsigned short)(slot & 0x3Fu), &value, 1u);
}

/* T-251: skip the VDP write when the shadow already holds this color.
 * Uses the same s_cram_shadow that every cram_store keeps current. */
void render_cram_write_color_if_changed(unsigned short slot,
                                        unsigned short value)
{
    const unsigned short idx = (unsigned short)(slot & 0x3Fu);
    if (s_cram_shadow[idx] == value) return;
    cram_store(idx, &value, 1u);
}

/* Open CRAM at offset 0 and stream count color words. */
void render_cram_upload(const unsigned short *src, unsigned short count)
{
    unsigned long bytes = (unsigned long)count * 2UL;
    cram_store(0u, src, count);
    dma_stats_record(bytes);
}

/* Open CRAM at start_slot and stream count color words.
 * Phase 12.2 SGDK-1 cleanup: subrange palette load wrapper used by
 * combat sword-beam color-cycle (PAL2[0..3] swap per frame). */
void render_cram_subrange_upload(unsigned short start_slot,
                                 const unsigned short *src,
                                 unsigned short count)
{
    unsigned long bytes = (unsigned long)count * 2UL;
    cram_store((unsigned short)(start_slot & 0x3Fu), src, count);
    dma_stats_record(bytes);
}

/* Phase 12.2 SGDK-1 cleanup: VRAM word read at vram_addr.
 * Control word format for VRAM read: 0x00000000 | (addr[13:0] << 16) |
 * addr[15:14]. Used by uw_render plane_read_live_word for autoinc-2
 * VRAM scanning. */
unsigned short render_vram_read_word(unsigned short vram_addr)
{
    FP_SYNC();
    render_set_autoinc_word();
    VDP_CTRL_LONG = 0x00000000UL
                  | ((unsigned long)(vram_addr & 0x3FFFu) << 16)
                  | ((unsigned long)(vram_addr >> 14) & 0x0003u);
    return VDP_DATA_WORD;
}

/* Phase 12.2 SGDK-1 cleanup: sprite SAT slot wrapper. */
void render_set_sprite_full(unsigned short slot,
                            signed short   x,
                            signed short   y,
                            unsigned short size,
                            unsigned short attr,
                            unsigned short link)
{
    VDP_setSpriteFull((u16)slot, (s16)x, (s16)y,
                      (u8)size, (u16)attr, (u8)link);
}

/* 2026-05-15 perf: expose SGDK's CPU-side SAT cache as a render_abi
 * typed pointer. src/game/ can write SAT entries inline via
 * render_set_sprite_inline() (declared in render_abi.h) without
 * pulling <genesis.h>. SGDK's VDPSprite struct (sgdk/inc/vdp_spr.h)
 * is 8 bytes — matches render_sprite_entry_t exactly: s16 y,
 * u8 size, u8 link, u16 attribut, s16 x. */
render_sprite_entry_t *const g_render_sat_cache =
    (render_sprite_entry_t *)vdpSpriteCache;

/* Phase 12.2 SGDK-1 cleanup: SAT upload for `count` first slots,
 * via SGDK DMA queue. Wraps VDP_updateSprites(count, DMA_QUEUE). */
void render_update_sprites(unsigned short count)
{
    VDP_updateSprites((u16)count, DMA_QUEUE);
}

/* Phase 12.2 SGDK-1 cleanup: Window plane HUD wrappers.
 *
 * engine HUD lives on the Window plane (NES status-bar parity at top
 * of screen). Underlying SGDK call: VDP_setTileMapXY(WINDOW, ...).
 * Adapter routes here so src/game/hud/ can drop <genesis.h>. */
/* NES source: Redux FormatStatusBarText/map_once native HUD transfers.
 * Drained C: mask_scene_copy/startup_triangle_flush backing-store owner.
 * Coverage: PARTIAL (HUD writes during approved Genesis masks).
 * Stance: EXTEND. A mask borrows Window; its saved HUD remains live. */
static unsigned char s_mask_active;
static unsigned short s_mask_col;

void render_set_window_word(unsigned short col, unsigned short row,
                            unsigned short word)
{
    if (s_mask_active && col < 32u && row < 7u) {
        plane_word((unsigned short)(PLANE_A_BASE + row * 128u +
                                    s_mask_col * 2u + col * 2u), word);
        return;
    }
    /* T-172: same deferral as the plane cells (status-bar changes reach
     * the NES screen in the next NMI). */
    if (s_pd_on) {
        /* = VDP_getPlaneAddress(WINDOW, col, row), inline. */
        plane_word((unsigned short)(VDP_WINDOW + (((col & (windowWidth - 1u)) +
                   ((row & 31u) << windowWidthSft)) << 1)), word);
        return;
    }
    FP_SYNC();
    VDP_setTileMapXY(WINDOW, word, col, row);
}

void render_clear_window_rect(unsigned short col, unsigned short row,
                              unsigned short w, unsigned short h)
{
    FP_SYNC();
    if (s_mask_active && col + w <= 32u && row + h <= 7u) {
        VDP_clearTileMapRect(BG_A, (u16)(s_mask_col + col), row, w, h);
        return;
    }
    VDP_clearTileMapRect(WINDOW, col, row, w, h);
}

/* V2.4k (2026-05-26): Window plane position toggle for per-pause HUD
 * placement. NES Z1 gameplay HUD top; inventory subscreen HUD bottom. */
void render_set_window_on_top(unsigned short rows)
{
    FP_SYNC();
    VDP_setWindowOnTop(rows);
}

void render_set_window_on_bottom(unsigned short rows)
{
    FP_SYNC();
    VDP_setWindowOnBottom(rows);
}

/* Keep scroll and fixed-window restoration at the same VBlank boundary. */
void render_menu_restore_deferred(short horizontal, short vertical, unsigned short window_rows)
{
    s_pf_count=0u; /* The room restore supersedes the final pause packet. */
    VDP_setHorizontalScrollVSync(BG_A, horizontal);
    VDP_setHorizontalScrollVSync(BG_B, horizontal);
    VDP_setVerticalScrollVSync(BG_A, vertical);
    VDP_setVerticalScrollVSync(BG_B, vertical);
    s_menu_restore_rows = window_rows;
    s_menu_restore_pending = 1u;
}

void render_pause_frame_deferred(unsigned short sat_base, short vertical,
                                 unsigned short sprite_count)
{
    s_pf_base=sat_base;
    s_pf_vertical=vertical;
    /* SGDK applies scroll at the start of SYS_doVBlankProcess, before the
     * VDP's full-screen scroll latch. Our existing transfer flush follows
     * that call and publishes the matching SAT before sprite evaluation. */
    if (s_ps_pending!=1u) {
        VDP_setVerticalScrollVSync(BG_A,vertical);
        VDP_setVerticalScrollVSync(BG_B,vertical);
    }
    s_pf_count=sprite_count;
}

void render_pause_hscroll_deferred(short horizontal)
{
    VDP_setHorizontalScrollVSync(BG_A, horizontal);
    VDP_setHorizontalScrollVSync(BG_B, horizontal);
}

void render_pause_scene_recopy(void) { s_ps_pending = 1u; }

void render_pause_scene_cols(unsigned short *menu_col, unsigned short *room_col,
                             unsigned short *room_row)
{
    *menu_col = s_ps_col;
    *room_col = s_ps_room_col;
    *room_row = s_ps_room_row;
}

void render_pause_scene_deferred(unsigned short menu_col,
                                 unsigned short room_col, unsigned short room_row)
{
    s_ps_col = menu_col;
    s_ps_room_col = room_col;
    s_ps_room_row = room_row;
    s_ps_pending = 1u;
}

/* NES Z_05 UpdateMenuScrollDown/Up move one continuous nametable strip:
 * menu, status bar, then the frozen room. Copy the existing rendered cells
 * rather than reconstructing the room (which would lose cave text/doors).
 * Both background planes share this strip; Window must not cover it. */
static void pause_scene_flush(void)
{
    unsigned short row;
    const unsigned short dst = (unsigned short)(PLANE_A_BASE + s_ps_col * 2u);
    if (s_ps_pending==2u) {
        /* The frozen strip was copied last tick. SGDK has now published
         * its scroll at this VBlank; expose it with the matching SAT. */
        VDP_setWindowOnTop(0u);
        s_ps_pending=0u;
        return;
    }
    SYS_disableInts();
    for (row = 0u; row < 28u; ++row) {
        const unsigned short src = row < 7u
            ? (unsigned short)(VDP_getWindowAddress() + row * windowWidth * 2u)
            : (unsigned short)(PLANE_A_BASE +
                ((s_ps_room_row + row - 7u) & 63u) * 128u + s_ps_room_col * 2u);
        DMA_doVRamCopy(src, (unsigned short)(dst + (RENDER_PAUSE_HUD_STRIP_TOP/8u + row) * 128u), 64u, 1);
        DMA_waitCompletion();
    }
    render_set_autoinc_word();
    /* Keep the old viewport while copying. The 28 source-row DMA setups
     * can reach active display; switching here exposed a partly built strip
     * for one frame (T353 Q2 open001). Commit only at the next VBlank. */
    VDP_setHorizontalScrollVSync(BG_A,s_ps_col ? -256 : 0);
    VDP_setHorizontalScrollVSync(BG_B,s_ps_col ? -256 : 0);
    VDP_setVerticalScrollVSync(BG_A,s_pf_vertical);
    VDP_setVerticalScrollVSync(BG_B,s_pf_vertical);
    s_ps_pending = 2u;
    SYS_enableInts();
}

/* T-284: no frame buffers in RAM. Mask patterns/maps DMA directly from ROM.
 * BG_A/B share C000; snapshot at columns 32..63 leaves the room untouched.
 * Window replaces BG_A over all 28 rows, and its transparent hole shows BG_B.
 * Highest existing dynamic pattern is 1439; tables begin at tile 1536. */
/* Mask pixels use PAL3[4]: black in every gameplay sprite-palette load
 * (bg_palette.c). PAL3[15] is the T-317 pale-green rupee entry, and a
 * palette reload during the reveal turned the whole mask green. */
#define MASK_CRAM_SLOT 52u
static const unsigned long *s_tri_patterns;
static const unsigned short *s_tri_map;
static unsigned short s_tri_count, s_tri_color;
static short s_tri_h, s_tri_v;
static unsigned char s_tri_pending, s_mask_stride = 32u;
static unsigned short s_circle_priorities[5];

static void startup_triangle_upload(const unsigned long *patterns,
                                    const unsigned short *map, unsigned short count)
{
    VDP_loadTileData(patterns, 1440u, count, DMA);
    VDP_setTileMapDataRect(WINDOW, map, 0u, 0u, 32u, 28u, s_mask_stride, DMA);
    dma_stats_record((unsigned long)count * 32u + 1792u);
}

static void mask_scene_copy(short horizontal, short vertical)
{
    unsigned short row;
    const unsigned short col = (unsigned short)((-horizontal) >> 3) & 63u;
    const unsigned short room_row = (unsigned short)(7 + (vertical >> 3)) & 63u;
    const unsigned short first = col > 32u ? (unsigned short)(64u - col) : 32u;
    s_tri_h = horizontal;
    s_tri_v = vertical;
    s_tri_color = PAL_getColor(MASK_CRAM_SLOT);
    /* Entrances only fire at settled scroll origins (columns 0 or 32).
     * Put the snapshot in the opposite half, including after OW scrolling. */
    s_mask_col = (unsigned short)((col ^ 32u) & 32u);
    for (row = 0u; row < 28u; ++row) {
        const unsigned short dst = (unsigned short)(PLANE_A_BASE + row * 128u + s_mask_col * 2u);
        const unsigned short src = row < 7u
            ? (unsigned short)(VDP_getWindowAddress() + row * windowWidth * 2u)
            : (unsigned short)(PLANE_A_BASE + ((room_row + row - 7u) & 63u) * 128u + col * 2u);
        DMA_doVRamCopy(src, dst, row < 7u ? 64u : (unsigned short)(first * 2u), 1);
        DMA_waitCompletion();
        if (row >= 7u && first < 32u) {
            DMA_doVRamCopy((unsigned short)(src - col * 2u), (unsigned short)(dst + first * 2u),
                           (unsigned short)((32u - first) * 2u), 1);
            DMA_waitCompletion();
        }
    }
    /* A native NMI HUD transfer may already be queued for Window when the
     * mask takes its snapshot. Preserve its next-VBlank timing but retarget
     * it to the backing HUD, so mask upload cannot erase the update. */
    for (unsigned short i = 0u; i < s_pd_count; ++i) {
        const unsigned short base = VDP_getWindowAddress();
        const unsigned short offset = (unsigned short)(s_pd_addr[i] - base);
        const unsigned short r = (unsigned short)(offset >> (windowWidthSft + 1u));
        const unsigned short c = (unsigned short)((offset >> 1) & (windowWidth - 1u));
        if (s_pd_addr[i] >= base && r < 7u && c < 32u)
            s_pd_addr[i] = (unsigned short)(PLANE_A_BASE + r * 128u + s_mask_col * 2u + c * 2u);
    }
    s_mask_active = 1u;
}

static void mask_scene_activate(void)
{
    PAL_setColor(MASK_CRAM_SLOT, 0u);
    VDP_setHorizontalScroll(BG_B, s_mask_col ? -256 : 0);
    VDP_setVerticalScroll(BG_B, 0);
    VDP_setWindowOnTop(28u);
}

void render_startup_triangle_begin(short horizontal, short vertical,
                                   const unsigned long *patterns, const unsigned short *map)
{
    s_mask_stride = 32u;
    mask_scene_copy(horizontal,vertical);
    mask_scene_activate();
    startup_triangle_upload(patterns, map, 1u);
    s_tri_pending = 0u;
}

void render_startup_triangle_frame(const unsigned long *patterns,
                                   const unsigned short *map, unsigned short count)
{
    s_tri_patterns = patterns;
    s_tri_map = map;
    s_tri_count = count;
    s_mask_stride = 32u;
    s_tri_pending = 1u;
}

void render_startup_triangle_finish(void) { s_tri_pending = 2u; }

static void circle_sprites(unsigned char clip)
{
    unsigned short slot;
    if (clip) {
        for (slot = 0u; slot < 5u; ++slot) s_circle_priorities[slot] = 0u;
    }
    for (slot = 0u; slot < 80u; ++slot) {
        const unsigned short bit = (unsigned short)(1u << (slot & 15u));
        if (clip) {
            if (g_render_sat_cache[slot].attribut & 0x8000u) s_circle_priorities[slot >> 4] |= bit;
            g_render_sat_cache[slot].attribut &= 0x7fffu;
        } else if (s_circle_priorities[slot >> 4] & bit) g_render_sat_cache[slot].attribut |= 0x8000u;
    }
    VDP_updateSprites(80u,DMA);
}

void render_circle_frame(const unsigned long *patterns, const unsigned short *map,
                         unsigned short count)
{
    s_tri_patterns = patterns;
    s_tri_map = map;
    s_tri_count = count;
    s_mask_stride = 64u;
    /* Keep first activation queued when BeginWorld starts an iris and
     * advances its animation before the next VBlank. Activation owns
     * layer setup, sprite priorities and display enable (T-297). */
    if (s_tri_pending != 3u) s_tri_pending = 1u;
}

void render_circle_begin(short horizontal, short vertical, const unsigned long *patterns,
                         const unsigned short *map, unsigned short count)
{
    render_circle_frame(patterns,map,count);
    /* Copy into the invisible half while the original scene is still
     * displayed (or behind the closed iris). VRAM copy plus mask/SAT DMA
     * exceeded one VBlank when all were done during the layer switch. */
    mask_scene_copy(horizontal,vertical);
    s_tri_pending = 3u;
}

void render_circle_finish(unsigned char hold_black)
{
    s_circle_black_hold = hold_black;
    s_tri_pending = hold_black ? 4u : 5u;
}

void render_circle_clip_sprites(void)
{
    unsigned short slot;
    /* Animation republishes sprite attributes. Preserve the initial
     * restore bitmap; only reapply clipping to the new pose. */
    if (s_tri_pending==3u) return; /* Initial activation saves priorities. */
    for (slot=0u;slot<80u;++slot) g_render_sat_cache[slot].attribut &= 0x7fffu;
    VDP_updateSprites(80u,DMA_QUEUE);
}

static void startup_triangle_flush(void)
{
    unsigned short row;
    if (s_tri_pending == 3u) {
        circle_sprites(1u);
        startup_triangle_upload(s_tri_patterns,s_tri_map,s_tri_count);
        mask_scene_activate();
        s_circle_black_hold = 0u;
        VDP_setEnable(TRUE);
    }
    if (s_tri_pending == 1u) startup_triangle_upload(s_tri_patterns, s_tri_map, s_tri_count);
    else if (s_tri_pending == 2u || s_tri_pending == 4u || s_tri_pending == 5u) {
        if (s_tri_pending == 4u) VDP_setEnable(FALSE);
        for (row = 0u; row < 7u; ++row) {
            DMA_doVRamCopy((unsigned short)(PLANE_A_BASE + row * 128u + s_mask_col * 2u),
                           (unsigned short)(VDP_getWindowAddress() + row * windowWidth * 2u), 64u, 1);
            DMA_waitCompletion();
        }
        s_mask_active = 0u;
        PAL_setColor(MASK_CRAM_SLOT, s_tri_color);
        VDP_setWindowOnTop(7u);
        render_scene_scroll_set(s_tri_h, s_tri_v);
        if (s_tri_pending != 2u) circle_sprites(0u);
    }
    s_tri_pending = 0u;
}

static unsigned char s_wm_pending;
static unsigned short s_wm_src, s_wm_dst, s_wm_rows, s_wm_win_rows;
static unsigned char s_wm_bottom;

void render_window_move_deferred(unsigned short src_row, unsigned short dst_row,
                                 unsigned short rows, unsigned char bottom,
                                 unsigned short win_rows)
{
    s_wm_src = src_row;
    s_wm_dst = dst_row;
    s_wm_rows = rows;
    s_wm_bottom = bottom;
    s_wm_win_rows = win_rows;
    s_wm_pending = 1u;
}

static void window_move_flush(void)
{
    const unsigned short row_bytes = (unsigned short)(windowWidth * 2u);
    const unsigned short base = VDP_getWindowAddress();
    s_wm_pending = 0u;
    if (s_wm_rows) {
        SYS_disableInts();
        DMA_doVRamCopy((unsigned short)(base + s_wm_src * row_bytes),
                       (unsigned short)(base + s_wm_dst * row_bytes),
                       (unsigned short)(s_wm_rows * row_bytes), 1);
        DMA_waitCompletion();
        render_set_autoinc_word();
        SYS_enableInts();
    }
    if (s_wm_bottom) VDP_setWindowOnBottom(s_wm_win_rows);
    else             VDP_setWindowOnTop(s_wm_win_rows);
}

/* Open VSRAM write cursor at byte-offset slot*2.
 * Control word: 0x40000010 for slot 0; general form uses the same
 * slot*2 formula as CRAM but with VSRAM CD bits (0x40000010 base).
 * slot is the VSRAM word index (0..39). */
void render_vsram_open_write(unsigned short slot)
{
    FP_SYNC();
    unsigned long addr = (unsigned long)slot * 2u;
    render_set_autoinc_word();
    VDP_CTRL_LONG = 0x40000010UL
                  | ((addr & 0x3FFFu) << 16)
                  | ((addr >> 14) & 0x0003u);
}

/* Write one word at the open VSRAM cursor. */
void render_vsram_write_word(unsigned short value)
{
    VDP_DATA_WORD = value;
}

/* Fill tile_count nametable words at plane_base with fill_word.
 * Opens VRAM at plane_base then streams fill_word tile_count times. */
void render_plane_fill(unsigned short plane_base, unsigned short fill_word,
                       unsigned short tile_count)
{
    /* T-125: 16 cells per step as 8 long writes (a long data-port write
     * is two word writes at the auto-increment); a full 64x64 plane was
     * ~12k 68000 instructions, most of the pause-open frame freeze. */
    const unsigned long fill2 = ((unsigned long)fill_word << 16) | fill_word;
    volatile unsigned long *const port = (volatile unsigned long *)0xC00000;
    render_vram_open_write(plane_base);
    while (tile_count >= 16u) {
        *port = fill2; *port = fill2; *port = fill2; *port = fill2;
        *port = fill2; *port = fill2; *port = fill2; *port = fill2;
        tile_count = (unsigned short)(tile_count - 16u);
    }
    while (tile_count--) VDP_DATA_WORD = fill_word;
}

/* Write count cells into row of Plane A using the active mode stride. */
void render_plane_a_write_row(unsigned short row, const unsigned short *cells,
                              unsigned short count)
{
    unsigned short addr = (unsigned short)(PLANE_A_BASE + row * s_plane_row_stride_bytes);
    render_vram_open_write(addr);
    while (count--) VDP_DATA_WORD = *cells++;
}

/* T-118: write count cells down Plane A column col starting at row,
 * wrapping at plane_rows. One VDP address set per contiguous run with
 * auto-increment = plane row stride (room column fills were setting the
 * address and multiplying the row stride for every tile). Interrupts are
 * masked per run: the VBlank handler's DMA queue rewrites the VDP address
 * and auto-increment. */
void render_plane_a_write_col(unsigned short col, unsigned short row,
                              const unsigned short *cells, unsigned short count,
                              unsigned short plane_rows)
{
    FP_SYNC();
    const unsigned short stride = s_plane_row_stride_bytes;
    while (count) {
        unsigned short run = (unsigned short)(plane_rows - row);
        unsigned short addr;
        if (run > count) run = count;
        addr = (unsigned short)(PLANE_A_BASE + row * stride + col * 2u);
        count = (unsigned short)(count - run);
        SYS_disableInts();
        VDP_CTRL_WORD = (unsigned short)(0x8F00u | (stride & 0xFFu));
        VDP_CTRL_LONG = 0x40000000UL
                      | ((unsigned long)(addr & 0x3FFFu) << 16)
                      | ((addr >> 14) & 0x0003u);
        /* T-172: unrolled (room loads stream ~700 cells this way). */
        while (run >= 4u) {
            VDP_DATA_WORD = cells[0]; VDP_DATA_WORD = cells[1];
            VDP_DATA_WORD = cells[2]; VDP_DATA_WORD = cells[3];
            cells += 4;
            run = (unsigned short)(run - 4u);
        }
        while (run--) VDP_DATA_WORD = *cells++;
        render_set_autoinc_word();
        SYS_enableInts();
        row = 0u;
    }
}

void render_plane_a_write_run(unsigned short col, unsigned short row,
                              const unsigned short *cells, unsigned short count)
{
    FP_SYNC();
    const unsigned short addr = (unsigned short)(PLANE_A_BASE +
        row * s_plane_row_stride_bytes + col * 2u);
    volatile unsigned long *const port = (volatile unsigned long *)0xC00000;
    const unsigned long *src = (const unsigned long *)(const void *)cells;
    SYS_disableInts();
    render_set_autoinc_word();
    VDP_CTRL_LONG = 0x40000000UL
                  | ((unsigned long)(addr & 0x3FFFu) << 16)
                  | ((addr >> 14) & 0x0003u);
    while (count >= 8u) {
        port[0] = src[0]; port[0] = src[1]; port[0] = src[2]; port[0] = src[3];
        src += 4;
        count = (unsigned short)(count - 8u);
    }
    while (count >= 2u) {
        port[0] = *src++;
        count = (unsigned short)(count - 2u);
    }
    if (count) VDP_DATA_WORD = *(const unsigned short *)(const void *)src;
    SYS_enableInts();
}

void render_plane_a_write_col_strided(unsigned short col, unsigned short row,
                                      const unsigned short *cells,
                                      unsigned short count,
                                      unsigned short plane_rows,
                                      unsigned short src_stride)
{
    FP_SYNC();
    const unsigned short stride = s_plane_row_stride_bytes;
    while (count) {
        unsigned short run = (unsigned short)(plane_rows - row);
        unsigned short addr;
        if (run > count) run = count;
        addr = (unsigned short)(PLANE_A_BASE + row * stride + col * 2u);
        count = (unsigned short)(count - run);
        SYS_disableInts();
        VDP_CTRL_WORD = (unsigned short)(0x8F00u | (stride & 0xFFu));
        VDP_CTRL_LONG = 0x40000000UL
                      | ((unsigned long)(addr & 0x3FFFu) << 16)
                      | ((addr >> 14) & 0x0003u);
        while (run--) {
            VDP_DATA_WORD = *cells;
            cells += src_stride;
        }
        render_set_autoinc_word();
        SYS_enableInts();
        row = 0u;
    }
}

void render_plane_clear_full_rows(unsigned char plane_b, unsigned short row,
                                  unsigned short rows, unsigned short width)
{
    FP_SYNC();
    const unsigned short addr = (unsigned short)(
        (plane_b ? PLANE_B_BASE : PLANE_A_BASE) + row * s_plane_row_stride_bytes);
    const unsigned long len = (unsigned long)rows * s_plane_row_stride_bytes;
    if (width * 2u != s_plane_row_stride_bytes || len == 0u || len > 0xFFFFu) {
        while (rows--) render_plane_fill_row(plane_b, 0u, row++, width, 0u);
        return;
    }
    /* T-172: one VDP fill instead of a CPU loop per row (room loads clear
     * ~40 gutter rows). Fill byte 0 = cells 0. */
    SYS_disableInts();
    DMA_doVRamFill(addr, (unsigned short)len, 0u, 1);
    DMA_waitCompletion();
    render_set_autoinc_word();
    SYS_enableInts();
}

void render_plane_fill_row(unsigned char plane_b, unsigned short col,
                           unsigned short row, unsigned short count,
                           unsigned short word)
{
    FP_SYNC();
    const unsigned short addr = (unsigned short)(
        (plane_b ? PLANE_B_BASE : PLANE_A_BASE) +
        row * s_plane_row_stride_bytes + col * 2u);
    SYS_disableInts();
    render_set_autoinc_word();
    VDP_CTRL_LONG = 0x40000000UL
                  | ((unsigned long)(addr & 0x3FFFu) << 16)
                  | ((addr >> 14) & 0x0003u);
    {
        /* Long writes, 8 cells a step (room loads clear ~3.4k cells). */
        const unsigned long word2 = ((unsigned long)word << 16) | word;
        volatile unsigned long *const port = (volatile unsigned long *)0xC00000;
        while (count >= 8u) {
            *port = word2; *port = word2; *port = word2; *port = word2;
            count = (unsigned short)(count - 8u);
        }
    }
    while (count--) VDP_DATA_WORD = word;
    SYS_enableInts();
}

unsigned char render_plane_a_queue_row(unsigned short row, unsigned short col,
                                       const unsigned short *cells,
                                       unsigned short count)
{
    const unsigned short addr = (unsigned short)(PLANE_A_BASE +
        row * s_plane_row_stride_bytes + col * 2u);
    return DMA_queueDmaFast(DMA_VRAM, (void *)cells, addr, count, 2) ? 1u : 0u;
}

/* Native MP pose staging. SGDK copies the caller's bytes before returning;
 * the queued DMA reads its managed buffer, never a returned stack frame. */
unsigned char render_chr_queue_copy(unsigned short vram_addr,
                                     const unsigned char *src,
                                     unsigned short byte_count)
{
    if (byte_count == 0u) return 1u;
    if (src == 0 || ((vram_addr | byte_count) & 1u) != 0u) return 0u;
    if (!DMA_copyAndQueueDma(DMA_VRAM, (void *)src, vram_addr,
                            (unsigned short)(byte_count >> 1), 2)) return 0u;
    dma_stats_record((unsigned long)byte_count);
    return 1u;
}

unsigned char render_vram_queue_words(unsigned short vram_addr,
                                      const unsigned short *src,
                                      unsigned short word_count)
{
    dma_stats_record((unsigned long)word_count * 2u);
    return DMA_queueDmaFast(DMA_VRAM, (void *)src, vram_addr, word_count, 2) ? 1u : 0u;
}

void render_vram_read_run(unsigned short vram_addr, unsigned short *dst,
                          unsigned short count)
{
    FP_SYNC();
    SYS_disableInts();
    render_set_autoinc_word();
    VDP_CTRL_LONG = 0x00000000UL
                  | ((unsigned long)(vram_addr & 0x3FFFu) << 16)
                  | ((unsigned long)(vram_addr >> 14) & 0x0003u);
    /* T-172: two words per long read of the data port (68000 long
     * accesses need only word alignment). */
    {
        volatile unsigned long *const port = (volatile unsigned long *)0xC00000;
        unsigned long *d = (unsigned long *)(void *)dst;
        while (count >= 8u) {
            d[0] = *port; d[1] = *port; d[2] = *port; d[3] = *port;
            d += 4;
            count = (unsigned short)(count - 8u);
        }
        while (count >= 2u) {
            *d++ = *port;
            count = (unsigned short)(count - 2u);
        }
        dst = (unsigned short *)(void *)d;
    }
    if (count) *dst = VDP_DATA_WORD;
    SYS_enableInts();
}

/* ---- Phase F5 FS frontend cutover primitives ---- */

/* Open CRAM write cursor at a raw byte address.
 * Genesis CRAM is byte-addressed; palette N starts at byte N*32.
 * Caller passes byte_addr directly (0, 32, 64, 96 for palettes 0..3).
 * Same CD encoding as render_cram_open_write but skips the *2 step. */
void render_cram_open_write_byte(unsigned short byte_addr)
{
    FP_SYNC();
    unsigned long addr = (unsigned long)byte_addr;
    render_set_autoinc_word();
    VDP_CTRL_LONG = 0xC0000000UL
                  | ((addr & 0x3FFFu) << 16)
                  | ((addr >> 14) & 0x0003u);
}

/* Write one complete SAT entry at slot entry.
 * SAT VRAM address = sat_base + entry * 8.
 * Streams 4 words: y, size_link, tile_attr, x (Genesis SAT layout). */
void render_sat_write(unsigned short sat_base, unsigned char entry,
                      unsigned short y, unsigned short size_link,
                      unsigned short tile_attr, unsigned short x)
{
    FP_SYNC();
    unsigned short addr = (unsigned short)(sat_base + (unsigned short)entry * 8u);
    VDP_CTRL_LONG = 0x40000000UL
                  | ((unsigned long)(addr & 0x3FFFu) << 16)
                  | ((addr >> 14) & 0x0003u);
    VDP_DATA_WORD = y;
    VDP_DATA_WORD = size_link;
    VDP_DATA_WORD = tile_attr;
    VDP_DATA_WORD = x;
}

/* Zero 16 words (one 4bpp tile = 32 bytes) at vram_addr.
 * Used to blank VRAM tile 0 so cells referencing it render transparent. */
void render_vram_write_zero_tile(unsigned short vram_addr)
{
    render_vram_open_write(vram_addr);
    unsigned short i;
    for (i = 0; i < 16u; i++) VDP_DATA_WORD = 0;
}

/* Genesis ROM bank-window load. Wraps the asm primitive
 * `c_copy_bank_to_window` (which itself wraps `_copy_bank_to_window`
 * with the C calling convention).
 *
 * Why this exists: src/game/ native code can't call c_-prefixed
 * shims per CLAUDE.md rule "no transpile-bridge shims (z01_/z07_/c_/
 * ...) in src/game/". This wrapper is in src/sgdk_adapter/ — the
 * Genesis platform layer — so callers in src/game/ get a clean
 * `render_bank_window_load(bank)` API without naming a c_ shim.
 *
 * Per debate 007 synthesis option D resolution: bank-window cache
 * is Genesis-native ROM access (NOT NES MMC1 emulation). The c_
 * prefix on c_copy_bank_to_window is misleading nomenclature —
 * functional reality is "Genesis cartridge ROM bank reader." */
extern void c_copy_bank_to_window(unsigned int bank);

void render_bank_window_load(unsigned char bank)
{
    c_copy_bank_to_window((unsigned int)bank);
}

/* Phase Q v2 public getters (storage + dma_stats_record helper at top
 * of file so every upload primitive sees the inline accumulator). */
void render_dma_stats_get(render_dma_stats_t *out)
{
    if (!out) return;
    out->current_frame_bytes = s_dma_current_frame_bytes;
    out->peak_frame_bytes    = s_dma_peak_frame_bytes;
    out->total_uploads       = s_dma_total_uploads;
}

void render_dma_stats_reset(void)
{
    s_dma_current_frame_bytes = 0UL;
    s_dma_peak_frame_bytes    = 0UL;
    s_dma_total_uploads       = 0UL;
}

void render_dma_stats_frame_end(void)
{
    if (s_dma_current_frame_bytes > s_dma_peak_frame_bytes) {
        s_dma_peak_frame_bytes = s_dma_current_frame_bytes;
    }
    s_dma_current_frame_bytes = 0UL;
}

/* T172: read through the pinned SGDK VDP primitive, not debugger bus peeks.
 * $01FC is unused probe scratch beside the existing $01FD..$01FF samples;
 * no new .bss, heap or gameplay state. Called after mandatory blank work. */
void render_vblank_work_end(void)
{
    F_ram_01FC_R = (unsigned char)GET_VCOUNTER;
}

/* T-393: nothing waits for render_plane_defer_flush (frame pipeline gate). */
unsigned char render_present_idle(void)
{
    return (unsigned char)(s_pd_count == 0u && !s_wm_pending && !s_ps_pending &&
                           s_pf_count == 0u && !s_menu_restore_pending &&
                           s_tri_pending == 0u);
}
