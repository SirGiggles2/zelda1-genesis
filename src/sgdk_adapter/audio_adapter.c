/*
 * audio_adapter.c — bridge between owned game code and SGDK XGM audio.
 *
 * Music path forwards to the legacy music_play / music_tick in
 * src/audio_driver.asm (FM driver). SFX path is now wired to the SGDK
 * XGM (Doppler) Z80 driver: 4 PCM channels mixed at 14 kHz, with the 7
 * NES DMC samples ripped from the stock ROM registered as XGM SFX
 * sample IDs 64..70 (XGM reserves 1..63 for music).
 */

#include "audio_adapter.h"
#include "sfx_pcm.h"
#include "../../data/audio/sfx_pcm_remix_recorder.h"
#include "../../data/audio/sfx_pcm_tunes.h"   /* NES square tunes: Tune0/Tune1 */
#include "../../data/audio/sfx_pcm_noise.h"   /* NES noise effects: sword/arrow/flame/bomb/sea */
#include "../../data/audio/sfx_pcm_stairs.h"  /* NES cave stairs SFX (#8 / XGM id 71), synth */
#include "platform_abi.h"   /* nes_ram (A4-pinned) for probe sentinels */
#include "../../data/audio_music/ow_theme_xgm.h"
#include "../../data/audio_music/uw_theme_xgm.h"
#include "../../data/audio_music/uw_theme_cyberdeous_xgm.h"
extern const unsigned char post_ganon_lullaby_xgm[];
#include "../../data/audio_music/master_sword_fanfare_xgm.h"
#include "../game/options/options_consumer.h"
#include "../game/options/options_state.h"
#include "../game/options/options_runtime.h"
#include "../state/game_profile.h"
#include "redux_music.h"
#include "../game/gauntlet/gauntlet_runtime.h"
#include <z80_ctrl.h>
#include <snd/sound.h>
#include <snd/xgm.h>

extern void music_play(unsigned char song_bitmap);
extern void music_tick(void);
extern void music_silence(void);

/* Driver storage is linker-owned; fixed low-RAM addresses collide with C BSS.
 * Native RAM base follows platform_abi (A4 Debug or pointer engine). */
/* aligned(4): audio_driver.asm clears these with clr.w/clr.l and keeps a
 * 32-bit script pointer at m_script_ptr (+$08); 68000 word/long access to
 * an odd address is an address-error exception. */
volatile unsigned char audio_apu_shadow[0x16] __attribute__((aligned(4)));
volatile unsigned char *audio_native_ram_base = 0;

/* Legacy 68k music player state (asm MUSIC_BASE, $40 bytes) and DMC
 * register shadows (asm DMC_BASE, $10 bytes). Previously fixed at
 * $FFE000/$FFE100, which is nes_ram[$6000]/[$6100] under the $FF8000 A4
 * base: NES SaveRAM (save image slot 0, WorldFlags0). A Mode $0D save
 * wrote magic $5A/$A5 into m_song/m_song_req and cleared xgm_owns_chip
 * (T-094, probe_music_sram_overlap.lua). Linker-owned storage now. */
volatile unsigned char audio_music_state[0x40] __attribute__((aligned(4)));
volatile unsigned char audio_dmc_state[0x10] __attribute__((aligned(4)));

static u8 xgm_initialized = 0;
static u8 s_current_xgm_song = 0;
static const u8 *s_current_xgm_blob;
static u8 s_resume_xgm_song = 0;
static u16 s_nes_song_frames = 0;
static u32 s_music_loop_target = 0;
static u8 sfx_next_channel = 0;  /* round-robin index 0..2 → CH2..CH4 */
static u8 s_pcm_ids[4];          /* latest requested sample on each PCM channel */

/* XGM-driver song ownership flag, shared with src/audio_driver.asm's
 * music_tick (label `xgm_owns_chip` at MUSIC_BASE+$2C).
 * Writing this from C is sufficient — the asm gate reads the same byte.
 * When 1, the XGM Z80 driver is playing a VGM/XGM song (currently the
 * OW theme blob) and owns FM ch1-5 + PSG. The legacy 68k FM driver MUST
 * NOT tick while this is set, or its tick_sq1 writes will race the
 * Z80's chip accesses. Cleared when XGM_stopPlay hands ownership back. */
static volatile u8 * const xgm_owns_chip_ptr = &audio_music_state[0x2C];
static volatile u8 * const music_song_ptr = &audio_music_state[0x00];
static volatile u8 * const music_song_req_ptr = &audio_music_state[0x01];

#define SONG_OW_BITMAP  0x01u
#define SONG_UW_BITMAP  0x40u
/* T-315 Remix fanfare: native id outside the NES song bitmaps/$03, so no
 * SongRequest mailbox or xgm_blob_for_song lookup can select it. */
#define SONG_MASTER_SWORD 0x0Bu

#ifdef ZELDA_LOCAL_MUSIC
/* Your own VGMs (tools/converter/local_music.py, build.py --music): a song
 * request with a file here plays it on the XGM driver. Local builds only. */
#include "local_music.h"
static const u8 *local_blob(unsigned char song)
{
    for (u8 i = 0; i < local_music_count; i++)
        if (local_music[i].song == song) return local_music[i].xgm;
    return 0;
}
#endif

#ifdef ZELDA_NES_MUSIC
#include "nes_music.h"
static const local_song_t *nes_song(unsigned char song)
{
    for (u8 i = 0; i < nes_music_count; i++)
        if (nes_music[i].song == song) return &nes_music[i];
    return 0;
}
#endif

/* T-351: stable saved catalog IDs. Source event durations remain owned by
 * NES request IDs even when a different melody plays. Original bypasses
 * these per-file Remix preferences. */
const char *audio_music_choice_name(unsigned char track)
{
    static const char *const names[OPTIONS_MUSIC_TRACK_COUNT] = {
        "DEFAULT", "INGLEBARD OVERWORLD", "INGLEBARD DUNGEON", "CYBERDEOUS DUNGEON",
        "REDUX OVERWORLD", "REDUX ZELDA DUNGEON", "REDUX A NEW LIGHT",
        "REDUX PERILS", "REDUX TRIFORCE POWER", "REDUX LEVEL NINE",
        "REDUX GANON", "REDUX TRIFORCE GET", "REDUX ZELDA RESCUED",
        "REDUX ITEM GET", "REDUX ENDING", "REDUX TITLE", "ZELDAS LULLABY FINAL"
    };
    return names[track < OPTIONS_MUSIC_TRACK_COUNT ? track : 0u];
}

#define AREA_CHOICE_LAST 16u   /* audio_music_choice_name 1..16 */
#ifdef ZELDA_NES_MUSIC
/* n-th looping NES-port song (one-shot jingles would end in silence). */
static const local_song_t *area_nes_song(unsigned char n)
{
    for (u8 i = 0; i < nes_music_count; i++)
        if (nes_music[i].looping && n-- == 0u) return &nes_music[i];
    return 0;
}
#endif

unsigned char audio_area_song_count(void)
{
    unsigned char n = AREA_CHOICE_LAST;
#ifdef ZELDA_NES_MUSIC
    while (area_nes_song((unsigned char)(n - AREA_CHOICE_LAST))) ++n;
#endif
    return n;
}

const char *audio_area_song_name(unsigned char track)
{
    if (track >= 1u && track <= AREA_CHOICE_LAST) return audio_music_choice_name(track);
#ifdef ZELDA_NES_MUSIC
    if (track > AREA_CHOICE_LAST) {
        const local_song_t *e = area_nes_song((unsigned char)(track - AREA_CHOICE_LAST - 1u));
        if (e) switch (e->song) {
        case 0x01u: return "NES OVERWORLD";
        case 0x10u: return "NES ENDING";
        case 0x20u: return "NES LEVEL NINE";
        case 0x80u: return "NES TITLE";
        default: return "NES MUSIC";
        }
    }
#endif
    return "";
}

unsigned char audio_area_nes_track(unsigned char song)
{
#ifdef ZELDA_NES_MUSIC
    const local_song_t *e;
    for (u8 n = 0; (e = area_nes_song(n)); n++)
        if (e->song == song) return (unsigned char)(AREA_CHOICE_LAST + 1u + n);
#else
    (void)song;
#endif
    return 0u;
}

static unsigned char music_choice_for_song(unsigned char song)
{
    if (!game_profile_is_remix() || !song || song==0x80u) return 0u;
    if (song==1u) {
        unsigned char choice=options_music_get(1u);
        return choice==4u ? 4u : 1u;
    }
    if (song==0x40u || song==0x20u) {
        /* Gauntlet pause-menu song (0 outside a run). */
        unsigned char gg=gg_music_track();
        if (gg) return gg;
        return options_dungeon_music_track(F_ram_0010);
    }
    return 0u;
}

static const u8 *xgm_blob_for_song(unsigned char song)
{
    unsigned char resolved = song;
    /* A level-9 request has its own generated tune; a user can override
     * that tune specifically or override the requested dungeon song. */
    if (song == SONG_UW_BITMAP && F_ram_0010 == 9u) resolved = 0x20u;
    {
        unsigned char choice = music_choice_for_song(resolved);
        if (choice == 1u) return ow_theme_xgm;
        if (choice == 2u) return uw_theme_xgm;
        if (choice == 3u) return uw_theme_cyberdeous_xgm;
        if (choice >= 4u && choice <= 15u) return redux_music[choice-4u].xgm;
        if (choice == 16u) return post_ganon_lullaby_xgm;
#ifdef ZELDA_NES_MUSIC
        if (choice > AREA_CHOICE_LAST) {
            const local_song_t *e = area_nes_song((unsigned char)(choice - AREA_CHOICE_LAST - 1u));
            if (e) return e->xgm;
        }
#endif
    }
    if (song == 0x03u) return post_ganon_lullaby_xgm;
#ifdef ZELDA_LOCAL_MUSIC
    {
        const u8 *b;
        /* Level 9 has its own song ($20, LevelSongIds) where the dungeon
         * dispatcher asks for $40. */
        if ((b = local_blob(resolved)))
            return b;
        if ((b = local_blob(song))) return b;
    }
#endif
#ifdef ZELDA_NES_MUSIC
    {
        const local_song_t *entry = nes_song(resolved);
        if (entry) return entry->xgm;
    }
#endif
    if (song == SONG_OW_BITMAP) return ow_theme_xgm;
    if (song == SONG_UW_BITMAP)
        /* Options > UW MUSIC: Inglebard (default) or Cyberdeous. */
        return (options_consumer_get_uw_music() == OPTIONS_UWMUSIC_CYBERDEOUS)
               ? uw_theme_cyberdeous_xgm : uw_theme_xgm;
    return 0;
}

void audio_xgm_init(void)
{
    audio_native_ram_base = nes_ram; /* native_ram bulk:image_ptr */
    if (xgm_initialized) return;
    xgm_initialized = 1;

    Z80_loadDriver(Z80_DRIVER_XGM, 1);

    for (u8 i = 0; i < SFX_PCM_COUNT; i++) {
        XGM_setPCM(sfx_pcm_table[i].id,
                   sfx_pcm_table[i].data,
                   sfx_pcm_table[i].len);
    }
    /* SFX #8 = NES cave stairs (XGM id 71 = SFX_PCM_ID_BASE + 7), synthesized
     * separately from the DMC bank (it is an APU-noise sound, not a sample). */
    XGM_setPCM(SFX_PCM_STAIRS_ID, sfx_pcm_stairs, SFX_PCM_STAIRS_LEN);
    /* SFX #9..#13 = the other NES noise effects (EffectRequest bits 0, 1,
     * 2, 4, 5), XGM ids 72..76 (tools/audio/synth_noise_sfx.py). */
    XGM_setPCM(SFX_PCM_SWORD_ID, sfx_pcm_sword, SFX_PCM_SWORD_LEN);
    XGM_setPCM(SFX_PCM_ARROW_ID, sfx_pcm_arrow, SFX_PCM_ARROW_LEN);
    XGM_setPCM(SFX_PCM_FLAME_ID, sfx_pcm_flame, SFX_PCM_FLAME_LEN);
    XGM_setPCM(SFX_PCM_BOMB_ID,  sfx_pcm_bomb,  SFX_PCM_BOMB_LEN);
    XGM_setPCM(SFX_PCM_SEA_ID,   sfx_pcm_sea,   SFX_PCM_SEA_LEN);
    /* NES square-channel tunes (tools/audio/synth_square_sfx.py): ids
     * 77..91 = Tune0 bits 0..6, Tune1 bits 0..7. */
    for (u8 i = 0; i < SFX_PCM_TUNE_COUNT; i++)
        XGM_setPCM((u8)(SFX_PCM_TUNE_FIRST_ID + i), sfx_pcm_tune_data[i],
                   sfx_pcm_tune_len[i]);
    XGM_setPCM(SFX_PCM_REMIX_RECORDER_ID, sfx_pcm_remix_recorder,
               sfx_pcm_remix_recorder_len);
}

/* T-127: play PCM `id` on XGM PCM channel `ch` (1..4) with priority `prio`
 * (0..15; a sample only replaces one of equal or lower priority). Used by
 * src/game/audio/audio_requests.c, which gives each NES sound source its own
 * channel: DMC samples 2, noise effects 3, square tunes 4. */
unsigned char  g_audio_pcm_last;
unsigned short g_audio_pcm_calls;

void audio_pcm_play(unsigned char id, unsigned char prio, unsigned char ch)
{
    if (!xgm_initialized) audio_xgm_init();
    if (ch < 1u || ch > 4u) return;
    XGM_startPlayPCM(id, prio, (SoundPCMChannel)(SOUND_PCM_CH1 + (ch - 1u)));
    s_pcm_ids[ch - 1u] = id;
    /* Probe counters (read from the 68K RAM dump by symbol). */
    g_audio_pcm_last = id;
    g_audio_pcm_calls++;
}

void audio_pcm_stop(unsigned char id, unsigned char ch)
{
    if (!xgm_initialized || ch < 1u || ch > 4u) return;
    if (s_pcm_ids[ch - 1u] != id) return;
    XGM_stopPlayPCM((SoundPCMChannel)(SOUND_PCM_CH1 + (ch - 1u)));
    s_pcm_ids[ch - 1u] = 0u;
}

/* T-294 D1: NES source Z_02.asm:InitDemoSubphasePlayTitleSong / SongScriptDemo0;
 * drained C audio_music_play/audio_tick_vblank; coverage PARTIAL(driver bridge),
 * stance EXTEND. The generated NES title loops at frame4800, loop_frame0.
 * XGM owns its clock; the legacy signal is in linker-owned state, never SRAM. */
void audio_music_loop_arm(void)
{
    audio_music_state[0x2Bu] = 0u;
    s_music_loop_target = 0u;
#ifdef ZELDA_NES_MUSIC
    if (*xgm_owns_chip_ptr) {
        const local_song_t *entry = nes_song(s_current_xgm_song);
        /* A custom local track must not inherit the generated title's timing. */
        if (entry && entry->looping && entry->frames &&
            entry->xgm == xgm_blob_for_song(s_current_xgm_song)) {
            u32 elapsed = XGM_getElapsed();
            s_music_loop_target = (elapsed / entry->frames + 1u) * entry->frames;
        }
    }
#endif
}

unsigned char audio_music_loop_pending(void)
{
    if (*xgm_owns_chip_ptr && s_music_loop_target &&
        XGM_getElapsed() >= s_music_loop_target) {
        s_music_loop_target = 0u;
        audio_music_state[0x2Bu] = 1u;
    }
    return audio_music_state[0x2Bu] != 0u;
}

void audio_music_play(unsigned char song)
{
    /* T-349: the post-Ganon arrangement spans room-entry area requests.
     * Explicit silence, death and Zelda's $06 cue retain their owners. */
    if (s_current_xgm_song == 0x03u &&
        (song == SONG_OW_BITMAP || song == SONG_UW_BITMAP || song == 0x20u))
        return;
    const u8 *xgm_song = xgm_blob_for_song(song);

    /* NES Tune0Request bit 7 silences the song. Stopping XGM releases
     * the chip for cave event tunes; key-off also clears legacy voices. */
    if (song == 0u) {
        s_music_loop_target = 0u;
        audio_music_state[0x2Bu] = 0u;
        if (*xgm_owns_chip_ptr) XGM_stopPlay();
        *xgm_owns_chip_ptr = 0u;
        s_current_xgm_song = 0u;
        s_resume_xgm_song = 0u;
        s_nes_song_frames = 0u;
        if (audio_native_ram_base) audio_native_ram_base[0x0609u] = 0u;
        *music_song_req_ptr = 0u;
        music_silence();
        return;
    }

    /* OW and UW route through SGDK's XGM Z80 driver. The checked-in
     * ow_theme_xgm.c and uw_theme_xgm.c arrays are compiled XGC-style
     * blobs produced by xgmtool from the source VGMs. */
    if (xgm_song) {
        if (!xgm_initialized) audio_xgm_init();

        /* Keep legacy debug/probe song cells coherent even while the
         * legacy tick is gated off and cannot consume m_song_req itself. */
        *music_song_ptr = song;
        *music_song_req_ptr = 0;

        if (!*xgm_owns_chip_ptr || s_current_xgm_song != song || s_current_xgm_blob != xgm_song) {
            s_music_loop_target = 0u;
            audio_music_state[0x2Bu] = 0u;
            /* XGM_startPlay
             * replaces the playing track itself; a stop right before it
             * made the next track silent (first switch after the OW). */
            if (song == 0x08u || song == 0x04u) {
                if (s_current_xgm_song == SONG_OW_BITMAP ||
                    s_current_xgm_song == SONG_UW_BITMAP || s_current_xgm_song == 0x20u)
                    s_resume_xgm_song = s_current_xgm_song;
            } else {
                s_resume_xgm_song = 0u;
            }
            s_nes_song_frames = 0u;
#ifdef ZELDA_NES_MUSIC
            {
                const local_song_t *entry = nes_song(song);
                if (song != 0x03u && entry && !entry->looping) s_nes_song_frames = entry->frames;
            }
#endif
            if (audio_native_ram_base) audio_native_ram_base[0x0609u] = song;
            *xgm_owns_chip_ptr = 1;       /* gate legacy music_tick BEFORE Z80 starts */
            XGM_startPlay(xgm_song);
            s_current_xgm_song = song;
            s_current_xgm_blob = xgm_song;
        }
        return;
    }

    /* Non-OW song: hand chip ownership back to legacy FM driver. */
    if (*xgm_owns_chip_ptr) {
        XGM_stopPlay();
        *xgm_owns_chip_ptr = 0;
        s_current_xgm_song = 0;
    }
    s_resume_xgm_song = 0u;
    s_nes_song_frames = 0u;
    s_music_loop_target = 0u;
    audio_music_state[0x2Bu] = 0u;
    music_play(song);
}

/* Gauntlet pause-menu song change: a dungeon stream that owns XGM restarts
 * on the newly resolved blob (audio_music_play compares blobs). Event tunes
 * keep playing; their resume re-resolves the dungeon song when they end. */
void audio_music_refresh_area(void)
{
    if (*xgm_owns_chip_ptr &&
        (s_current_xgm_song == SONG_UW_BITMAP || s_current_xgm_song == 0x20u))
        audio_music_play(s_current_xgm_song);
}

/* T-315 Remix Master Sword reveal. Source: custom cue, no NES song.
 * Drained C: audio_music_play's item/Triforce one-shot continuation.
 * Coverage: Remix event music only. Stance: EXTEND that continuation.
 * Resume target: the area stream that owns XGM (OW/UW/L9/post-Ganon
 * Lullaby), or the area a playing pickup jingle was already going to
 * resume. audio_tick_vblank counts MASTER_SWORD_FANFARE_FRAMES (the full
 * stream incl. release tail) and resumes only in normal play (mode $05);
 * an area/silence request meanwhile cancels the continuation as for a
 * pickup. A pickup started during the fanfare keeps this resume target. */
void audio_music_play_master_sword(void)
{
    u8 resume = 0u;
    if (*xgm_owns_chip_ptr) {
        u8 cur = s_current_xgm_song;
        if (cur == SONG_OW_BITMAP || cur == SONG_UW_BITMAP || cur == 0x20u || cur == 0x03u)
            resume = cur;
        else if (cur == 0x08u || cur == 0x04u || cur == SONG_MASTER_SWORD)
            resume = s_resume_xgm_song;
    }
    if (!xgm_initialized) audio_xgm_init();
    s_music_loop_target = 0u;
    audio_music_state[0x2Bu] = 0u;
    *music_song_ptr = SONG_MASTER_SWORD;
    *music_song_req_ptr = 0u;
    if (audio_native_ram_base) audio_native_ram_base[0x0609u] = SONG_MASTER_SWORD;
    *xgm_owns_chip_ptr = 1u;          /* gate legacy music_tick BEFORE Z80 starts */
    XGM_startPlay(master_sword_fanfare_xgm);
    s_current_xgm_song = SONG_MASTER_SWORD;
    s_current_xgm_blob = master_sword_fanfare_xgm;
    s_resume_xgm_song = resume;
    s_nes_song_frames = MASTER_SWORD_FANFARE_FRAMES;
}

/* T-272: all compiled versions are independently playable, including
 * built-in arrangements that generated NES/local routing can override.
 * Order: three arrangements, the twelve Redux bank tracks (saved choice
 * IDs 4..15), the custom Lullaby (choice 16), the T-315 Master Sword
 * fanfare (sound test only, no music choice), then the NES port. */
#define SOUND_TEST_REDUX_FIRST 3u
#define SOUND_TEST_LULLABY (SOUND_TEST_REDUX_FIRST+12u)
#define SOUND_TEST_MASTER_SWORD (SOUND_TEST_LULLABY+1u)
#define SOUND_TEST_FIXED (SOUND_TEST_MASTER_SWORD+1u)
static const char *sound_test_song_name(unsigned char song) {
    switch (song) {
    case 0x80u: return "TITLE";
    case 1u: return "OVERWORLD";
    case 0x40u: return "DUNGEON";
    case 0x20u: return "LEVEL 9";
    case 2u: return "GANON";
    case 4u: return "LEVEL CLEARED";
    case 6u: return "ZELDA RESCUED";
    case 8u: return "ITEM GET";
    case 0x10u: return "ORIGINAL ENDING";
    default: return "MUSIC";
    }
}
unsigned char audio_sound_test_count(void) {
    unsigned char n=SOUND_TEST_FIXED;
#ifdef ZELDA_NES_MUSIC
    n+=nes_music_count;
#endif
#ifdef ZELDA_LOCAL_MUSIC
    n+=local_music_count;
#endif
    return n;
}
static const u8 *sound_test_blob(unsigned char index,unsigned char *song,const char **source) {
    if (index<SOUND_TEST_REDUX_FIRST) {
        *source=index==2u ? "CYBERDEOUS" : "INGLEBARD";
        *song=index==0u ? 1u : 0x40u;
        return index==0u ? ow_theme_xgm : index==1u ? uw_theme_xgm : uw_theme_cyberdeous_xgm;
    }
    if (index<SOUND_TEST_LULLABY) {
        *song=0x01u; *source="ZELDA REDUX";
        return redux_music[index-SOUND_TEST_REDUX_FIRST].xgm;
    }
    if (index==SOUND_TEST_LULLABY) { *song=0x03u; *source="CUSTOM"; return post_ganon_lullaby_xgm; }
    if (index==SOUND_TEST_MASTER_SWORD) { *song=SONG_MASTER_SWORD; *source="CUSTOM"; return master_sword_fanfare_xgm; }
    index-=SOUND_TEST_FIXED;
#ifdef ZELDA_NES_MUSIC
    if (index<nes_music_count) { *song=nes_music[index].song; *source="NES PORT"; return nes_music[index].xgm; }
    index-=nes_music_count;
#endif
#ifdef ZELDA_LOCAL_MUSIC
    if (index<local_music_count) { *song=local_music[index].song; *source="LOCAL VGM"; return local_music[index].xgm; }
#endif
    *song=0u; *source=""; return 0;
}
const char *audio_sound_test_name(unsigned char index) {
    unsigned char song; const char *source;
    if (index>=audio_sound_test_count()) return "";
    if (index==0u) return "OVERWORLD ARRANGEMENT";
    if (index==1u) return "DUNGEON ARRANGEMENT";
    if (index==2u) return "DUNGEON REMIX";
    if (index==SOUND_TEST_MASTER_SWORD) return "MASTER SWORD";
    /* Redux and Lullaby share the saved Music-choice labels. */
    if (index<SOUND_TEST_FIXED)
        return audio_music_choice_name((unsigned char)(index-SOUND_TEST_REDUX_FIRST+4u));
    (void)sound_test_blob(index,&song,&source);
    return sound_test_song_name(song);
}
const char *audio_sound_test_source(unsigned char index) {
    unsigned char song; const char *source;
    (void)sound_test_blob(index,&song,&source); return source;
}
void audio_sound_test_play(unsigned char index) {
    unsigned char song; const char *source;
    const u8 *blob;
    if (index>=audio_sound_test_count()) return;
    blob=sound_test_blob(index,&song,&source);
    audio_music_play(0u); /* Clear pending/resume event state before replay. */
    if (!blob) { audio_music_play(song); return; }
    if (!xgm_initialized) audio_xgm_init();
    *music_song_ptr=song; *music_song_req_ptr=0u;
    *xgm_owns_chip_ptr=1u;
    s_current_xgm_song=song; s_nes_song_frames=0u; s_resume_xgm_song=0u;
    if (audio_native_ram_base) audio_native_ram_base[0x0609u]=song;
    XGM_startPlay(blob);
    s_current_xgm_blob=blob;
}

void audio_sfx_play(unsigned char sfx)
{
    if (!xgm_initialized) audio_xgm_init();
    /* 1..SFX_PCM_COUNT = DMC bank; 8 = synth stairs (id 71); 9..13 =
     * sword/arrow/flame/bomb/sea (ids 72..76): id = SFX_PCM_ID_BASE+sfx-1. */
    if (sfx == 0 || sfx > SFX_PCM_COUNT + 6) return;

    SoundPCMChannel chan = (SoundPCMChannel)(SOUND_PCM_CH2 + sfx_next_channel);
    sfx_next_channel = (sfx_next_channel + 1) % 3;

    XGM_startPlayPCM(SFX_PCM_ID_BASE + (sfx - 1), 1, chan);
    s_pcm_ids[chan - SOUND_PCM_CH1] = (u8)(SFX_PCM_ID_BASE + (sfx - 1));

    /* Probe sentinel — count XGM SFX dispatches at NES RAM $07F0 (last
     * sfx id) and $07F1 (call counter). Lets bizhawkScript probes verify
     * the audio_sfx_play path fires without going through dmc_trigger
     * (which only writes dmc_last_idx for NES APU $4015 writes). */
    DBG_SENTINEL(0x10u) = sfx;
    DBG_SENTINEL(0x11u) = (unsigned char)(DBG_SENTINEL(0x11u) + 1u);
}

void audio_tick_vblank(void)
{
#if defined(ZELDA_LOCAL_MUSIC) || defined(ZELDA_NES_MUSIC)
    /* Song requests that have a local VGM: the game's SongRequest mailbox
     * ($0600) and the legacy driver's own request byte (music_play). */
    if (audio_native_ram_base) {
        unsigned char req = audio_native_ram_base[0x0600u];
        if (req && xgm_blob_for_song(req)) {
            audio_native_ram_base[0x0600u] = 0u;
            /* Restart event tunes, preserving the area's existing XGM
             * stream when room entry requests its already-playing song. */
            if (req == s_current_xgm_song && req != SONG_OW_BITMAP &&
                req != SONG_UW_BITMAP && req != 0x20u) s_current_xgm_song = 0u;
            audio_music_play(req);
        }
    }
    {
        unsigned char req = *music_song_req_ptr;
        if (req && xgm_blob_for_song(req)) {
            *music_song_req_ptr = 0u;
            if (req == s_current_xgm_song && req != SONG_OW_BITMAP &&
                req != SONG_UW_BITMAP && req != 0x20u) s_current_xgm_song = 0u;
            audio_music_play(req);
        }
    }
#endif
    /* NES one-shot duration excludes the VGM release tail. Publish the
     * source Song clear at that boundary, and resume area music after a
     * pickup only while normal play still owns the scene. Mode changes
     * and explicit silence requests cancel this continuation. */
    if (s_nes_song_frames && --s_nes_song_frames == 0u) {
        if (audio_native_ram_base) audio_native_ram_base[0x0609u] = 0u;
        *music_song_ptr = 0u;
        if (s_resume_xgm_song && audio_native_ram_base &&
            audio_native_ram_base[0x0012u] == 0x05u) {
            u8 resume = s_resume_xgm_song;
            s_resume_xgm_song = 0u;
            audio_music_play(resume);
        }
    }
    /* music_tick itself gates on xgm_owns_chip (set above). The check
     * here is redundant but cheap and makes intent explicit at the call
     * site; the asm gate is the source of truth and covers genesis_shell
     * VBlankISR's direct music_tick callers too. */
    if (*xgm_owns_chip_ptr) return;
    music_tick();
}
