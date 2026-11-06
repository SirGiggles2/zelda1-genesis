#ifndef GROUND_SHADOW_H
#define GROUND_SHADOW_H

/* Explicit screen-space ground projection, independent of raised pose art. */
typedef struct {
    short x, y;
    unsigned char body_slot;
} ground_shadow_actor_t;

/* Startup triangle scratch ends1515; ring art ends1534. */
#define GROUND_SHADOW_TILE 1534u
void ground_shadow_upload(void);
/* Shared bounded decorative tail: never displaces gameplay descriptors. */
unsigned short world_decor_append(unsigned short first,unsigned short last,
    const ground_shadow_actor_t *actors,unsigned char count,
    unsigned char size,unsigned short attr);
/* Native sweep/limiter contract: first is the exclusive physical bound,
 * with its retained hidden terminator or SMART/NES rotated tail; fixed
 * player halves are protected. Returns the new exclusive bound. The VDP
 * may clip optional footprints after admitting all preceding gameplay. */
unsigned short ground_shadow_append(unsigned short first, unsigned short last,
    const ground_shadow_actor_t *actors, unsigned char count);
#endif
