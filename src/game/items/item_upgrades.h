#ifndef ITEM_UPGRADES_H
#define ITEM_UPGRADES_H

#include "platform_abi.h"
#include "../../state/game_profile.h"

/* T-418. NES source: inventory tiers / HandleShotBlocked / WieldCandle.
 * Drained C: existing cave, fire and weapon-collision owners.
 * Coverage: PARTIAL (user-requested Remix extensions). Stance: EXTEND.
 * Named inventory fields remain the existing transitional inventory owner;
 * these predicates introduce no independent state or save representation. */
static inline unsigned char item_upgrade_boomerang(void)
{ return (unsigned char)(game_profile_is_remix() && F_ram_0675_N != 0u); }
static inline unsigned char item_upgrade_candle(void)
{ return (unsigned char)(game_profile_is_remix() && F_ram_065B_N == 2u); }
static inline unsigned char item_upgrade_wand(void)
{ return (unsigned char)(game_profile_is_remix() && F_NES_INV_BOOK_R != 0u); }
static inline unsigned char item_upgrade_wand_weapon(unsigned int slot)
{
    if (!item_upgrade_wand()) return 0u;
    return (unsigned char)((slot == 14u && (F_ram_00AC_X2(slot) & 0x80u)) ||
        (slot == 18u && F_ram_00AC_X2(slot) >= 0x32u && F_ram_00AC_X2(slot) < 0x40u));
}
static inline unsigned char item_upgrade_is_bubble(unsigned char type)
{ return (unsigned char)(type >= 0x2Bu && type <= 0x2Du); }

/* Light arrow (user 2026-11-06, Ganon's Gauntlet, Remix only): InvArrow 3,
 * the upgrade after Silver Arrows. Nothing else stores 3 in $0659 (only the
 * Gauntlet award grants it). 2x silver damage; pierces Darknut armor.
 * Sprite/icon palette follows the shared "InvArrow - 1" rule (NES sub-pal 2);
 * ART HOOK: dedicated light-arrow tiles replace that once delivered. */
static inline unsigned char item_light_arrow(void)
{ return (unsigned char)(game_profile_is_remix() && F_ram_0659_N == 3u); }
/* Slot $12 is the player arrow while its state is $1x (flight) or $2x
 * (spark); $3x+ is the rod. */
static inline unsigned char item_light_arrow_weapon(unsigned int slot)
{
    return (unsigned char)(slot == 18u && item_light_arrow() &&
        ((F_ram_00AC_X2(slot) & 0xF0u) == 0x10u || (F_ram_00AC_X2(slot) & 0xF0u) == 0x20u));
}
/* Player arrow hit points: wooden 32, silver 64, light 128. */
static inline unsigned char item_arrow_damage(void)
{ return (unsigned char)(F_ram_0659_N == 1u ? 32u : item_light_arrow() ? 128u : 64u); }

#endif
