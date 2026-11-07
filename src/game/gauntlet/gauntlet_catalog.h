#ifndef GAUNTLET_CATALOG_H
#define GAUNTLET_CATALOG_H
/* Source-room catalog emitted by tools/converter/gen_gauntlet_catalog.py.
 * qlv: bit7 = quest 2, low nibble = internal level 1..9. attr = installed
 * LevelBlockAttrs A..F. port_comp: 2 bits per doorway port in DOOR_DIR order
 * (E,W,S,N): walkable region 0..2, 3 = blocked. pos_comp: same for the four
 * Gauntlet item positions (GG_ITEM_POS). */
typedef struct {
    unsigned char qlv;
    unsigned char room;
    unsigned char attr[6];
    unsigned char port_comp;
    unsigned char pos_comp;
    unsigned char kind;
    /* bits0-1 stairs (0 none, 1 visible tile $70-$73, 2 push-block reveal
     * at $D0,$60), bits2-3 stair region, bits4-5 emerge region, bits6-7
     * source cellar kind (1 item, 2 passage). */
    unsigned char stairs;
    unsigned char emerge;   /* source cellar C: emerge X = C&$F0, Y = C<<4|$0D */
    /* T-439: GG_PORT(dir) bits of walls whose doorway would touch the
     * room's stairs (stair square in front of, beside or diagonal to the
     * square in front of the door). Any door type there is refused. */
    unsigned char stair_doors;
    /* T-442 water-island item room: bit r set when doorways of port_comp
     * region r reach, over one ladder square of water ($F4), a walkable
     * island holding room square (6,3) (item position 0, $89) that is
     * ringed by water and unreachable on foot. 0 = not an island room. */
    unsigned char island;
} GgSrcRoom;

typedef struct {
    unsigned char qlv, room;
    unsigned char attr[6];
    unsigned char kind;     /* 1 item cellar, 2 passage */
} GgSrcCellar;

#define GG_K_BOSS     0x01u
#define GG_K_TRIFORCE 0x02u
#define GG_K_START    0x04u
#define GG_K_STAIRS   0x08u
#define GG_K_PERSON   0x10u
#define GG_K_SPECIAL  0x20u
#define GG_K_FOES     0x40u
#define GG_K_PUSH     0x80u

#define GG_ITEM_POS_0 0x89u
#define GG_ITEM_POS_1 0x87u
#define GG_ITEM_POS_2 0x8Bu
#define GG_ITEM_POS_3 0x49u

extern const unsigned short gg_catalog_count;
extern const GgSrcRoom gg_catalog[];
extern const unsigned char gg_cellar_count;
extern const GgSrcCellar gg_cellars[];
#endif
