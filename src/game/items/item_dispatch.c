/* item_dispatch.c — native item subsystem dispatch (Phase 4).
 *
 * Drain MATCH (verified-by-use). Pure C; calls native core_*, room_*,
 * progress_*. Drain provenance: src/oracle/items/item_runtime.c.
 */

#include "item_dispatch.h"
#include <stdint.h>
#include "platform_abi.h"
#include "item_state.h"        /* ITEM_*, INVENTORY_VALUE, GAME_MODE,
                                * SAVE_SLOT_INDEX */
#include "combat_state.h"      /* LINK_RING_LEVEL, LINK_MAX_HEARTS */
#include "core/core_dispatch.h"      /* core_take_power_triforce, core_set_item_value,
                                      * core_take_5_rupees, core_take_one_rupee,
                                      * core_take_hearts, core_play_key_taken_tune,
                                      * core_take_hearts_no_sound */
#include "room/room_dispatch.h"      /* room_end_game_mode,
                                      * room_patch_and_cue_level_palettes_transfer */
#include "../../state/inventory.h"   /* T2.7: inventory_add_heart_container */
#include "../../state/game_profile.h"
#include "../../state/player_state.h"
#include "../gauntlet/gauntlet_runtime.h"   /* gg_active */
#include "gg_item_art.h"                     /* T-447 Gauntlet item ids */

/* NES source: Redux arrows.asm:ShopArrow / GiveArrowDrop.
 * Drained C: item_take_item / existing native cave and dropped-item paths.
 * Coverage: PARTIAL(ammunition grants; persistence migration separate).
 * Stance: EXTEND saved0677, independent of currency and option switches. */
unsigned char item_arrow_ammo_cap(void)
{
    const unsigned char type = F_ram_0659_R;
    if (type == 0u || type > 3u) return 0u;       /* 3 = Gauntlet light arrow */
    if (gg_bag_quiver() && game_profile_is_remix()) return GG_BAG_QUIVER_CAP;
    return type >= 2u ? 60u : 30u;
}

void item_add_arrow_ammunition(unsigned char amount)
{
    unsigned char cap, sum;
    if (!game_profile_is_remix()) return;
    cap = item_arrow_ammo_cap();
    sum = (unsigned char)(F_ram_0677_R + amount);
    F_ram_0677_R = sum < cap ? sum : cap;
}

/* T5.2 Plan v5b — item pickup SFX. ID 7 = itempickup per
 * data/audio/MANIFEST.json (commit b25d549c). */
extern void audio_sfx_play(unsigned char sfx);

/* Asm-bound data tables. NOT shims (no z01_/z07_/c_ prefix).
 * Native code reads/writes same backing memory transpile-asm uses. */
extern const unsigned char ItemIdToSlot[];
extern const unsigned char ItemIdToDescriptor[];
extern const unsigned char LevelMasks[];
extern const unsigned char SaveSlotToPaletteRowOffset[];
extern unsigned char MenuPalettesTransferBuf[];

/* class 0 + complex item slots (triforce, letter, clock, etc).
 * drain at item_runtime.c:4-31. */
static void item_take_class0_complex(unsigned char item_slot)
{
    const unsigned char level_raw = (unsigned char)ITEM_LEVEL_RAW;
    if (level_raw == 0u) {
        return;
    }
    if (item_slot == 0x1Bu) {
        core_take_power_triforce();
        return;
    }
    if (item_slot == 0x11u) {
        ITEM_STATUS_BAR_MAP_TRIGGER = 1u;
    }
    {
        unsigned char level = (unsigned char)(level_raw - 1u);
        if (level >= 8u) {
            item_slot = (unsigned char)(item_slot + 2u);
            level = (unsigned char)(level & 7u);
        } else {
            level = (unsigned char)(level & 7u);
        }
        INVENTORY_VALUE(item_slot) = (uint8_t)(
            (unsigned char)INVENTORY_VALUE(item_slot) | LevelMasks[level]);
    }
    if (item_slot != 0x1Au) {
        return;
    }
    (void)room_end_game_mode();
    GAME_MODE = 18u;
}

/* class 2 — graded items (rings, swords). drain at item_runtime.c:33-50. */
static void item_handle_class2(unsigned char item_slot)
{
    const unsigned char val = (unsigned char)ITEM_VALUE_SCRATCH;
    if (val < (unsigned char)INVENTORY_VALUE(item_slot)) {
        return;
    }
    INVENTORY_VALUE(item_slot) = val;
    if (item_slot != 0x0Bu) {
        return;
    }
    {
        const unsigned char ring_val = (unsigned char)LINK_RING_LEVEL;
        const unsigned char color = room_link_tunic_color(ring_val);
        const unsigned char save_slot = (unsigned char)SAVE_SLOT_INDEX;
        const unsigned char palette_off =
            SaveSlotToPaletteRowOffset[save_slot & 3u];
        MenuPalettesTransferBuf[20u + palette_off] = color;
    }
    room_patch_and_cue_level_palettes_transfer();
}

/* class 1 — incremental items (+1, +5 rupees, hearts, key, etc).
 * drain at item_runtime.c:52-108. */
static void item_check_class1(unsigned char item_slot, unsigned char item_class)
{
    if (item_class != 0x10u) {
        if (item_class == 0x20u) {
            item_handle_class2(item_slot);
            return;
        }
        {
            unsigned char result = 0xFFu;
            if (item_slot == 7u && result >= 3u) {
                result = 2u;
            }
            if (item_slot == 1u && result >= (unsigned char)LINK_MAX_HEARTS) {
                result = (unsigned char)LINK_MAX_HEARTS;
            }
            core_set_item_value((unsigned int)result, (unsigned int)item_slot);
        }
        return;
    }
    if (item_slot == 0x18u) {
        const unsigned char cur = (unsigned char)INVENTORY_VALUE(item_slot);
        if (cur >= 0xF0u) {
            return;
        }
        core_set_item_value((unsigned int)(unsigned char)(cur + 0x11u),
                            (unsigned int)item_slot);
        /* T2.7: native scale-up anim on the newly visible heart slot.
         * Mirrors the NES RAM write above into g_inventory and kicks
         * the 3-frame fade-in (EMPTY -> HALF -> FULL) over ~500ms. */
        (void)inventory_add_heart_container();
        return;
    }
    if (item_slot == 0x20u) {
        /* T-317 MD Remix red rupee ($24): 20 rupees. The class-1 amount
         * nibble is only 4 bits, so add 1 (HUD trigger + sound) then the
         * remaining 19 through the existing deferred credit accumulator. */
        core_take_one_rupee();
        core_post_credit(19u);
        return;
    }
    if (item_slot == 0x1Cu) {
        core_take_5_rupees();
        return;
    }
    if (item_slot == 0x16u) {
        core_take_one_rupee();
        return;
    }
    if (item_slot == 0x19u) {
        core_take_hearts();
        return;
    }
    if (item_slot == 0x17u) {
        core_play_key_taken_tune();
    }
    if (item_slot == 0x14u) {
        core_take_hearts_no_sound();
        return;
    }
    {
        /* NES source: Redux bombs.asm:BombCheck (4 becomes5).
         * Drained C: item_check_class1 native incremental owner.
         * Coverage: FULL(bomb pickups and existing cap clamp).
         * Stance: EXTEND only the Redux grant amount. */
        unsigned char amount = (unsigned char)ITEM_VALUE_SCRATCH;
        if (game_profile_is_remix() && item_slot == 1u && amount == 4u) amount = 5u;
        const unsigned int sum = (unsigned int)amount +
                                 (unsigned int)(unsigned char)INVENTORY_VALUE(item_slot);
        unsigned char result = (sum > 0xFFu) ? 0xFFu : (unsigned char)sum;
        if (item_slot == 7u && result >= 3u) {
            result = 2u;
        }
        if (item_slot == 1u && result >= (unsigned char)LINK_MAX_HEARTS) {
            result = (unsigned char)LINK_MAX_HEARTS;
        }
        core_set_item_value((unsigned int)result, (unsigned int)item_slot);
    }
}

void item_take_item(unsigned char item_id)
{
    item_take_item_for_player(item_id, 0u);
}

/* NES source: Z_01.asm:TakeItem / CheckLinkLiftingItem.
 * Drained C: item_take_item and existing check_lift_item host boundary.
 * Coverage: PARTIAL explicit party lift owner; Stance: EXTEND.
 * The shared timer/id stay single-owner; the native role identifies whose
 * body is halted/drawn. No slot-0 actor substitution for an item award. */
void item_take_item_for_player(unsigned char item_id, unsigned char player)
{
    /* drain at item_runtime.c:110-137. NES TakeItem. */
    if (game_profile_is_remix() && item_id == 0x55u) {
        /* GiveArrowDrop establishes wood ownership if absent, then grants
         * five. Use the corresponding native graded item for pickup SFX
         * and ownership; an extended drop ID is not a legacy table index. */
        if (F_ram_0659_R == 0u) F_ram_0659_R = 1u;
        item_add_arrow_ammunition(5u);
        item_id = F_ram_0659_R >= 2u ? 9u : 8u;
    }
    /* Ganon's Gauntlet (user 2026-11-05): plain arrows are never a big
     * item; a placed or awarded bow carries wooden arrows so it is usable. */
    if (item_id == 0x0Au && gg_active() && F_ram_0659_R == 0u) F_ram_0659_R = 1u;
    ITEM_SFX_PRIMARY = 8u;
    if (item_id == 0x0Eu) {
        ITEM_SFX_PRIMARY = 2u;
    }
    if ((unsigned char)GAME_MODE != 5u) {
        G_OBJECT_PLAYER_REFS[19u].pickup_player =
            player < g_player_count ? player : 0u;
        ITEM_FREEZE_FLAG = 0x80u;
        ITEM_SFX_SECONDARY = 8u;
        ITEM_PICKUP_ID = item_id;
    }
    /* T-447: Gauntlet item ids $25.. are awards, not inventory slots. */
    if (gia_of_item(item_id) != 0xFFu) {
        gg_award_ext_item(item_id);
        return;
    }
    const unsigned char idx = (unsigned char)(item_id & 0x3Fu);
    /* ItemIdToSlot/ItemIdToDescriptor have 36 base entries; mask to safe
     * range. T-317 extends the Remix drop set with $24 = red rupee
     * (20) without changing the extracted NES tables. */
    const unsigned char red_rupee =
        (unsigned char)(game_profile_is_remix() && idx == 0x24u);
    const unsigned char item_slot =
        (idx < 36u) ? ItemIdToSlot[idx] : (red_rupee ? 0x20u : 0u);
    const unsigned char descriptor =
        (idx < 36u) ? ItemIdToDescriptor[idx] : (red_rupee ? 0x10u : 0x01u);
    ITEM_VALUE_SCRATCH = (uint8_t)(descriptor & 0x0Fu);
    {
        const unsigned char item_class =
            (unsigned char)(descriptor & 0xF0u);
        if (item_class != 0u) {
            item_check_class1(item_slot, item_class);
            return;
        }
    }
    if (item_slot == 0x11u || item_slot == 0x10u ||
        item_slot == 0x1Au || item_slot == 0x1Bu) {
        item_take_class0_complex(item_slot);
        return;
    }
    core_set_item_value((unsigned int)(unsigned char)ITEM_VALUE_SCRATCH,
                        (unsigned int)item_slot);
}

/* T315: reuse the safe Magical Sword item metadata for the existing lift/audio
 * owner, then publish the native Master Sword tier. Renderer uses the earned
 * tier for the custom sword art; the legacy pickup ID remains in table bounds. */
unsigned char item_take_master_sword_for_player(unsigned char player)
{
    if (!game_profile_is_remix() || ITEM_SWORD_LEVEL >= 4u) {
        return 0u;
    }
    item_take_item_for_player(3u, player);
    ITEM_SWORD_LEVEL = 4u;
    return 1u;
}
