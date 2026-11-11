/* T424 custom Remix Fire Bomb art in the existing32-tile bank.
 * NES source: ordinary bomb lifecycle only; custom art has no NES reference.
 * Drained C: bomb.c draw_bomb + existing item-atlas uploader.
 * Coverage: PARTIAL (custom visual divergence). Stance: EXTEND.
 * Eight tiles encode each16x32 column; retain the T260 scale helper. */
#include "combo_art.h"
#include "../gauntlet/gauntlet_spells.h"
#include "arrow_diag_chr.h"
#include "../../abi/render_abi.h"
#include "../../../engine/src/vram_layout.h"
#include "../../../engine/src/atlas/items_chr_x4.h"

void combo_art_scale(const unsigned char *source,unsigned char *target)
{
 unsigned char col,row,x;
 for(col=0u;col<2u;col++)for(row=0u;row<32u;row++)for(x=0u;x<4u;x++) {
  const unsigned char sx=(unsigned char)(col*4u+x),sy=(unsigned char)(row/2u);
  const unsigned char pair=source[sy*4u+sx/2u];
  const unsigned char pixel=(sx&1u)?(pair&15u):(pair>>4);
  target[col*128u+row*4u+x]=(unsigned char)((pixel<<4)|pixel);
 }
}
/* T-424: dedicated native red bomb + connected 64x64 starburst.
 * Art indices 1/2/3 are remapped to stable PAL3[6/7/8] at upload.
 * Each bank is one 16x32 column: bomb, outer blast, inner blast,
 * flickering outer blast. Mirror the quadrant in the existing SAT budget.
 * User-requested art deliberately differs from the NES smoke clouds. */
static const char k_fire_bomb_pixels[4][32][17] = {
 {
  "0000000000000000",
  "0000000000030000",
  "0000000000323000",
  "0000000000030000",
  "0000000002200000",
  "0000000022000000",
  "0000000220000000",
  "0000000220000000",
  "0000001111000000",
  "0000012221100000",
  "0000111111110000",
  "0001111111111000",
  "0011133111111100",
  "0011333111111100",
  "0111331111111110",
  "0111331111111110",
  "0111311111111110",
  "1111111111111111",
  "1111111111111111",
  "1111111111111111",
  "1111111111111111",
  "1111111111111111",
  "1111111111111111",
  "0111111111111110",
  "0111111111111110",
  "0111111111111110",
  "0011111111111100",
  "0011111111111100",
  "0001111111111000",
  "0000111111110000",
  "0000001111000000",
  "0000000000000000",
 },
 {
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000011100",
  "0000000001111111",
  "0000000001111111",
  "0000000011111111",
  "0000000011111111",
  "0000000011111111",
  "0000000001111111",
  "0000000001111111",
  "0000000001111111",
  "0000000000111111",
  "0000000000111111",
  "0000000000011111",
  "0000000000011111",
  "0000000000001111",
  "0000000000001111",
  "0000000000001111",
  "0000000000011111",
  "0000000001111111",
  "0000001111111111",
  "0000111111111111",
  "0011111111111111",
  "0111111111111111",
  "1111111111111111",
  "1111111111111111",
 },
 {
  "0000000000000011",
  "0000000000000111",
  "0000000000001111",
  "0000000000001111",
  "0000000000011111",
  "0000000000011111",
  "0000000000111111",
  "0000000000111111",
  "0000000000111111",
  "1000000001111111",
  "1110000001111111",
  "1111100011111111",
  "1111111111111111",
  "1111111111111111",
  "1111111111111111",
  "1111111111111111",
  "1111111111111111",
  "1111111111111111",
  "1111111122221111",
  "1111111222222211",
  "1111112222222222",
  "1111112222222222",
  "1111112222222222",
  "1111112222222222",
  "1111112222222223",
  "1111112222222223",
  "1111122222333233",
  "1111222222333333",
  "1122222222333333",
  "1222222222233333",
  "2222222222333333",
  "2222222233333333",
 },
 {
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000000000",
  "0000000000111111",
  "0000000001111111",
  "0000000001111111",
  "0000000001111111",
  "0000000001111111",
  "0000000000111111",
  "0000000000111111",
  "0000000000011111",
  "0000000000011111",
  "0000000000001111",
  "0000000000001111",
  "0000000000000111",
  "0000000000000111",
  "0000000000000111",
  "0000000000000111",
  "0000000000011111",
  "0000000001111111",
  "0000001111111111",
  "0000011111111111",
  "0001111111111111",
  "0011111111111111",
 },
};

void combo_art_upload(const unsigned char *items)
{
 static const unsigned char fire_color[4]={0u,6u,7u,8u};
 unsigned char packed[256],i,col,row,x;
 (void)items; /* Ordinary item banks remain ROM-derived; combo art is native. */
 for(i=0u;i<4u;i++) {
  for(col=0u;col<2u;col++)for(row=0u;row<32u;row++)for(x=0u;x<4u;x++) {
   const unsigned char sx=(unsigned char)(col*8u+x*2u);
   packed[col*128u+row*4u+x]=(unsigned char)(
       (fire_color[(unsigned char)(k_fire_bomb_pixels[i][row][sx]-'0')]<<4) |
        fire_color[(unsigned char)(k_fire_bomb_pixels[i][row][sx+1u]-'0')]);
  }
  render_chr_upload((unsigned short)((ROOMROM_COMBO_SCALED_TILE_BASE+i*8u)*32u),packed,256u);
 }
 render_chr_upload((unsigned short)(ROOMROM_COMBO_DIAGONAL_TILE_BASE*32u),arrow_diag_chr,128u);
 /* Gauntlet spell icons share this bank's mask-restore points. */
 gg_spell_art_upload();
}
