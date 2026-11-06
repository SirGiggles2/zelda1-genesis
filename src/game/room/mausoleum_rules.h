#ifndef MAUSOLEUM_RULES_H
#define MAUSOLEUM_RULES_H
/* T315 native room-lifetime identity; persistent completion belongs to
 * the existing per-quest OW room secret flag. No NES address aliases. */
typedef struct {
    unsigned short killed, active;
    unsigned char identities[6];
    unsigned char motion, art_loaded;
} MausoleumState;
static unsigned char mausoleum_guard_id(const MausoleumState *s,unsigned char slot) {
    unsigned char n=(unsigned char)(slot-1u);
    return (unsigned char)((s->identities[n>>1]>>((n&1u)*4u))&15u);
}
static void mausoleum_assign(MausoleumState *s,unsigned char slot,unsigned char id) {
    unsigned char n=(unsigned char)(slot-1u),shift=(unsigned char)((n&1u)*4u);
    s->identities[n>>1]=(unsigned char)((s->identities[n>>1]&~(15u<<shift))|(id<<shift));
    s->active|=(unsigned short)(1u<<slot);
}
static void mausoleum_mark_killed(MausoleumState *s,unsigned char id) {
    if(id<16u)s->killed|=(unsigned short)(1u<<id);
}
static unsigned char mausoleum_can_push(const MausoleumState *s,unsigned char bracelet) {
    return (unsigned char)(s->killed==65535u && bracelet && !s->motion);
}
static unsigned char mausoleum_open(MausoleumState *s) {
    if(s->motion)return 0u;
    s->killed=65535u;s->active=0u;s->motion=1u;
    return 1u;
}
#endif
