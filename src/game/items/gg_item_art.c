/* gg_item_art.c — see gg_item_art.h (T-447).
 * NES source: none (new Gauntlet items). Drained C: combo_art.c packing
 * pattern. Coverage: FULL. Stance: EXTEND. Custom art has no NES
 * reference; it keeps NES item conventions (8x16, 3 colours + transparent,
 * one sprite sub-palette, outline in the darkest ink). */
#include "gg_item_art.h"
#include "../../abi/render_abi.h"

/* 1 = blue $02/$22/$30 (silver, steel, violet), 2 = red $16/$27/$30 (gold). */
const unsigned char k_gia_subpal[GIA_COUNT] = {
    1u, /* glass: steel rim, sky-blue lens */
    2u, /* boots: red leather, gold sole, white wing */
    2u, /* spin: gold bolt, white core */
    1u, /* Diamond Ring: white stone, blue band */
    2u, /* dynamite: red stick, white band, lit fuse */
    2u, /* bag and quiver: gold quiver, white arrows */
    2u, /* light arrow: white head, gold shaft */
    2u, /* golden map */
    2u, /* golden compass */
    2u, /* gold shield */
    1u, /* purple tunic: $02 violet-blue body */
};

/* 8 x 16 pixels each, '0' transparent, '1'..'3' sub-palette colours. */
static const char k_gia_pixels[GIA_COUNT][16][9] = {
    { /* Magnifying Glass */
        "00000000",
        "00111100",
        "01233210",
        "12322221",
        "12322221",
        "12222221",
        "12222221",
        "01222210",
        "00111100",
        "00011000",
        "00011000",
        "00011000",
        "00111100",
        "00111100",
        "00011000",
        "00000000",
    },
    { /* Pegasus Boots */
        "00000000",
        "00033330",
        "30011110",
        "33311110",
        "02331110",
        "00231110",
        "00011110",
        "00011110",
        "00011110",
        "00011111",
        "00111111",
        "01111111",
        "01111111",
        "02222222",
        "00000000",
        "00000000",
    },
    { /* Lightning Spin */
        "00000110",
        "00001210",
        "00012310",
        "00123100",
        "01232100",
        "12321111",
        "13333321",
        "11112321",
        "00012310",
        "00123100",
        "00132100",
        "01321000",
        "01210000",
        "01100000",
        "00000000",
        "00000000",
    },
    { /* Old Man's Diamond Ring */
        "00000000",
        "00011000",
        "00133100",
        "01323310",
        "13232331",
        "01323310",
        "00133100",
        "00011000",
        "00222200",
        "02100120",
        "21000012",
        "21000012",
        "21000012",
        "02100120",
        "00222200",
        "00000000",
    },
    { /* Dynamite */
        "00030300",
        "00003000",
        "00030300",
        "00002000",
        "00002000",
        "11011011",
        "12012012",
        "12012012",
        "12012012",
        "33333333",
        "12012012",
        "12012012",
        "12012012",
        "12012012",
        "11011011",
        "00000000",
    },
    { /* Bag and Quiver */
        "03000300",
        "33303330",
        "03000300",
        "03000300",
        "11111111",
        "12222221",
        "12222221",
        "12111121",
        "12222221",
        "12222221",
        "12111121",
        "12222221",
        "12222221",
        "01222210",
        "00111100",
        "00000000",
    },
    { /* Light Arrow */
        "00033000",
        "00333300",
        "03322330",
        "00022000",
        "00022000",
        "00022000",
        "00022000",
        "00022000",
        "00022000",
        "00022000",
        "00022000",
        "01122110",
        "11122111",
        "10122101",
        "00011000",
        "00000000",
    },
    { /* Golden Map */
        "00000000",
        "01111110",
        "13333331",
        "01222210",
        "01212210",
        "01222110",
        "01212210",
        "01122210",
        "01212210",
        "01221210",
        "01212210",
        "01222210",
        "13333331",
        "01111110",
        "00000000",
        "00000000",
    },
    { /* Golden Compass */
        "00000000",
        "00011000",
        "00122100",
        "00011000",
        "00111100",
        "01222210",
        "12232221",
        "12232221",
        "12333221",
        "12212221",
        "12212221",
        "01222210",
        "00111100",
        "00000000",
        "00000000",
        "00000000",
    },
    { /* Gold Shield */
        "00000000",
        "01111110",
        "12222221",
        "12233221",
        "12333321",
        "12333321",
        "12233221",
        "12233221",
        "12222221",
        "01222210",
        "01222210",
        "00122100",
        "00011000",
        "00000000",
        "00000000",
        "00000000",
    },
    { /* Purple Tunic */
        "00000000",
        "00100100",
        "11122111",
        "11112111",
        "11111111",
        "11111111",
        "01111110",
        "02333320",
        "01112110",
        "01112110",
        "11112111",
        "11121111",
        "11111111",
        "22222222",
        "00000000",
        "00000000",
    },
};

void gg_item_art_upload(void)
{
    unsigned char packed[64], i, row, x;
    for (i = 0u; i < GIA_COUNT; ++i) {
        /* Genesis 8x16 OBJ: top tile then bottom tile, 4 bytes per row,
         * high nibble = left pixel. */
        for (row = 0u; row < 16u; ++row)
            for (x = 0u; x < 4u; ++x)
                packed[row * 4u + x] = (unsigned char)(
                    ((unsigned char)(k_gia_pixels[i][row][x * 2u] - '0') << 4) |
                     (unsigned char)(k_gia_pixels[i][row][x * 2u + 1u] - '0'));
        render_chr_upload((unsigned short)(gia_vram_tile(i) * 32u), packed, 64u);
    }
}
