/* uw_map_builder.c — see uw_map_builder.h for the NES references. */
#include "uw_map_builder.h"
#include "../../abi/platform_abi.h"          /* nes_ram, NES_SRAM_BASE,
                                                NES_SRAM_ROOM_FLAGS_PTR_LO/HI */
/* NES source: Z_05.asm:Submenu_WriteSheetMapRowTransferRecord.
 * Drained C: uw_map_build / room_mark_room_visited.
 * Coverage: PARTIAL live pause map and configuration; Stance: EXTEND.
 * Use installed LevelInfo, shared with gameplay and selected quest. */
#define LI_ROTATION 0x6BABu
#define LI_TRIFORCE 0x6BAEu
#define LI_MASK     0x6BBDu

/* Installed LevelBlock attr tables in nes_ram (byte-aligned install). */
#define LBA_A_BASE     0x687Eu
#define LBA_B_BASE     0x68FEu

/* NES MapRowMasks[row] = $80 >> row (Z_05.asm:7527). */
#define MAP_ROW_MASK(row) ((unsigned char)(0x80u >> (row)))

/* CalcOpenDoorwayMask LevelMasks (dir index 0..3 -> single bit). */
static const unsigned char k_dir_masks[4] = { 0x01u, 0x02u, 0x04u, 0x08u };

unsigned char uw_map_rotation(unsigned char level)
{
    if (level < 1u || level > 9u) return 0u;
    return (unsigned char)(F_LI_ROTATION_N & 0x0Fu);
}

unsigned char uw_map_triforce_room(unsigned char level)
{
    if (level < 1u || level > 9u) return 0u;
    return F_ram_6BAE_N;
}

/* NES FindDoorAttrByDoorBit (Z_05.asm:4520) collapsed to the 4 cardinal
 * door bits. Direction-bit -> which installed attr byte + nibble:
 *   up    $08 -> AttrsA bits 5-7
 *   down  $04 -> AttrsA bits 2-4
 *   left  $02 -> AttrsB bits 5-7
 *   right $01 -> AttrsB bits 2-4 */
static unsigned char uw_door_attr(unsigned char room, unsigned char dirbit)
{
    const unsigned char a = F_ram_687E_X3(room);
    const unsigned char b = F_ram_68FE_X2(room);
    switch (dirbit) {
        case 0x08u: return (unsigned char)((a >> 5) & 7u);
        case 0x04u: return (unsigned char)((a >> 2) & 7u);
        case 0x02u: return (unsigned char)((b >> 5) & 7u);
        default:    return (unsigned char)((b >> 2) & 7u); /* $01 */
    }
}

/* Live world flags for an arbitrary room, via the savefile room-flags
 * pointer ($6BAF/$6BB0) — the path gameplay (room_get_room_flags) uses,
 * so the builder tracks the player's real exploration. */
static unsigned char uw_room_flags(unsigned char room)
{
    const unsigned short ptr =
        (unsigned short)F_ram_6BAF_N
      | (unsigned short)((unsigned short)
            F_ram_6BB0_N << 8);
    return nes_ram[ptr + room]; /* native_ram bulk:dyn_ptr_table */
}

unsigned char uw_map_room_visited(unsigned char room)
{
    return (unsigned char)((uw_room_flags(room) & 0x20u) != 0u);
}

/* Room item taken (room flag $10, GetRoomFlagUWItemState's bit). */
unsigned char uw_map_room_item_taken(unsigned char room)
{
    return (unsigned char)((uw_room_flags(room) & 0x10u) != 0u);
}

/* NES CalcOpenDoorwayMask (Z_05.asm:7726) for one room: up $08, down $04,
 * left $02, right $01 set when that doorway is open. */
unsigned char uw_map_room_doors(unsigned char room)
{
    const unsigned char flags = uw_room_flags(room);
    /* Shift the 4 cardinal doors into a 4-bit mask, MSB first
     * (up $08 / down $04 / left $02 / right $01). */
    static const unsigned char dirbit[4] = { 0x08u, 0x04u, 0x02u, 0x01u };
    static const unsigned char diridx[4] = { 3u,    2u,    1u,    0u    };
    unsigned char mask = 0u;
    unsigned char i;
    for (i = 0u; i < 4u; ++i) {
        const unsigned char attr = uw_door_attr(room, dirbit[i]);
        unsigned char is_open;
        if (attr < 4u) {
            is_open = (attr == 0u) ? 1u : 0u;          /* open vs wall */
        } else {
            is_open = (flags & k_dir_masks[diridx[i]]) ? 1u : 0u; /* opened? */
        }
        mask = (unsigned char)(((unsigned char)(mask << 1) | is_open) & 0x0Fu);
    }
    return mask;
}

/* NES Submenu_WriteScanningMapRoomMark for one room. */
static unsigned char uw_room_glyph(unsigned char room)
{
    /* Unvisited: OpenDoorwayMask defaults to $13 -> $13+$E2 = $F5 blank. */
    if ((uw_room_flags(room) & 0x20u) == 0u) return 0xF5u;
    return (unsigned char)(0xE2u + uw_map_room_doors(room));
}

void uw_map_build(unsigned char level, unsigned char out[8][16])
{
    unsigned char row, col, k;

    if (level < 1u || level > 9u) {
        for (row = 0u; row < 8u; ++row)
            for (col = 0u; col < 16u; ++col) out[row][col] = 0xF5u;
        return;
    }

    /* 1. Raw glyph per room (room id = row<<4 | col). */
    for (row = 0u; row < 8u; ++row)
        for (col = 0u; col < 16u; ++col)
            out[row][col] = uw_room_glyph((unsigned char)((row << 4) | col));

    /* 2. Rotate each row RIGHT by SubmenuMapRotation (Z_05.asm @Rotate). */
    {
        const unsigned char rot = uw_map_rotation(level);
        if (rot != 0u) {
            unsigned char tmp[16];
            for (row = 0u; row < 8u; ++row) {
                for (k = 0u; k < 16u; ++k)
                    tmp[(unsigned char)((k + rot) & 0x0Fu)] = out[row][k];
                for (k = 0u; k < 16u; ++k) out[row][k] = tmp[k];
            }
        }
    }

    /* 3. Mask: blank cols where SubmenuMapMask[col] & MapRowMasks[row]==0
     *    (Z_05.asm @MaskRooms). Mask read from the installed level/quest configuration. */
    {
        for (row = 0u; row < 8u; ++row)
            for (col = 0u; col < 16u; ++col)
                if ((F_LI_MASK_X(col) & MAP_ROW_MASK(row)) == 0u)
                    out[row][col] = 0xF5u;
    }
}
