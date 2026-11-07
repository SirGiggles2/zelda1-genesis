/* cave_remix_shop.c — MD Remix shop and money-game extensions.
 *
 * NES source: Z_01.asm InitCaveContinue, UpdateCavePersonState_
 *   TalkOrShopOrDoorCharge, UpdateCavePersonState_HintOrMoneyGame,
 *   TakeItem (ItemIdToSlot / ItemIdToDescriptor classes).
 * Drained C: cave_dispatch.c (cave_init_person, cave_update_talk_shop_or_
 *   door_charge, cave_update_hint_or_money_game).
 * Coverage: PARTIAL (Remix-only additions; Original keeps the NES path).
 * Stance: EXTEND, gated on game_profile_is_remix().
 *
 * T-325 (user 2026-11-05): buy out the whole shop in one visit. After a
 *   purchase the shopkeeper stays. Items that can no longer be held
 *   (owned one-time upgrades, a full potion) are hidden; refillables
 *   (bombs, arrows, keys, hearts, potion refill) stay and the shop keeps
 *   the money when buying would do nothing.
 * T-327: the three spots first offer stakes 10/50/100. Paying one arms the
 *   NES pick-one-of-three game with every NES amount scaled by stake/10.
 *   At the 100 stake the +500 spot becomes the gold shield (shield 2)
 *   while the player does not own it.
 * T-326: after a reveal a free rupee near the door returns the game to
 *   the stake shelf with a new shuffle.
 */
#include "cave_remix_shop.h"
#include "cave_dispatch.h"
#include "cave_state.h"
#include "core/core_dispatch.h"
#include "items/item_dispatch.h"
#include "world/draw_dispatch.h"
#include "world/progress_dispatch.h"
#include "world/transfer_buf_drain.h"
#include "../../state/game_profile.h"
#include "../../state/player_state.h"
#include "../../state/inventory.h"
#include "../../state/room_state.h"
#include "../gauntlet/gauntlet_runtime.h"   /* Gauntlet shop (T-436) */

#define INV(a) RAM(a) /* native_ram bulk:dyn_addr */

extern const unsigned char ItemIdToSlot[];
extern const unsigned char ItemIdToDescriptor[];

/* Items ($0657 + ItemIdToSlot). Addresses per Variables.inc Items table. */
#define ITEMS_BASE       0x0657u
#define INV_BOMBS        0x0658u   /* slot $01 */
#define INV_ARROW        0x0659u   /* slot $02 */
#define INV_POTION       0x065Eu   /* slot $07 */
#define INV_MAGIC_KEY    0x0664u   /* slot $0D */
#define INV_HEARTS       0x066Fu   /* containers-1 (hi) / filled-1 (lo) */
#define INV_HEART_PART   0x0670u
#define INV_ARROW_AMMO   0x0677u   /* Redux saved arrow count */
#define INV_SHIELD       0x0676u   /* slot $1F: 1 magical, 2 gold (Remix) */
#define INV_MAX_BOMBS    0x067Cu

#define ITEM_NONE        0x3Fu
#define ITEM_RUPEE       0x18u
#define ITEM_MSHIELD     0x1Cu
#define ITEM_WOOD_ARROW  0x08u
#define ITEM_SILVER_ARROW 0x09u

/* One state byte (BSS budget). */
#define RS_STAKE_MASK    0x03u     /* 0 = stake shelf, 1..3 = paid stake */
#define RS_LATCH_SHIFT   2u
#define RS_LATCH_MASK    0x0Cu     /* just-used ware + 1: ignored until vacated */
#define RS_GOLD_SHIFT    4u
#define RS_GOLD_MASK     0x30u     /* gold shield spot + 1 */
#define RS_DONE          0x40u     /* money game revealed */
#define RS_ROW_DIRTY     0x80u     /* price row awaits a free transfer buffer */
static unsigned char s_rs;

static const unsigned char k_stakes[3] = { 10u, 50u, 100u };

/* Cave reset rupee, beside the cave entrance (door gap x $70..$87). */
#define RS_RESET_X       0x58u
#define RS_RESET_Y       0xC0u

#define TILE_SPACE       0x24u
#define TILE_PLUS        0x2Bu     /* Redux glyphs (cave_prepend_sign_to_price) */
#define TILE_MINUS       0x2Fu
#define TILE_REDUX_X     0x62u

/* ---- kinds -------------------------------------------------------- */

/* T-436: the Gauntlet shop runs this stay-open owner in both profiles. */
static unsigned char rs_on(void)
{
    return (unsigned char)(game_profile_is_remix() || gg_shop_here());
}

/* T-436 Gauntlet shop: the shelf always shows three wares. */
static void rs_gg_refill(void)
{
    unsigned char w[3], p[3], i;
    for (i = 0u; i < CAVE_WARES_PER_ROOM; ++i) {
        w[i] = (unsigned char)(CAVE_WARE_ITEM(i) & 0x3Fu);
        p[i] = CAVE_PRICE(i);
    }
    if (!gg_shop_refill(w, p)) return;
    for (i = 0u; i < CAVE_WARES_PER_ROOM; ++i) {
        CAVE_WARE_ITEM(i) = (unsigned char)((CAVE_WARE_ITEM(i) & 0xC0u) | w[i]);
        CAVE_PRICE(i) = p[i];
    }
}

static unsigned char rs_is_money_game(void)
{
    return (unsigned char)((cave_flags_get() & 0x30u) == 0x20u &&
                           cave_room_type_get() < 0x7Bu);
}

static unsigned char rs_is_priced_shop(void)
{
    const unsigned char f = cave_flags_get();
    return (unsigned char)((f & 0x30u) == 0u && (f & 0x02u));
}

/* ---- currency ----------------------------------------------------- */

static unsigned short rs_balance(void)
{
    const long v = (long)inventory_rupees_current() +
                   (long)F_NES_RUPEES_TO_ADD - (long)F_ram_067E;
    return (unsigned short)(v < 0 ? 0 : v);
}

/* Rolling HUD count while the byte queue can hold it, else settle at once. */
static void rs_debit(unsigned short n)
{
    if (n == 0u) return;
    if ((unsigned short)F_ram_067E + n <= 0xFFu) core_post_debit(n);
    else inventory_rupee_debit_immediate(n);
}

static void rs_credit(unsigned short n)
{
    if (n == 0u) return;
    if ((unsigned short)F_NES_RUPEES_TO_ADD + n <= 0xFFu) core_post_credit(n);
    else inventory_rupee_credit_immediate(n);
}

/* ---- usefulness (shop) -------------------------------------------- */

static unsigned char rs_hearts_full(void)
{
    const unsigned char hv = INV(INV_HEARTS);
    return (unsigned char)((hv & 0x0Fu) >= (hv >> 4) && INV(INV_HEART_PART) == 0xFFu);
}

static unsigned char rs_is_arrow(unsigned char item)
{
    return (unsigned char)(item == ITEM_WOOD_ARROW || item == ITEM_SILVER_ARROW);
}

/* Buying would change nothing. Mirrors TakeItem's class handling. */
static unsigned char rs_useless(unsigned char item)
{
    /* T-447: Gauntlet item ids ($25..) are past the 36-entry NES tables;
     * the Gauntlet shop refill already keeps only useful ones. */
    if (item >= 36u) return 0u;
    const unsigned char slot = ItemIdToSlot[item];
    const unsigned char desc = ItemIdToDescriptor[item];
    const unsigned char cls = (unsigned char)(desc & 0xF0u);
    const unsigned char val = (unsigned char)(desc & 0x0Fu);
    const unsigned char cur = INV(ITEMS_BASE + slot);
    if (rs_is_arrow(item)) {
        /* Redux ShopArrow: a successful arrow ware also grants 30 shots. */
        const unsigned char cap = item_arrow_ammo_cap();
        return (unsigned char)(cur >= val && INV(INV_ARROW_AMMO) >= cap);
    }
    if (cls == 0x00u) return (unsigned char)(cur != 0u);
    if (cls == 0x20u) return (unsigned char)(cur >= val);
    if (cls == 0x10u) {
        switch (slot) {
        case 0x01u: return (unsigned char)(INV(INV_BOMBS) >= INV(INV_MAX_BOMBS));
        case 0x07u: return (unsigned char)(INV(INV_POTION) >= 2u);
        case 0x17u: return (unsigned char)(INV(INV_MAGIC_KEY) != 0u || cur == 0xFFu);
        case 0x14u: case 0x19u: return rs_hearts_full();
        case 0x18u: return (unsigned char)((INV(INV_HEARTS) >> 4) >= 0x0Fu);
        default: return 0u;
        }
    }
    return 0u;
}

/* Hide what can never be bought again this visit; refillables stay. */
static unsigned char rs_hideable(unsigned char item)
{
    if (item >= 36u) return 0u;   /* T-447: Gauntlet item ids */
    const unsigned char cls = (unsigned char)(ItemIdToDescriptor[item] & 0xF0u);
    return (unsigned char)(cls != 0x10u && !rs_is_arrow(item) && rs_useless(item));
}

/* Returns 1 if any ware was hidden. */
static unsigned char rs_hide_pass(void)
{
    unsigned char i, changed = 0u;
    for (i = 0u; i < CAVE_WARES_PER_ROOM; ++i) {
        const unsigned char item = (unsigned char)(CAVE_WARE_ITEM(i) & 0x3Fu);
        if (item == ITEM_NONE || !rs_hideable(item)) continue;
        CAVE_WARE_ITEM(i) = 0xFFu;
        CAVE_PRICE(i) = 0u;
        changed = 1u;
    }
    return changed;
}

static unsigned char rs_wares_left(void)
{
    unsigned char i, n = 0u;
    for (i = 0u; i < CAVE_WARES_PER_ROOM; ++i)
        if ((CAVE_WARE_ITEM(i) & 0x3Fu) != ITEM_NONE) ++n;
    return n;
}

/* ---- price row ------------------------------------------------------ */

/* Right-aligned value with the sign beside its leading digit. */
static void rs_put(unsigned char slot, unsigned short v,
                   unsigned char sign, unsigned char blank)
{
    unsigned char c[4] = { TILE_SPACE, TILE_SPACE, TILE_SPACE, TILE_SPACE };
    const unsigned char off = (unsigned char)(slot * 4u);
    if (!blank) {
        unsigned char lead = 3u;
        c[3] = (unsigned char)(v % 10u);
        if (v >= 10u) { c[2] = (unsigned char)((v / 10u) % 10u); lead = 2u; }
        if (v >= 100u) { c[1] = (unsigned char)((v / 100u) % 10u); lead = 1u; }
        if (sign != TILE_SPACE) c[lead - 1u] = sign;
    }
    CAVE_TRANSFER_BUF_PRICE_SIGN(off) = c[0];
    CAVE_TRANSFER_BUF_PRICE_HUNDREDS(off) = c[1];
    CAVE_TRANSFER_BUF_PRICE_TENS(off) = c[2];
    CAVE_TRANSFER_BUF_PRICE_UNITS(off) = c[3];
}

static unsigned char rs_stake(void)
{
    const unsigned char s = (unsigned char)(s_rs & RS_STAKE_MASK);
    return s ? k_stakes[s - 1u] : 0u;
}

static unsigned char rs_gold_slot(void)
{
    return (unsigned char)(((s_rs & RS_GOLD_MASK) >> RS_GOLD_SHIFT));
}

static unsigned char rs_is_gain(unsigned char base)
{
    /* NES sign rule (PrependSignToPrice): $14 / $32 are the wins. */
    return (unsigned char)(base == 0x14u || base == 0x32u);
}

/* Fill the dynamic transfer buffer for the current phase. */
static void rs_fill_row(void)
{
    unsigned char i;
    cave_copy_price_list_template();
    /* The "X" before the prices: Redux glyph, or NES tile $21 (Original). */
    F_M8_DYN_TILE_BUF_0305_R2 = game_profile_is_remix() ? TILE_REDUX_X : 0x21u;
    for (i = 0u; i < CAVE_WARES_PER_ROOM; ++i) {
        if (rs_is_money_game()) {
            const unsigned char stake = rs_stake();
            if (stake == 0u) {
                rs_put(i, k_stakes[i], TILE_SPACE, 0u);           /* shelf */
            } else if (!(s_rs & RS_DONE)) {
                rs_put(i, stake, TILE_MINUS, 0u);                 /* armed */
            } else {
                const unsigned char base = CAVE_PRIZE_ORDER(i);
                const unsigned char gold = (unsigned char)(rs_gold_slot() == i + 1u);
                rs_put(i, (unsigned short)base * (stake / 10u),
                       rs_is_gain(base) ? TILE_PLUS : TILE_MINUS, gold);
            }
        } else {
            const unsigned char price = CAVE_PRICE(i);
            rs_put(i, price, TILE_SPACE, (unsigned char)(price == 0u));
        }
    }
}

/* Queue the row; it is written when no other transfer record is pending
 * (same guard as World_ChangeRupees), so a HUD record is never clobbered. */
static void rs_flush_row(void)
{
    if (!(s_rs & RS_ROW_DIRTY)) return;
    if (ROOM_TRANSFER_BUF_SELECT != 0u || transfer_buf_dyn_busy()) return;
    rs_fill_row();
    ROOM_TRANSFER_BUF_SELECT = 10u;
    s_rs = (unsigned char)(s_rs & ~RS_ROW_DIRTY);
}

/* ---- touches ---------------------------------------------------------- */

static unsigned char rs_latched(void)
{
    return (unsigned char)((s_rs & RS_LATCH_MASK) >> RS_LATCH_SHIFT);
}

static void rs_latch(unsigned char i)
{
    s_rs = (unsigned char)((s_rs & ~RS_LATCH_MASK) | ((i + 1u) << RS_LATCH_SHIFT));
}

static unsigned char rs_touch_box(unsigned char px, unsigned char py, unsigned char state)
{
    if ((state & 0xC0u) == 0x40u) return 0u;
    return (unsigned char)(core_abs((unsigned char)(py + 3u - RS_RESET_Y)) < 9u &&
                           core_abs((unsigned char)(px - RS_RESET_X)) < 9u);
}

static unsigned char rs_reset_touched(void)
{
    unsigned char p;
    if (rs_touch_box((unsigned char)F_ram_0070_R, (unsigned char)F_ram_0084_R,
                     (unsigned char)CAVE_LINK_ACTION_TIMER)) return 1u;
    for (p = 1u; p < g_player_count; ++p) {
        const PlayerState *a = &PLAYER(p);
        if (rs_touch_box((unsigned char)a->x, (unsigned char)a->y, a->state)) return 1u;
    }
    return 0u;
}

/* ---- entry points ----------------------------------------------------- */

void cave_remix_shop_init(void)
{
    s_rs = 0u;
    if (!rs_on()) return;
    if (gg_shop_here()) rs_gg_refill();
    else if (rs_is_priced_shop()) (void)rs_hide_pass();
}

unsigned char cave_remix_shop_transfer_prices(void)
{
    /* Priced shops keep the NES writer (hidden wares carry price 0 = blank). */
    if (!game_profile_is_remix() || !rs_is_money_game()) return 0u;
    if (!(cave_flags_get() & 0x08u)) return 0u;
    /* As WritePricesTransferBuf: delay 10, cue selector 10, next state. */
    rs_fill_row();
    CAVE_DELAY_TIMER = 10u;
    core_cue_transfer_buf_and_advance_state(10u);
    return 1u;
}

static void rs_money_touch(unsigned char i, unsigned char taker)
{
    const unsigned char stake = rs_stake();
    if (stake == 0u) {
        /* Shelf: pay the stake (prepaid), then arm a fresh NES shuffle. */
        const unsigned char want = k_stakes[i];
        unsigned char j, gold = 0u;
        if (rs_balance() < want) return;
        rs_debit(want);
        cave_money_game_shuffle();
        if (want == 100u && INV(INV_SHIELD) < 2u) {
            for (j = 0u; j < CAVE_WARES_PER_ROOM; ++j)
                if (CAVE_PRIZE_ORDER(j) == 0x32u) gold = (unsigned char)(j + 1u);
        }
        s_rs = (unsigned char)((i + 1u) | RS_ROW_DIRTY | (gold << RS_GOLD_SHIFT));
        rs_latch(i);
        CAVE_TEXT_TICK_SFX = 8u;
        return;
    }
    /* Armed: reveal every spot, settle the chosen one (NES Branch 3). */
    {
        const unsigned char base = CAVE_PRIZE_ORDER(i);
        const unsigned short amount = (unsigned short)base * (stake / 10u);
        const unsigned char gold = rs_gold_slot();
        F_CAVE_SELECTED_WARE_INDEX_R = i;
        s_rs = (unsigned char)(s_rs | RS_DONE | RS_ROW_DIRTY);
        if (gold) CAVE_WARE_ITEM(gold - 1u) =
            (unsigned char)((CAVE_WARE_ITEM(gold - 1u) & 0xC0u) | ITEM_MSHIELD);
        CAVE_TEXT_TICK_SFX = 8u;
        if (gold == i + 1u) {
            /* Lift the shield (sets magical=1), then promote to gold. */
            item_take_item_for_player(ITEM_MSHIELD, taker);
            INV(INV_SHIELD) = 2u;
            CAVE_WARE_ITEM(i) = 0xFFu;
        } else if (rs_is_gain(base)) {
            rs_credit((unsigned short)(stake + amount));
        } else if (amount > stake) {
            rs_debit((unsigned short)(amount - stake));
        }
        CAVE_PERSON_STATE = 8u;
    }
}

static void rs_shop_touch(unsigned char i, unsigned char item, unsigned char taker)
{
    const unsigned char price = CAVE_PRICE(i);
    if (rs_useless(item)) return;                 /* keep the money */
    if (rs_balance() < price) return;
    rs_debit(price);
    progress_set_room_flag_uw_item_state();
    item_take_item_for_player(item, taker);
    /* Redux arrows.asm:ShopArrow, as in the NES-path purchase. */
    if (rs_is_arrow(item)) item_add_arrow_ammunition(30u);
    rs_latch(i);
    if (gg_shop_here()) {
        /* T-436: the old man stays; the bought slot is restocked at once
         * (the latch keeps a standing buyer from buying the new ware). */
        gg_shop_bought(item);
        CAVE_WARE_ITEM(i) = (unsigned char)(CAVE_WARE_ITEM(i) | 0x3Fu);
        rs_gg_refill();
        s_rs = (unsigned char)(s_rs | RS_ROW_DIRTY);
        return;
    }
    (void)rs_hide_pass();
    if (rs_wares_left() == 0u) {
        /* Sold out: the NES close-up (blank row, delay, hide person). */
        core_cue_transfer_buf_and_advance_state(30u);
        CAVE_DELAY_TIMER = 64u;
        cave_clear_prices_flag();
        return;
    }
    s_rs = (unsigned char)(s_rs | RS_ROW_DIRTY);
}

unsigned char cave_remix_shop_talk(void)
{
    signed int i;
    const unsigned char money = rs_is_money_game();
    if (!rs_on() || (money && !game_profile_is_remix())) return 0u;
    if (!money && !rs_is_priced_shop()) return 0u;
    rs_flush_row();
    /* The ware just bought/paid stays inert until vacated, so standing
     * still never repeats it; walking to another ware acts at once. */
    if (rs_latched() &&
        cave_ware_toucher_at(cave_ware_x((unsigned char)(rs_latched() - 1u))) == PLAYER_REF_NONE)
        s_rs = (unsigned char)(s_rs & ~RS_LATCH_MASK);
    for (i = 2; i >= 0; --i) {
        const unsigned char item = (unsigned char)(CAVE_WARE_ITEM(i) & 0x3Fu);
        unsigned char taker;
        if (item == ITEM_NONE || rs_latched() == (unsigned char)(i + 1)) continue;
        taker = cave_ware_toucher_at(cave_ware_x((unsigned char)i));
        if (taker == PLAYER_REF_NONE) continue;
        F_CAVE_SELECTED_WARE_INDEX_R = (unsigned char)i;
        if (money) rs_money_touch((unsigned char)i, taker);
        else rs_shop_touch((unsigned char)i, item, taker);
        return 1u;
    }
    return 1u;
}

void cave_remix_shop_idle(void)
{
    unsigned char i;
    if (!game_profile_is_remix() || !rs_is_money_game()) return;
    rs_flush_row();
    if (!(s_rs & RS_DONE) || !rs_reset_touched()) return;
    /* Back to the stake shelf: rupees on every spot, stake prices. */
    for (i = 0u; i < CAVE_WARES_PER_ROOM; ++i)
        CAVE_WARE_ITEM(i) = (unsigned char)((CAVE_WARE_ITEM(i) & 0xC0u) | ITEM_RUPEE);
    s_rs = RS_ROW_DIRTY;
    CAVE_PERSON_STATE = 2u;
    CAVE_TEXT_TICK_SFX = 8u;
}

void cave_remix_shop_draw(void)
{
    if (!game_profile_is_remix() || !rs_is_money_game()) return;
    if (!(s_rs & RS_DONE) || CAVE_PERSON_STATE != 8u) return;
    F_ram_0083_R2 = RS_RESET_X;               /* ObjX+19 */
    F_ram_0097_R2 = RS_RESET_Y;               /* ObjY+19 */
    draw_animate_item_object(ITEM_RUPEE, 19u);
}
