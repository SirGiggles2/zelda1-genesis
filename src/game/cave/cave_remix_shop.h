/* cave_remix_shop.h — MD Remix shop and money-game extensions.
 *
 * T-325 repeat store purchases (buy out the shop in one visit).
 * T-326 reset rupee near the door rearms the money game.
 * T-327 prepaid 10/50/100 stakes, NES amounts scaled by stake/10,
 *       gold shield prize at the 100 stake.
 *
 * Every entry point is a no-op (returns 0) in the Original profile, so
 * cave_dispatch.c keeps the NES path byte-for-byte in Original.
 */
#ifndef CAVE_REMIX_SHOP_H
#define CAVE_REMIX_SHOP_H

#ifdef __cplusplus
extern "C" {
#endif

/* End of InitCaveContinue (wares, prices, flags and shuffle loaded). */
void cave_remix_shop_init(void);
/* Person state 0. Returns 1 when the Remix money game wrote its own
 * price row (state advanced); 0 = run the NES transfer. */
unsigned char cave_remix_shop_transfer_prices(void);
/* Person state 2 ware scan. Returns 1 when Remix handled it. */
unsigned char cave_remix_shop_talk(void);
/* Person state 8 (NES DoNothing): reset rupee touch. */
void cave_remix_shop_idle(void);
/* Ware draw pass: reset rupee sprite. */
void cave_remix_shop_draw(void);

#ifdef __cplusplus
}
#endif

#endif /* CAVE_REMIX_SHOP_H */
