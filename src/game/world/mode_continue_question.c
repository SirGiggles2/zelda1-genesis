/* mode_continue_question.c — GameMode 8 (CONTINUE / SAVE / RETRY).
 *
 * NES source: reference/aldonunez/Z_05.asm InitMode8 (1374),
 * UpdateMode8ContinueQuestion_Full (2207) with Mode8BaseSpriteValues /
 * Mode8SpriteYs / Mode8SelectionToMode / Mode8FlashTransferRecord /
 * Mode8FlashAttrsAddrLo (2192-2205); Z_06.asm Mode8TextTileBuffer (745);
 * Z_07.asm ResetPlayerState (1447), EndGameMode (1683),
 * PatchAndCueLevelPalettesTransferAndAdvanceSubmode (1423),
 * ClearRoomHistory (1387); Z_01.asm SilenceAllSound (3259).
 * Reached from UpdateMenuActive (pad 2 Up+A, engine/src/main.c) and from
 * mode $11 death.
 * Drained C: room_patch_and_cue_level_palettes_transfer and
 * room_clear_room_history (src/game/room/room_dispatch.c).
 * Coverage: FULL. Stance: REPLACE (T-013 P2.6). The previous scaffold used
 * wrong cells (ButtonsPressed $F7, ObjTimer+1 $30, Tune0Request $89,
 * DynTileBuf $0500), had no InitMode8 and empty ResetPlayerState /
 * EndGameMode / SilenceAllSound stubs. Evidence: t013_save NES rows
 * t131-t253 (tools/lockstep/presets/t013_save.json).
 *
 * The Genesis screen (blank, text, cursor, flash) is drawn by
 * engine/src/main.c hooks; this file only touches NES RAM and calls them.
 */

#include "platform_abi.h"
#include "transfer_buf_drain.h"
#include "render_abi.h"                /* render_plane_defer */
#include "mode_continue_question.h"
#include "../core/core_dispatch.h"
#include "../../state/game_profile.h"
#include "render/redux_chr.h"
#include "../hud/hud_runtime.h"
#include "../gauntlet/gauntlet_runtime.h"
#include "../room/room_dispatch.h"   /* room_patch_and_cue_level_palettes_transfer,
                                        room_clear_room_history */

/* NES Variables.inc. */
#define M8_IS_UPDATING_MODE   F_ram_0011_R
#define M8_GAME_MODE          F_ram_0012_R
#define M8_GAME_SUBMODE       F_ram_0013_R
#define M8_TILE_BUF_SELECTOR  F_ram_0014_R
#define M8_OBJ_TIMER_1        F_ram_0029_R   /* ObjTimer+1 */
#define M8_UNDERGROUND_EXIT   F_ram_005A_R
#define M8_OBJ_STATE          F_ram_00AC_R   /* ObjState (Link) */
#define M8_BUTTONS_PRESSED    F_ram_00F8_R
#define M8_TUNE0_REQUEST      F_ram_0604_R
#define M8_INV_CLOCK          F_ram_066C_R
#define M8_HEART_VALUES       F_ram_066F_R
#define M8_HEART_PARTIAL      F_ram_0670_R
#define M8_SPRITES            0x0200u        /* Sprites (OAM shadow) */
#define M8_DYN_TILE_BUF       0x0302u        /* DynTileBuf */

#define M8_BTN_SELECT 0x20u
#define M8_BTN_START  0x10u
#define M8_BTN_UP     0x08u
#define M8_BTN_DOWN   0x04u
#define CAUTION_CHR_BASE 1320u
typedef char caution_chr_stays_before_lift[
    CAUTION_CHR_BASE + sizeof(core_redux_caution_chr)/32u <= 1376u ? 1 : -1];

static const unsigned char k_base_sprite_values[3] = { 0xF3u, 0x02u, 0x40u };
static const unsigned char k_sprite_ys[3]          = { 0x4Fu, 0x67u, 0x7Fu };
static const unsigned char k_selection_to_mode[3]  = { 0x03u, 0x0Du, 0x00u };
static const unsigned char k_flash_record[5]       = { 0x23u, 0xD2u, 0x43u, 0x00u, 0xFFu };
static const unsigned char k_flash_attrs_lo[3]     = { 0xD2u, 0xDAu, 0xE2u };

/* Mode8TextTileBuffer: attributes $23C0-$23FF = 0, then CONTINUE at NT
 * $214A (row 10, col 10), SAVE at $21AA (row 13), RETRY at $220A (row 16). */
static const unsigned char k_text_continue[8] = { 0x0Cu, 0x18u, 0x17u, 0x1Du, 0x12u, 0x17u, 0x1Eu, 0x0Eu };
static const unsigned char k_text_save[4]     = { 0x1Cu, 0x0Au, 0x1Fu, 0x0Eu };
static const unsigned char k_text_retry[5]    = { 0x1Bu, 0x0Eu, 0x1Du, 0x1Bu, 0x22u };
static const unsigned char *const k_text[3]   = { k_text_continue, k_text_save, k_text_retry };
static const unsigned char k_text_len[3]      = { 8u, 4u, 5u };
static const unsigned char k_text_row[3]      = { 10u, 13u, 16u };
#define M8_TEXT_COL 10u

/* Genesis presentation (engine/src/main.c). */
extern void roomrom_mode8_blank(void);    /* TurnOffVideoAndClearArtifacts */
extern void roomrom_mode8_text(unsigned char nes_row, unsigned char nes_col,
                               const unsigned char *tiles, unsigned char n,
                               unsigned char subpal);
extern void roomrom_mode8_cursor(void);   /* draws Sprites+0..3 */
extern void roomrom_mode8_show(void);     /* display on */

/* The selection's text drawn with BG palette row 0 or 1 (the NES flashes
 * the attribute bytes of its 4x4-tile blocks between $00 and $55). */
static void draw_selection(unsigned char sel, unsigned char subpal)
{
    if (game_profile_is_remix()) {
        const unsigned char *glyphs = core_redux_caution_select + sel*16u + (subpal ? 8u : 0u);
        for (unsigned char i=0u;i<8u;++i)
            render_set_plane_a_word((unsigned short)(12u+i),(unsigned short)(4u+sel*2u),
                                    (unsigned short)(CAUTION_CHR_BASE+glyphs[i]));
        return;
    }
    roomrom_mode8_text(k_text_row[sel], M8_TEXT_COL, k_text[sel], k_text_len[sel], subpal);
}

/* NES source: Redux caution_screen.asm:save_text and live ROM parameters.
 * Drained C: init_mode8 / draw_selection existing mode owner.
 * Coverage: FULL(layout/cursor/flash); save lifecycle remains shared.
 * Stance: EXTEND. This exclusive screen borrows map tiles; invalidate
 * their HUD owner so Continue restores map/dash patterns before drawing. */
static void draw_redux_caution(void)
{
    unsigned short row[32];
    render_display_enable(0u);
    render_chr_upload(CAUTION_CHR_BASE*32u,core_redux_caution_chr,sizeof(core_redux_caution_chr));
    for (unsigned char r=1u;r<30u;++r) {
        for (unsigned char c=0u;c<32u;++c)
            row[c]=(unsigned short)(CAUTION_CHR_BASE+core_redux_caution_map[r*32u+c]);
        render_plane_a_write_row((unsigned short)(r-1u),row,32u);
    }
    roomrom_hud_invalidate();
}

static void init_mode8(void)
{
    unsigned char i;
    if (M8_GAME_SUBMODE == 0u) {
        M8_UNDERGROUND_EXIT = 0u;
        roomrom_mode8_blank();
        transfer_buf_nt_cleared();
        room_patch_and_cue_level_palettes_transfer();   /* $14 = $18, sub 1 */
        room_clear_room_history();
        return;
    }
    /* Sub1: cue Mode8TextTileBuffer, BeginUpdateMode. */
    M8_TILE_BUF_SELECTOR = 0x04u;
    if (game_profile_is_remix()) draw_redux_caution();
    else for (i = 0u; i < 3u; ++i) draw_selection(i, 0u);
    roomrom_mode8_show();                        /* video back on */
    M8_GAME_SUBMODE = 0u;
    M8_IS_UPDATING_MODE = (unsigned char)(M8_IS_UPDATING_MODE + 1u);
}

static void draw_cursor(void)
{
    F_ram_0201_R = k_base_sprite_values[0];
    F_ram_0202_R = k_base_sprite_values[1];
    F_ram_0203_R = game_profile_is_remix() ? core_redux_caution_params[0] : k_base_sprite_values[2];
    F_ram_0200_R = game_profile_is_remix() ? core_redux_caution_params[1u+M8_GAME_SUBMODE] : k_sprite_ys[M8_GAME_SUBMODE];
    roomrom_mode8_cursor();
}

static void handle_activated(void)
{
    unsigned char sel = (unsigned char)(M8_GAME_SUBMODE & 0x03u);
    M8_GAME_SUBMODE = sel;
    M8_OBJ_STATE = 0u;                           /* ResetPlayerState */
    M8_INV_CLOCK = 0u;
    M8_GAME_MODE = k_selection_to_mode[sel];
    /* NES source: Redux menus/save_hearts.asm:save_hearts.
     * Drained C: handle_activated native Continue/Save/Retry exit.
     * Coverage: FULL(whole-heart preservation, three-heart minimum).
     * Stance: EXTEND profile-selected recovery; Original keeps its reset. */
    if (!game_profile_is_remix() || (M8_HEART_VALUES & 0x0Fu) < 2u)
        M8_HEART_VALUES = (unsigned char)((M8_HEART_VALUES & 0xF0u) | 0x02u);
    M8_HEART_PARTIAL = 0xFFu;
    M8_IS_UPDATING_MODE = 0u;                    /* EndGameMode */
    M8_GAME_SUBMODE = 0u;
    if (sel == 0x02u) {                          /* Retry: submode 1, updating */
        M8_GAME_SUBMODE = 0x01u;
        M8_IS_UPDATING_MODE = (unsigned char)(M8_IS_UPDATING_MODE + 1u);
    }
    (void)core_silence_all_sound();              /* shared RAM/native reset */
}

/* T-256: the Remix pause SAVE AND QUIT takes the same exit as choosing
 * Save here (sel 1): mode $0D saves, then the file menus. */
void mode8_continue_question_commit(unsigned char sel)
{
    /* T-265: the Gauntlet owns its quit/retry screen (no quest save). */
    if (gg_active()) { (void)sel; M8_GAME_MODE = 0x08u; M8_GAME_SUBMODE = 0u; M8_IS_UPDATING_MODE = 0u; return; }
    M8_GAME_SUBMODE = (unsigned char)(sel & 0x03u);
    handle_activated();
}

static void animate_selection(void)
{
    unsigned char i, sel, attr;
    if (M8_OBJ_TIMER_1 == 0u) {
        handle_activated();
        return;
    }
    for (i = 0u; i < 5u; ++i) F_ram_0302_R4(i) = k_flash_record[i];
    sel = (unsigned char)(M8_GAME_SUBMODE & 0x03u);
    F_M8_DYN_TILE_BUF_0303_R = game_profile_is_remix() ? core_redux_caution_params[4u+sel] : k_flash_attrs_lo[sel];
    attr = (M8_OBJ_TIMER_1 & 0x04u) ? (game_profile_is_remix() ? core_redux_caution_params[7u+sel] : 0x55u) : 0x00u;
    F_M8_DYN_TILE_BUF_0305_R = attr;
    /* The NES transfers the record at the next NMI: recolour then. */
    render_plane_defer(1u);
    draw_selection(sel, attr ? 1u : 0u);
    render_plane_defer(0u);
}

void mode8_continue_question_update(void)
{
    if (gg_menu_update()) return;   /* T-265 Gauntlet screens */
    if (M8_IS_UPDATING_MODE == 0u) {
        init_mode8();
        return;
    }
    if (M8_GAME_SUBMODE & 0x80u) {
        animate_selection();
        return;
    }
    if (M8_BUTTONS_PRESSED & M8_BTN_START) {
        M8_GAME_SUBMODE = (unsigned char)(M8_GAME_SUBMODE | 0x80u);
        M8_OBJ_TIMER_1 = 0x40u;                  /* flash $40 frames */
        return;
    }
    /* NES source: live Redux Mode8 Up/Down/Select edge sequence.
     * Drained C: mode8_continue_question_update selection owner.
     * Coverage: FULL(cursor selection); Stance: EXTEND for Remix.
     * Start retains priority; opposite directions cancel each other. */
    unsigned char directions = game_profile_is_remix()
        ? (unsigned char)(M8_BUTTONS_PRESSED & (M8_BTN_UP | M8_BTN_DOWN)) : 0u;
    if ((M8_BUTTONS_PRESSED & M8_BTN_SELECT) || directions == M8_BTN_DOWN) {
        M8_TUNE0_REQUEST = 0x01u;                /* rupee-taken blip */
        M8_GAME_SUBMODE = (unsigned char)(M8_GAME_SUBMODE + 1u);
        if (M8_GAME_SUBMODE == 0x03u) M8_GAME_SUBMODE = 0u;
    } else if (directions == M8_BTN_UP) {
        M8_TUNE0_REQUEST = 0x01u;
        M8_GAME_SUBMODE = M8_GAME_SUBMODE == 0u
            ? 2u : (unsigned char)(M8_GAME_SUBMODE - 1u);
    }
    draw_cursor();
}
