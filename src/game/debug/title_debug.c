/* T-422
 * NES source: Z_02.asm:UpdateMode1Menu_Sub1; Variables.inc:Items/WorldFlags;
 * Redux arrows.asm, bombs.asm, rupee.asm (60 arrows/30 bombs/999 rupees).
 * Drained C: save_serializer.c:save_file_a_load; inventory.c:inventory_sync_from_native.
 * Coverage: PARTIAL (explicit debug initialization only).
 * Stance: EXTEND, independent of the retired debug unlock/scaffold controls.
 */
#include "title_debug.h"
#include "../../abi/platform_abi.h"
#include "../../state/save_serializer.h"
#include "../../state/inventory.h"
#include "../../state/loadout.h"
#include "../../state/game_profile.h"
#include "../../state/save_game.h"
#include "../player/fairy_abilities.h"

unsigned char title_debug_quest(unsigned short held, unsigned short previous)
{
    /* SGDK three-button masks: Up/Down $1/$2, B $10, C $20, Start $80.
     * A is excluded: A+B+C+Start remains the state-dump chord. */
    unsigned short chord = (unsigned short)(held & 0x00FFu);
    if (held & 0x0F00u) return 0u;
    if (chord != 0x00B1u && chord != 0x00B2u) return 0u;
    if ((previous & 0x00FFu) == chord) return 0u;
    return chord == 0x00B1u ? 1u : 2u;
}

void title_debug_seed(void)
{
    /* Saved item order, not a second award ledger. Every unspecified byte
     * and every world event starts clean; no permanent clock/invulnerability. */
    static const unsigned char equipment[SAVE_ITEMS_BYTES] = {
        3,30,2,1,2,1,1,2,1,1,1,2,1,1,1,2,
        255,255,255,255,0,0,255,99,255,255,255,0,
        0,1,1,1,60,0,0,0x99,9,30,0,0
    };
    unsigned short i;
    for (i=0u;i<SAVE_ITEMS_BYTES;i++) F_ram_0657_R6(i)=equipment[i];
    for (i=0u;i<SAVE_WORLD_FLAGS_BYTES;i++) F_ram_067F_R2(i)=0u;
    /* Legacy array consumers require a bounded live index. It is RAM-only;
     * the temporary profile's slot 255 prevents any real file persistence. */
    F_ram_0016_R3=0u;
    F_ram_062D_R6(0u)=game_profile_current()->quest;
    F_ram_0630_R4(0u)=0u;
    F_ram_0010_R3=0u;
    F_ram_0656_R=0u;
    F_ram_052E_R2=0u;
    F_ram_00AC_R4=0u;
    F_ram_066C_R2=0u;
    loadout_set_c_slot(1u);  /* B magic boomerang; C bombs */
    loadout_party_reset(0u,1u);
    /* T429: fresh test sessions include both permanent fairy abilities. */
    g_fairy_rewards=(FAIRY_CHARGE|FAIRY_BOOTS);
    fairy_actions_reset();
    save_game_discovery_debug_complete();
    inventory_sync_from_native();
    inventory_hud_mark_dirty();
}
