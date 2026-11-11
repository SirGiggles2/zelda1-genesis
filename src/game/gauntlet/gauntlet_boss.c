/* NES source: Z_07.asm:5227 ObjectTypeToHpPairs (InitObject HP),
 *             Z_01.asm:2577 ObjTypeToDamagePoints (HarmLink),
 *             Z_04.asm ShootFireball / UpdateFireball (aim + q-speeds).
 * Drained C: enemy_loop.c native_init_obj_hp, link_collision_dispatch.c
 *            link_collision_harm_link, enemy_projectile_runtime.c
 *            enrt_shoot_fireball / enrt_update_fireball state 0,
 *            enemy_boss_bridge.c c_shoot_fireball / c_aquamentus_shoot.
 * Coverage: PARTIAL (new Gauntlet tuning has no NES counterpart).
 * Stance: EXTEND Gauntlet rule layered on the drained owners; every
 *         hook is the identity outside Remix Gauntlet floors 5..9.
 *
 * Ganon's Gauntlet late floors (user 2026-11-06): "bosses/mini bosses in
 * dungeons 5-9 should shoot more projectiles and have more hp, just
 * overall be more difficult" + "make them do more damage too".
 *
 * One row per boss type. Tier t = floor - 4 (1..5) scales linearly:
 *   HP      += HP * hp_step * t / 16        (saturates at $FF)
 *   damage  += damage * dmg_step * t / 16   (1/16-heart units, max $FF)
 *   volley  : from tier pair1 each boss shot adds 2 fireballs at +-3/32
 *             turn, from tier pair2 2 more at +-6/32 (fan around Link)
 *   bonus   : from tier bonus_from, one extra aimed fireball per 32-frame
 *             window with chance bonus * (t - bonus_from + 1) / 256
 *   cap     : volley/bonus fireballs only while fewer than cap live
 *             fireballs exist (object slots 1..11, sprite load).
 * The NES shot itself is never suppressed. HP rows are 0 for bosses whose
 * kill is scripted (Dodongo bombs, Digdogger
 * recorder split, Ganon silver arrow, invulnerable flying Gleeok head). */
#include "platform_abi.h"
#include "enemy_state.h"
#include "progress_state.h"           /* FRAME_COUNTER */
#include "combat_state.h"             /* COMBAT_ABS_DX/DY */
#include "legacy_bridge.h"            /* z01_* aim helpers */
#include "gauntlet_runtime.h"
#include "gauntlet_boss.h"
#include "../enemies/enemy_loop.h"    /* ENEMY_LOOP_SLOT_FIRST/LAST */

extern unsigned int enrt_shoot_fireball(unsigned int type, unsigned int source_slot);

typedef struct {
    unsigned char lo, hi;        /* NES ObjType range, inclusive */
    unsigned char hp_step;       /* HP += HP * step * tier / 16 */
    unsigned char dmg_step;      /* damage += damage * step * tier / 16 */
    unsigned char pair1, pair2;  /* tier that adds each fireball pair, 0 = never */
    unsigned char bonus;         /* bonus-shot chance per tier step (of 256) */
    unsigned char bonus_from;    /* first tier with bonus shots, 0 = never */
    unsigned char shot;          /* bonus fireball type ($55 half heart, $56 full) */
    unsigned char cap;           /* live fireball cap for volley/bonus shots */
} GgBossTune;

static const GgBossTune k_boss_tune[] = {
    /* lo    hi   hp dmg p1 p2 bonus from shot  cap */
    { 0x31u, 0x32u, 0u, 4u, 0u, 0u, 0x10u, 3u, 0x55u, 3u },  /* Dodongo (bomb kill) */
    { 0x33u, 0x34u, 2u, 4u, 1u, 4u, 0x10u, 1u, 0x56u, 6u },  /* Gohma */
    { 0x38u, 0x39u, 0u, 4u, 0u, 0u, 0x10u, 3u, 0x56u, 3u },  /* Digdogger (recorder split) */
    { 0x18u, 0x18u, 4u, 4u, 0u, 0u, 0x00u, 0u, 0x00u, 0u },  /* Digdogger child */
    { 0x3Au, 0x3Bu, 4u, 4u, 0u, 0u, 0x0Cu, 3u, 0x55u, 3u },  /* Lanmola */
    { 0x3Cu, 0x3Cu, 4u, 4u, 1u, 4u, 0x10u, 1u, 0x56u, 6u },  /* Manhandla */
    { 0x3Du, 0x3Du, 4u, 4u, 1u, 4u, 0x10u, 1u, 0x55u, 9u },  /* Aquamentus */
    { 0x3Eu, 0x3Eu, 0u, 2u, 1u, 3u, 0x10u, 1u, 0x56u, 7u },  /* Ganon (silver arrow) */
    { 0x41u, 0x41u, 4u, 4u, 0u, 0u, 0x0Cu, 3u, 0x55u, 3u },  /* Moldorm */
    { 0x42u, 0x45u, 4u, 4u, 0u, 0u, 0x10u, 1u, 0x56u, 1u },  /* Gleeok: only slot11 is safe */
    { 0x46u, 0x46u, 0u, 4u, 1u, 4u, 0x08u, 1u, 0x56u, 6u },  /* Gleeok flying head */
    { 0x47u, 0x48u, 4u, 4u, 0u, 0u, 0x0Cu, 3u, 0x56u, 3u },  /* Patra */
    { 0x25u, 0x26u, 4u, 4u, 0u, 0u, 0x00u, 0u, 0x00u, 0u },  /* Patra children */
};
#define GG_BOSS_ROWS ((unsigned char)(sizeof k_boss_tune / sizeof k_boss_tune[0]))

/* Z_04.asm FireballQSpeedsX/Y (enemy_projectile_runtime.c). Index 9 of X
 * reads the next ROM byte, FireballQSpeedsY[0] = $00. */
static const unsigned char k_fb_qspeed_a[9] = { 0x70, 0x68, 0x60, 0x58, 0x50, 0x3C, 0x26, 0x10, 0x00 };
static const unsigned char k_fb_qspeed_b[9] = { 0x00, 0x10, 0x26, 0x3C, 0x50, 0x58, 0x60, 0x68, 0x70 };

static const GgBossTune *tune_of(unsigned char type)
{
    unsigned char i;
    for (i = 0u; i < GG_BOSS_ROWS; ++i)
        if (type >= k_boss_tune[i].lo && type <= k_boss_tune[i].hi) return &k_boss_tune[i];
    return (const GgBossTune *)0;
}

static unsigned char is_fireball(unsigned char type)
{
    return (unsigned char)(type == 0x55u || type == 0x56u);
}

static unsigned char boss_can_shoot(unsigned int slot)
{
    if (ENEMY_METASTATE(slot) != 0u || ENEMY_STUN_TIMER(slot) != 0u || F_ram_066C_R) return 0u;
    /* Ganon's intro and death own reused object cells (including burst
     * rays2..9). Brown Ganon is vulnerable and does not shoot either. */
    if (ENEMY_TYPE(slot) == 0x3Eu &&
        (F_GANON_SCENE_PHASE_R != 2u || ENEMY_TURN_TIMER(slot) != 0u || ENEMY_STATE_TIMER(slot) != 0u)) return 0u;
    return 1u;
}

unsigned char gg_boss_tier(void)
{
    unsigned char floor;
    if (!gg_active() || !game_profile_is_remix()) return 0u;
    floor = gg_floor_number();
    return (unsigned char)(floor >= 5u && floor <= 9u ? floor - 4u : 0u);
}

static unsigned char scale8(unsigned char v, unsigned char step, unsigned char tier)
{
    const unsigned int r = (unsigned int)v + (((unsigned int)v * step * tier) >> 4);
    return (unsigned char)(r > 0xFFu ? 0xFFu : r);
}

unsigned char gg_boss_scale_hp(unsigned char type, unsigned char hp)
{
    const GgBossTune *t;
    unsigned char tier;
    if (!gg_active() || !(t = tune_of(type)) || !t->hp_step) return hp;
    if (!(tier = gg_boss_tier())) return hp;
    return scale8(hp, t->hp_step, tier);
}

/* First living tuned boss (not in a spawn/death cloud) in slots 1..11. */
static const GgBossTune *room_boss(void)
{
    unsigned int s;
    for (s = ENEMY_LOOP_SLOT_FIRST; s <= ENEMY_LOOP_SLOT_LAST; ++s) {
        const GgBossTune *t = tune_of((unsigned char)ENEMY_TYPE(s));
        if (t && ENEMY_METASTATE(s) == 0u) return t;
    }
    return (const GgBossTune *)0;
}

unsigned char gg_boss_scale_damage(unsigned char type, unsigned char points)
{
    const GgBossTune *t;
    unsigned char tier, units;
    if (!gg_active() || !(tier = gg_boss_tier())) return points;
    t = is_fireball(type) ? room_boss() : tune_of(type);
    if (!t || !t->dmg_step) return points;
    /* Low nibble = whole hearts, high nibble = 1/16 heart fraction. */
    units = (unsigned char)(((points & 0x0Fu) << 4) | (points >> 4));
    units = scale8(units, t->dmg_step, tier);
    return (unsigned char)(((units & 0x0Fu) << 4) | (units >> 4));
}

static unsigned char live_fireballs(void)
{
    unsigned int s;
    unsigned char n = 0u;
    for (s = ENEMY_LOOP_SLOT_FIRST; s <= ENEMY_LOOP_SLOT_LAST; ++s)
        n = (unsigned char)(n + is_fireball((unsigned char)ENEMY_TYPE(s)));
    return n;
}

/* Spawn one fireball and run UpdateFireball state 0 now, with the aim
 * turned by `turn` 32nds of a circle. A = first move axis (q-speed table
 * a, $412), B = second axis ($437); index 0 is all A, 8 all B. */
static void shoot_turned(unsigned int source_slot, unsigned char type, signed char turn)
{
    unsigned int s, n;
    unsigned char saved[16];
    unsigned char a, b, a_pos, b_pos, a_neg, b_neg, idx, ang;
    /* Gleeok owns neck workspace1..6 and future flying heads7..10,
     * including their type-zero slots. Its original shot uses slot11.
     * Never let extra projectiles borrow that workspace. */
    if (ENEMY_TYPE(1) >= 0x42u && ENEMY_TYPE(1) <= 0x45u && ENEMY_TYPE(11) != 0u) return;
    /* Recorder children are installed directly into slots2..4. */
    if ((ENEMY_TYPE(1) == 0x38u || ENEMY_TYPE(1) == 0x39u)) {
        unsigned int free_slot;
        for (free_slot = 11u; free_slot > 4u; --free_slot)
            if (ENEMY_TYPE(free_slot) == 0u) break;
        if (free_slot == 4u) return;
    }
    /* Targeting uses the caller's ZP pointers and collision scratch.
     * In particular Gleeok is inside its neck loop when it shoots. */
    for (n = 0u; n < 16u; ++n) saved[n] = RAM(n);
    s = enrt_shoot_fireball(type, source_slot);
    for (n = 0u; n < 16u; ++n) RAM(n) = saved[n];
    if (s == 0u) return;
    ENEMY_BOUNCE_FLAGS(s) = 0u;               /* no Aquamentus drift */
    F_ram_0451_O(s) = 0u;
    F_ram_045E_O(s) = 0u;
    z01_get_directions_and_distances_to_target(0u, s);
    a = (unsigned char)COMBAT_ABS_DY;
    b = (unsigned char)COMBAT_ABS_DX;
    idx = (unsigned char)(z01_calc_diagonal_speed_index(4u) & 0xFFu);
    if (idx > 8u) idx = 8u;
    /* Axis classes: dir 1/2 horizontal, 4/8 vertical. An axis with no
     * offset (dir 0) takes the class the other axis does not have. */
    if (a) a_pos = (unsigned char)((a & 0x03u) ? 0x01u : 0x04u);
    else if (b) a_pos = (unsigned char)((b & 0x03u) ? 0x04u : 0x01u);
    else goto restore;                        /* on Link: keep NES aim (state 0 runs) */
    b_pos = (unsigned char)(a_pos ^ 0x05u);
    a_neg = (unsigned char)(a_pos << 1);
    b_neg = (unsigned char)(b_pos << 1);
    /* Quadrant angle in 32nds: +A+B = idx, -A+B = 16-idx, -A-B = 16+idx,
     * +A-B = 32-idx. */
    if (a != a_neg) ang = (b != b_neg) ? idx : (unsigned char)(32u - idx);
    else ang = (b != b_neg) ? (unsigned char)(16u - idx) : (unsigned char)(16u + idx);
    ang = (unsigned char)((ang + (unsigned char)turn) & 31u);
    if (ang <= 8u)       { a = a_pos; b = b_pos; idx = ang; }
    else if (ang <= 16u) { a = a_neg; b = b_pos; idx = (unsigned char)(16u - ang); }
    else if (ang <= 24u) { a = a_neg; b = b_neg; idx = (unsigned char)(ang - 16u); }
    else                 { a = a_pos; b = b_neg; idx = (unsigned char)(32u - ang); }
    F_ram_0412_O(s) = a;
    F_ram_0437_O2(s) = b;
    ENEMY_DIR(s) = (unsigned char)(a | b);
    F_ram_041F_O(s) = k_fb_qspeed_a[idx];
    F_ram_0444_O2(s) = k_fb_qspeed_b[idx];
    ENEMY_STATE_TIMER(s) = 0x10u;             /* UpdateFireball state 1 */
    ENEMY_MOVE_TIMER(s) = 0x10u;
restore:
    for (n = 0u; n < 16u; ++n) RAM(n) = saved[n];
}

void gg_boss_volley(unsigned int source_slot, unsigned char shot_type)
{
    const GgBossTune *t;
    unsigned char tier, pair, live;
    if (!gg_active() || source_slot < ENEMY_LOOP_SLOT_FIRST || source_slot > ENEMY_LOOP_SLOT_LAST) return;
    if (!is_fireball(shot_type) || !boss_can_shoot(source_slot)) return;
    if (!(t = tune_of((unsigned char)ENEMY_TYPE(source_slot))) || !(tier = gg_boss_tier())) return;
    live = live_fireballs();
    for (pair = 1u; pair <= 2u; ++pair) {
        const unsigned char from = pair == 1u ? t->pair1 : t->pair2;
        if (!from || tier < from) break;
        if ((unsigned char)(live + 2u) > t->cap) break;
        shoot_turned(source_slot, shot_type, (signed char)(3 * pair));
        shoot_turned(source_slot, shot_type, (signed char)(-3 * (signed char)pair));
        live = (unsigned char)(live + 2u);
    }
}

void gg_boss_tick(void)
{
    unsigned int s, done = 0u;       /* 13 rows need more than 8 bits */
    unsigned char tier;
    if (!gg_active() || !(tier = gg_boss_tier())) return;
    if (F_ram_066C_R) return;                 /* InvClock: monsters frozen */
    for (s = ENEMY_LOOP_SLOT_FIRST; s <= ENEMY_LOOP_SLOT_LAST; ++s) {
        const GgBossTune *t = tune_of((unsigned char)ENEMY_TYPE(s));
        unsigned char row, chance;
        if (!t || !t->bonus || !t->bonus_from || tier < t->bonus_from) continue;
        if (!boss_can_shoot(s)) continue;
        row = (unsigned char)(t - k_boss_tune);
        if (done & (1u << row)) continue;
        done |= 1u << row;
        if ((((unsigned char)FRAME_COUNTER + (unsigned char)(s * 7u)) & 0x1Fu) != 0u) continue;
        chance = (unsigned char)(t->bonus * (unsigned char)(tier - t->bonus_from + 1u));
        if ((unsigned char)ENEMY_RNG_B(s) >= chance) continue;
        if (live_fireballs() >= t->cap) continue;
        /* Attached Gleeok fires from its current head workspace (slot5),
         * not the immobile body at slot1. */
        shoot_turned((ENEMY_TYPE(s) >= 0x42u && ENEMY_TYPE(s) <= 0x45u) ? 5u : s, t->shot, 0);
    }
}
