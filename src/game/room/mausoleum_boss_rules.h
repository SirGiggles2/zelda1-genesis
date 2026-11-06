#ifndef MAUSOLEUM_BOSS_RULES_H
#define MAUSOLEUM_BOSS_RULES_H
#include "mausoleum_boss.h"

/* Pure encounter arithmetic; health arithmetic is wider than legacy bytes. */
static inline unsigned short mb_damage_remaining(unsigned short hp, unsigned short maximum,
                                                 unsigned char role, unsigned int damage) {
    unsigned short floor = role == MB_MAIN ? maximum / 2u : role == MB_CHILD ? maximum / 4u : 0u;
    return damage >= hp - floor ? floor : (unsigned short)(hp - damage);
}

static inline unsigned char mb_volley_max(unsigned short hp, unsigned short maximum,
                                          unsigned char role) {
    if (role == MB_MAIN) {
        return (unsigned long)hp * 5u > (unsigned long)maximum * 4u ? 3u : 5u;
    }
    return role == MB_CHILD ? 2u : 0u;
}

static inline unsigned char mb_throw_capacity(unsigned char free_slots, unsigned char family) {
    unsigned char reserved = family < 4u ? 4u - family : 0u;
    return free_slots > reserved ? free_slots - reserved : 0u;
}

static inline unsigned short mb_split_child_hp(unsigned short hp, unsigned char second) {
    return second ? hp - hp / 2u : hp / 2u;
}

static inline unsigned char mb_victory(unsigned char family, unsigned char thrown) {
    return !family && !thrown;
}

static inline unsigned char mb_is_split_pose(unsigned char pose) {
    return pose == MB_BRACE || pose == MB_COMPRESS || pose == MB_BURST;
}

static inline unsigned char mb_rest_due(unsigned char throws_since_rest) {
    return throws_since_rest >= 2u;
}

static inline unsigned char mb_next_throw_pose(unsigned char pose) {
    switch (pose) {
    case MB_WINDUP:
        return MB_HOLD;
    case MB_HOLD:
        return MB_RELEASE;
    case MB_RELEASE:
        return MB_RECOVER;
    default:
        return MB_WALK;
    }
}

static inline short mb_separate_position(unsigned char origin, unsigned char target,
                                         unsigned char elapsed) {
    return (short)origin + ((short)target - origin) * elapsed / 12;
}
static inline unsigned char mb_reward_reentry(unsigned char defeated, unsigned char sword_tier) {
    return !defeated ? MBR_NONE : sword_tier >= 4u ? MBR_TAKEN : MBR_READY;
}

static inline unsigned char mb_reward_touch(short player_x, short player_y) {
    short dx = player_x + 8 - 128;
    short dy = player_y + 12 - 160;
    return dx >= -12 && dx <= 12 && dy >= -12 && dy <= 12;
}

static inline short mb_reward_throw_position(short origin, short target, unsigned char elapsed) {
    return origin + (target - origin) * elapsed / 32;
}

/* T-315 intro (user 2026-11-04). The boss starts at the back of the arena and,
 * while the name card shows, winds up and throws four guards in two symmetric
 * pairs; the party stays halted until the card is gone and all have landed.
 * Body: 64px frame X-24..X+40 (enemy_render emit_mausoleum_actor, scale 4),
 * opaque art rows 3..58. Measured live (build/t315/agent_boss/intro, Y133
 * screenshot): the back wall's last row is image row 82 (play y79) and the
 * first opaque body row drew at image row 92, i.e. play y = Y - 44. Y124
 * puts that row on the first floor row (y80): flush with the back wall.
 */
#define MB_INTRO_X 120u
#define MB_INTRO_Y 124u
#define MB_INTRO_THROWS 4u
#define MB_INTRO_VOLLEYS 2u
#define MB_INTRO_WINDUP_TICKS 16u
#define MB_INTRO_HOLD_TICKS 16u
#define MB_INTRO_RELEASE_TICKS 4u
#define MB_INTRO_FLIGHT_TICKS 48u
#define MB_INTRO_NO_VOLLEY 0xFFu
#define MB_INTRO_FIRST_LAUNCH 32u
#define MB_INTRO_LAST_LAUNCH 64u
/* Landing clearance from every party body (foot anchors, Chebyshev), wider
 * than the 13px dormant-statue touch test in mausoleum_boss_intercept_update. */
#define MB_INTRO_CLEAR 24
#define MB_INTRO_SPOTS 8u
#define MB_INTRO_NO_SPOT 0xFFu

/* Thrown-statue flight (all throws): linear origin->target over the flight,
 * lifted by a parabolic arc e*(48-e)/24 (peak 24px). Signed throughout. */
static inline short mb_flight_position(unsigned char origin, unsigned char target,
                                       unsigned char elapsed) {
    return (short)((int)origin + ((int)target - (int)origin) * (int)elapsed /
                   (int)MB_INTRO_FLIGHT_TICKS);
}

static inline short mb_flight_arc(unsigned char elapsed) {
    return (short)((int)elapsed * ((int)MB_INTRO_FLIGHT_TICKS - (int)elapsed) / 24);
}

static inline unsigned char mb_intro_launch(unsigned char volley) {
    return volley ? MB_INTRO_LAST_LAUNCH : MB_INTRO_FIRST_LAUNCH;
}

static inline unsigned char mb_intro_volley_at(unsigned char tick) {
    for (unsigned char volley = 0u; volley < MB_INTRO_VOLLEYS; ++volley) {
        if (tick == mb_intro_launch(volley)) {
            return volley;
        }
    }
    return MB_INTRO_NO_VOLLEY;
}

/* Left-half landing spots in preference order; the right half mirrors them
 * about the arena center (x + 8 + mirror + 8 == 256). Spot 0 is the back
 * pair beside the body, spot 1 the front pair beside the emblem's lower half.
 * All clear the emblem (96..160 x 128..192), the body and the bottom exit. */
static const unsigned char mb_intro_spot_xy[MB_INTRO_SPOTS][2] = {
    {40u, 104u}, {40u, 176u}, {64u, 140u}, {24u, 140u},
    {72u, 96u}, {72u, 200u}, {24u, 96u}, {24u, 208u}
};

/* Guard index 0..3 (volley * 2 + side), spot k -> foot anchor. */
static inline unsigned char mb_intro_spot_x(unsigned char index, unsigned char k) {
    const unsigned char x = mb_intro_spot_xy[k][0];
    return (index & 1u) ? (unsigned char)(240u - x) : x;
}

static inline unsigned char mb_intro_spot_y(unsigned char index, unsigned char k) {
    (void)index;
    return mb_intro_spot_xy[k][1];
}

/* Preferred anchors: back pair for volley 0, front pair for volley 1. */
static inline unsigned char mb_intro_target_x(unsigned char index) {
    return mb_intro_spot_x(index, (index & 2u) ? 1u : 0u);
}

static inline unsigned char mb_intro_target_y(unsigned char index) {
    return mb_intro_spot_y(index, (index & 2u) ? 1u : 0u);
}

static inline unsigned char mb_intro_clear(short tx, short ty, short px, short py, short margin) {
    const short dx = px - tx, dy = py - ty;
    return dx <= -margin || dx >= margin || dy <= -margin || dy >= margin;
}

/* First spot for guard `index` (preferred anchor first, then the side's
 * list) clear of every body in xs/ys[0..count) by MB_INTRO_CLEAR. */
static inline unsigned char mb_intro_pick(unsigned char index, const short *xs,
                                          const short *ys, unsigned char count) {
    const unsigned char preferred = (index & 2u) ? 1u : 0u;
    for (unsigned char n = 0u; n < MB_INTRO_SPOTS; ++n) {
        const unsigned char k = n == 0u ? preferred : (n <= preferred ? n - 1u : n);
        unsigned char ok = 1u;
        for (unsigned char i = 0u; i < count && ok; ++i) {
            ok = mb_intro_clear(mb_intro_spot_x(index, k), mb_intro_spot_y(index, k),
                                xs[i], ys[i], MB_INTRO_CLEAR);
        }
        if (ok) {
            return k;
        }
    }
    return MB_INTRO_NO_SPOT;
}

/* Windup, hold, then release around each launch; rest otherwise. */
static inline unsigned char mb_intro_pose(unsigned char tick) {
    for (unsigned char volley = 0u; volley < MB_INTRO_VOLLEYS; ++volley) {
        const unsigned char launch = mb_intro_launch(volley);
        if (tick >= launch && tick < launch + MB_INTRO_RELEASE_TICKS) {
            return MB_RELEASE;
        }
    }
    for (unsigned char volley = 0u; volley < MB_INTRO_VOLLEYS; ++volley) {
        const unsigned char launch = mb_intro_launch(volley);
        if (tick + MB_INTRO_HOLD_TICKS >= launch && tick < launch) {
            return MB_HOLD;
        }
        if (tick + MB_INTRO_HOLD_TICKS + MB_INTRO_WINDUP_TICKS >= launch && tick < launch) {
            return MB_WINDUP;
        }
    }
    return MB_REST;
}

/* Tick on which the last intro guard lands (flight, then one landing tick). */
static inline unsigned char mb_intro_last_landing(void) {
    return MB_INTRO_LAST_LAUNCH + MB_INTRO_FLIGHT_TICKS + 1u;
}

/* The party is released once the name card is gone and nothing is airborne. */
static inline unsigned char mb_intro_done(unsigned char tick, unsigned short airborne,
                                          unsigned char banner) {
    return tick > MB_INTRO_LAST_LAUNCH && !airborne && !banner;
}
#endif
