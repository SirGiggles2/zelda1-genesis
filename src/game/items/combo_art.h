#ifndef COMBO_ART_H
#define COMBO_ART_H
/* Both unused NES marker bits identify a double-size weapon entry. */
#define COMBO_SCALED_MARKER 0x18u
/* Spare NES attr bit2 carries signed X for clipped custom columns. */
#define COMBO_SCALED_NEGATIVE_X 0x04u
static inline signed short combo_art_render_x(unsigned char x,unsigned char attrs)
{ return (signed short)((signed short)x-(((attrs&0x1cu)==0x1cu)?256:0)); }
#define COMBO_DIAGONAL_NES_TILE 0xF6u
void combo_art_scale(const unsigned char *source,unsigned char *target);
void combo_art_upload(const unsigned char *items);
void enemy_render_weapon_add_scaled(unsigned char slot,unsigned char tile,
 unsigned char attrs,unsigned char x,unsigned char y);
#endif
