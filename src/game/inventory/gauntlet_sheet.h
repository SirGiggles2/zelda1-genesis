/* gauntlet_sheet.h — T-438 Ganon's Gauntlet pause sheet (both profiles).
 *
 * NES source: NONE (Gauntlet is a Genesis mode). Item art and ownership come
 * from the existing owners: Z_01 item tables via draw_dispatch.c, the pause
 * slot art in inventory_render.c, Items[] ($657..), Gauntlet flags.
 * Drained C: inventory_render.c (cursor, B/C assignment, sprite chain),
 * pause_actions.c (actions list), hud_runtime.c (selectability).
 * Coverage: presentation only; assignment/actions behavior is unchanged.
 * Stance: EXTEND. Active only while gg_active(); every other pause sheet
 * keeps the NES layout byte for byte.
 *
 * Layout (gen plane rows of the menu slot; screen y = row*8-1):
 *   row 1        FLOOR n (left)              SEED XXXXXXXX (right)
 *   rows 3..12   actions box (cols 0..16) | ITEMS box (cols 17..31)
 *   rows 13..20  GEAR box (cols 0..31), passive items, not selectable.
 * One table (gauntlet_sheet.c k_entries) drives both item boxes.
 */
#ifndef GAUNTLET_SHEET_H
#define GAUNTLET_SHEET_H

#define GS_BOX_FIRST_ROW 3u    /* actions + ITEMS boxes (refresh range) */
#define GS_BOX_LAST_ROW  12u

/* 32 BG words for gen row `row` (0..20) of the Gauntlet sheet. */
void gauntlet_sheet_row(unsigned char row, unsigned short *cells);
/* Emit the ITEMS and GEAR sprites (owned entries only). */
void gauntlet_sheet_sprites(void);
/* Screen position of usable item slot `slot`'s 16x16 cell; 0 if the slot
 * has no cell (not owned / not a usable entry). */
unsigned char gauntlet_sheet_cell(unsigned char slot, short *x, short *y);
/* Cursor move from `slot` by SGDK pad direction bits (U1 D2 L4 R8). */
unsigned char gauntlet_sheet_move(unsigned char slot, unsigned char dir);
/* 1 when no selectable cell lies left of `slot` in its row. */
unsigned char gauntlet_sheet_at_left_edge(unsigned char slot);
/* Row (0/1) of slot's cell, 0 when it has none. */
unsigned char gauntlet_sheet_row_of(unsigned char slot);
/* Leftmost selectable slot of `row`, else of the other row; 0xFF none. */
unsigned char gauntlet_sheet_enter_row(unsigned char row);
/* Gold copies of map/compass/shield art into the sheet's tint tiles. */
void gauntlet_sheet_upload_tints(const unsigned char *inventory_chr);

#endif /* GAUNTLET_SHEET_H */
