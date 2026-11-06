/* NES source: existing Armos combat and actor lifecycle mechanisms.
 * Drained C: enemy_loop, enemy_walker_bridge and link_collision_dispatch.
 * Coverage: user-authored Redux Q1/Q2 mausoleum boss encounter.
 * Stance: EXTEND the existing owners with native boss-family state. */
#include "mausoleum_boss.h"
#include "mausoleum_boss_rules.h"
#include "mausoleum.h"
#include "../../state/game_ram_reserve.h"
#include "../../state/enemy_state.h"
#include "../../state/world_state.h"
#include "../../state/inventory.h"
#include "../../state/player_state.h"
#include "../player/fairy_abilities.h"
#include "../combat/link_collision_dispatch.h"
#include "../enemies/enemy_render.h"
#include "../enemies/enemy_dispatch.h"
#include "../enemies/enemy_loop.h"
#include "../items/item_dispatch.h"
#include "../world/progress_dispatch.h"
#include "../../state/combat_state.h"
#include "../hud/boss_overlay.h"
#include "../audio/audio_requests.h"
#include "mausoleum_reveal.h"
#include "../gauntlet/gauntlet_runtime.h"

typedef struct {
    unsigned short hp, maximum;
    unsigned char role, timer, pose, volley, origin_x;
    /* Throwers count volleys here; airborne actors own the same byte as flight Y. */
    union {
        unsigned char origin_y;
        unsigned char throws_since_rest;
    };
    unsigned char target_x, target_y;
} BossActor;

typedef struct {
    BossActor actors[12];
    unsigned short clock;
    unsigned char enabled, started, finished;
    /* Append reward state: existing probe offsets146..148 remain stable. */
    unsigned char reward_phase, reward_timer, reward_x, reward_y, reward_owner;
    short throw_start_x[4], throw_start_y[4];
    /* Append intro state (T-315 2026-11-04): slot mask of intro flights that
     * neither harm nor wake, intro running flag and its tick clock. */
    unsigned short intro_air;
    unsigned char intro, intro_tick;
    /* Append reveal-light state (T-315 2026-11-04): MBR_LIGHT elapsed
     * frames, the backdrop color saved across its impact flashes, and the
     * VBlank count of the previous light tick. */
    unsigned short reveal_tick, reveal_backdrop, reveal_vblank;
} BossState;

_Static_assert(sizeof(BossActor) == 12u, "boss actor probe ABI");
_Static_assert(__builtin_offsetof(BossState, enabled) == 146u, "boss probe flags ABI");
_Static_assert(__builtin_offsetof(BossState, finished) == 148u, "boss probe finish ABI");
_Static_assert(sizeof(BossState) <= GR_MAUSOLEUM_BOSS_SIZE, "boss native state budget");
#define boss (*(BossState *)(void *)(nes_ram + GR_MAUSOLEUM_BOSS_OFF))
#define START_HP 1024u
#define SPLIT_TICKS 48u
#define WINDUP_TICKS 32u
#define HOLD_TICKS 16u
#define RELEASE_TICKS 4u
#define RECOVER_TICKS 24u
#define SEPARATE_TICKS 12u
#define REST_TICKS 120u
#define BREAK_TICKS 180u
#define FLIGHT_TICKS 48u
_Static_assert(FLIGHT_TICKS == MB_INTRO_FLIGHT_TICKS, "intro flight matches volleys");
/* The overlay starts BOSS_BANNER_FRAMES on the summon tick, after its letter
 * upload; every intro landing falls inside the name card window. */
_Static_assert(MB_INTRO_LAST_LAUNCH + FLIGHT_TICKS + 1u < BOSS_BANNER_FRAMES,
               "intro lands while the name card shows");
/* Borrowed boss SFX. Cries use the request path real bosses use
 * (ENEMY_SFX_BOSS_CRY = SampleRequest $0601, audio_requests.c drive_sample):
 *   roar   $10 Aquamentus/Gleeok/Ganon roar (InitAquamentus, InitGanon)
 *   throw  $20 Dodongo/Gohma roar
 *   hit    $02 boss hit cry (PlayBossHitCryIfNeeded, every boss)
 *   split  $40 Digdogger/Manhandla/Patra roar (Digdogger split)
 *   defeat enemy_play_boss_death_cry ($02 + EffectRequest $80)
 * Statue effects keep the direct PCM path (audio_sfx_play index):
 *   landing 12 bomb blast (the Dodongo fight's bomb thud);
 *   awaken  6 = sample $20 Dodongo/Gohma roar. */
#define CRY_ROAR 0x10u
#define CRY_THROW 0x20u
#define CRY_HIT 0x02u
#define CRY_SPLIT 0x40u
#define SFX_LAND 12u
#define SFX_AWAKEN 6u
static void boss_cry(unsigned char request) {
    ENEMY_SFX_BOSS_CRY = (unsigned char)(ENEMY_SFX_BOSS_CRY | request);
}
extern void audio_sfx_play(unsigned char sfx);
/* SGDK VBlank counter (vu32). The reveal follows real frames so its
 * climax stays on the fanfare's beat when a full party drops ticks. */
extern volatile unsigned long vtimer;
/* Implemented by the room visual owner; no renderer-private state is borrowed. */
extern void mausoleum_reward_repaint(void);
static void reward_tick(void);
static void intro_release_party(void);

unsigned char mausoleum_boss_reward_phase(void) {
    return boss.enabled ? boss.reward_phase : MBR_NONE;
}

unsigned char mausoleum_boss_reward_timer(void) {
    return boss.reward_timer;
}

unsigned char mausoleum_boss_reward_x(void) {
    return boss.reward_x;
}

unsigned char mausoleum_boss_reward_y(void) {
    return boss.reward_y;
}

unsigned char mausoleum_boss_reward_owner(void) {
    return boss.reward_owner;
}

unsigned short mausoleum_boss_reveal_tick(void) {
    return boss.enabled && boss.reward_phase == MBR_LIGHT ? boss.reveal_tick : 0u;
}

unsigned char mausoleum_boss_opening(void) {
    if (!boss.enabled || boss.reward_phase < MBR_OPEN) {
        return 0u;
    }
    return boss.reward_phase == MBR_OPEN ? 32u - boss.reward_timer : 32u;
}

unsigned char mausoleum_boss_sword_visible(void) {
    return boss.enabled && ITEM_SWORD_LEVEL < 4u &&
           (boss.reward_phase == MBR_READY || boss.reward_phase == MBR_PULL);
}

static void reward_hold_party(void) {
    for (unsigned char player = 0u; player < g_player_count && player < 4u; ++player) {
        PLAYER(player).state = 0x40u;
        PLAYER(player).input_dir = 0u;
        PLAYER(player).shove_dir = 0u;
        PLAYER(player).shove_distance = 0u;
        /* Shield the party through the defeat burst only. Every later held
         * phase has no hazard left, and a timer refreshed each tick would
         * keep the hurt flash cycling through the whole reveal. */
        PLAYER(player).invincibility_timer =
            boss.reward_phase == MBR_EXPLODE ? 64u : 0u;
        PLAYER(player).pos_frac = 0u;
        fairy_action_cancel(fairy_action_player(player));
    }
}

static void reward_release_party(void) {
    for (unsigned char player = 0u; player < g_player_count && player < 4u; ++player) {
        PLAYER(player).state = 0u;
        PLAYER(player).shove_dir = 0u;
        PLAYER(player).shove_distance = 0u;
    }
}

static void reward_begin_defeat(void) {
    /* Existing room41 item bit0x10 is separate from outdoor solved bit0x20.
     * Write immediately so interruptions resume at the revealed pedestal. */
    progress_set_room_flag_uw_item_state();
    boss.finished = 1u;
    boss.reward_phase = MBR_EXPLODE;
    boss.reward_timer = 24u;
    reward_hold_party();
    audio_sfx_play(3u);
}

static void reward_tick(void) {
    if (boss.reward_phase == MBR_READY) {
        if (ITEM_SWORD_LEVEL >= 4u || gg_active()) {
            boss.reward_phase = MBR_TAKEN;
            mausoleum_reward_repaint();
            return;
        }
        for (unsigned char player = 0u; player < g_player_count && player < 4u; ++player) {
            if (mb_reward_touch(PLAYER(player).x, PLAYER(player).y)) {
                boss.reward_owner = player;
                boss.reward_phase = MBR_PULL;
                boss.reward_timer = 24u;
                reward_hold_party();
                PLAYER(player).x = 120;
                PLAYER(player).y = 164;
                PLAYER(player).dir = 2u;
                PLAYER(player).face = 1u;
                mausoleum_reward_repaint();
                break;
            }
        }
        return;
    }
    if (boss.reward_phase < MBR_EXPLODE || boss.reward_phase == MBR_TAKEN) {
        return;
    }
    reward_hold_party();
    if (boss.reward_timer) {
        --boss.reward_timer;
    }
    switch (boss.reward_phase) {
    case MBR_EXPLODE:
        /* Burst is visual only (user 2026-11-04): no party knockback.
         * MBR_THROW stays in the enum for probe ABI but is never entered. */
        if (!boss.reward_timer) {
            boss.reward_phase = MBR_OPEN;
            boss.reward_timer = 32u;
            mausoleum_reward_repaint();
        }
        break;
    case MBR_OPEN:
        if ((boss.reward_timer & 3u) == 0u) {
            mausoleum_reward_repaint();
        }
        if (!boss.reward_timer) {
            /* Gauntlet: no Master Sword pedestal; the floor reward menu
             * offers any item (user 2026-11-06). */
            if (ITEM_SWORD_LEVEL >= 4u || gg_active()) {
                boss.reward_phase = MBR_TAKEN;
                reward_release_party();
            } else {
                /* Light first; the fanfare starts on the same tick so the
                 * timeline in mausoleum_reveal.h follows its bars. */
                boss.reward_phase = MBR_LIGHT;
                boss.reveal_tick = 0u;
                boss.reveal_vblank = (unsigned short)vtimer;
                audio_request_master_sword_song();
            }
            mausoleum_reward_repaint();
        }
        break;
    case MBR_LIGHT: {
        /* Advance by elapsed VBlanks (the fanfare's clock), 1..2 per tick:
         * a lag frame catches up, a pause never skips the timeline. */
        unsigned short step = (unsigned short)((unsigned short)vtimer - boss.reveal_vblank);
        boss.reveal_vblank = (unsigned short)vtimer;
        step = step < 1u ? 1u : step > 2u ? 2u : step;
        mausoleum_reward_light(boss.reveal_tick, &boss.reveal_backdrop);
        boss.reveal_tick = (unsigned short)(boss.reveal_tick + step);
        if (boss.reveal_tick >= MB_REVEAL_END) {
            boss.reward_phase = MBR_READY;
            boss.reveal_tick = 0u;
            mausoleum_reward_light(MB_REVEAL_END, &boss.reveal_backdrop);
            reward_release_party();
            mausoleum_reward_repaint();
        }
        break;
    }
    case MBR_PULL:
        PLAYER(boss.reward_owner).x = 120;
        PLAYER(boss.reward_owner).y = 164 - (24u - boss.reward_timer) / 4u;
        if (!boss.reward_timer) {
            reward_release_party();
            (void)item_take_master_sword_for_player(boss.reward_owner);
            boss.reward_phase = MBR_TAKEN;
            mausoleum_reward_repaint();
        }
        break;
    default:
        break;
    }
}

unsigned char mausoleum_boss_role(unsigned int slot) {
    return boss.enabled && slot >= 1u && slot <= 11u ? boss.actors[slot].role : MB_NONE;
}

unsigned char mausoleum_boss_pose(unsigned int slot) {
    return mausoleum_boss_role(slot) ? boss.actors[slot].pose : 0u;
}

unsigned char mausoleum_boss_pose_tick(unsigned int slot) {
    if (!mausoleum_boss_role(slot)) {
        return 0u;
    }
    const BossActor *actor = &boss.actors[slot];
    if (actor->pose == MB_BURST) {
        return 16u - actor->timer;
    }
    if (actor->pose == MB_SEPARATE) {
        return SEPARATE_TICKS - actor->timer;
    }
    return 0u;
}

unsigned char mausoleum_boss_scale(unsigned int slot) {
    unsigned char role = mausoleum_boss_role(slot);
    return role == MB_MAIN ? 4u : role == MB_CHILD ? 2u : 1u;
}

unsigned char mausoleum_boss_active(void) {
    return boss.enabled && boss.started && !boss.finished;
}

unsigned char mausoleum_boss_complete(void) {
    return boss.enabled && boss.finished;
}

unsigned short mausoleum_boss_max_hp(void) {
    return boss.started ? START_HP : 0u;
}

unsigned short mausoleum_boss_hp(void) {
    unsigned short hp = 0u;
    if (boss.enabled) {
        for (unsigned char slot = 1u; slot <= 11u; ++slot) {
            if (boss.actors[slot].role >= MB_MAIN && boss.actors[slot].role <= MB_DESCENDANT) {
                hp += boss.actors[slot].hp;
            }
        }
    }
    return hp;
}

void mausoleum_boss_reset(void) {
    if (boss.enabled && boss.reward_phase >= MBR_EXPLODE &&
        boss.reward_phase != MBR_READY && boss.reward_phase != MBR_TAKEN) {
        reward_release_party();
    }
    if (boss.enabled && boss.intro) {
        intro_release_party(); /* Interrupted intro: never leave the party halted. */
    }
    if (boss.enabled && boss.reward_phase == MBR_LIGHT) {
        /* Interrupted light: restore resting colors (no-op outside the cave). */
        mausoleum_reward_light(MB_REVEAL_END, &boss.reveal_backdrop);
    }
    if (boss.enabled) {
        for (unsigned char slot = 1u; slot <= 11u; ++slot) {
            if (boss.actors[slot].role) {
                ENEMY_TYPE(slot) = 0u;
                ENEMY_METASTATE(slot) = 0u;
                g_enemy_render_count[slot] = 0u;
            }
        }
    }
    boss = (BossState){0};
}

void mausoleum_boss_enter(unsigned char enabled) {
    mausoleum_boss_reset();
    boss.enabled = enabled;
    if (enabled) {
        boss.reward_phase = mb_reward_reentry(progress_get_room_flag_uw_item_state(), ITEM_SWORD_LEVEL);
        if (boss.reward_phase != MBR_NONE) {
            boss.started = 1u;
            boss.finished = 1u;
        }
    }
}

static unsigned char free_slot(void) {
    for (unsigned char slot = 1u; slot <= 11u; ++slot) {
        if (!boss.actors[slot].role && !ENEMY_TYPE(slot)) {
            return slot;
        }
    }
    return 0u;
}

static void spawn(unsigned char slot, unsigned char role, unsigned char x,
                  unsigned char y, unsigned short hp) {
    boss.actors[slot] = (BossActor){0};
    boss.actors[slot].role = role;
    boss.actors[slot].hp = hp;
    boss.actors[slot].maximum = hp;
    boss.actors[slot].timer = REST_TICKS;
    enemy_loop_wake_mausoleum(slot, x, y);
    enemy_loop_prepare_mausoleum_boss(slot);
    ENEMY_MOVE_TIMER(slot) = 0u;
    ENEMY_METASTATE(slot) = 0u;
    ENEMY_HP(slot) = 96u;
    F_ram_0394_O(slot) = 3u;
    ENEMY_WALK_SPEED(slot) = ENEMY_RNG_B(slot) < 0x80u ? 0x40u : 0xC0u;
    ENEMY_DIR(slot) = 4u;
    ENEMY_ANIM_TIMER(slot) = 6u;
    ENEMY_ALIVE_FLAG(slot) = 0u;
}

/* Emblem is 64x64 at (96,128); Link's foot center must stand inside the circle. */
static unsigned char point_on_emblem(short player_x, short player_y) {
    short x = player_x + 8 - 128;
    short y = player_y + 12 - 160;
    return x * x + y * y <= 28 * 28;
}

static unsigned char on_emblem(void) {
    return point_on_emblem(LINK_X, LINK_Y);
}

/* Intro halt: P1 uses Link's live ObjState ($AC, the host's UpdatePlayer
 * halted gate, as EndLinkLiftingItem does), P2..P4 their native records.
 * Halted bodies neither walk, swing nor use items. Reapplied every intro
 * tick so no other owner releases the party early. */
static void intro_hold_party(void) {
    for (unsigned char player = 0u; player < g_player_count && player < 4u; ++player) {
        if (player == 0u) {
            LINK_ACTION_TIMER = 0x40u;
        } else {
            PLAYER(player).state = 0x40u;
        }
        PLAYER(player).input_dir = 0u;
        fairy_action_cancel(fairy_action_player(player));
    }
}

static void intro_release_party(void) {
    for (unsigned char player = 0u; player < g_player_count && player < 4u; ++player) {
        if (player == 0u) {
            if (LINK_ACTION_TIMER == 0x40u) {
                LINK_ACTION_TIMER = 0u;
            }
        } else if (PLAYER(player).state == 0x40u) {
            PLAYER(player).state = 0u;
        }
    }
}

/* The boss appears at the back of the arena and runs the scripted intro. */
static void start_fight(unsigned char slot) {
    spawn(slot, MB_MAIN, MB_INTRO_X, MB_INTRO_Y, START_HP);
    boss.actors[slot].pose = mb_intro_pose(0u);
    boss.started = 1u;
    boss.intro = 1u;
    boss.intro_tick = 0u;
    boss.intro_air = 0u;
    intro_hold_party();
    boss_cry(CRY_ROAR);
}

static unsigned char summon(void) {
    if (!boss.enabled || boss.started || !on_emblem()) {
        return 0u;
    }
    unsigned char slot = free_slot();
    if (!slot) {
        return 0u;
    }
    start_fight(slot);
    return 1u;
}

unsigned char mausoleum_boss_recorder(void) {
    return summon();
}

unsigned char mausoleum_boss_spin(void) {
    return summon();
}

static void retire(unsigned char slot) {
    boss.reward_x = ENEMY_X(slot);
    boss.reward_y = ENEMY_Y(slot);
    boss.actors[slot] = (BossActor){0};
    ENEMY_TYPE(slot) = 0u;
    ENEMY_METASTATE(slot) = 0u;
    g_enemy_render_count[slot] = 0u;
}

unsigned char mausoleum_boss_damage(unsigned int slot, unsigned int damage) {
    unsigned char role = mausoleum_boss_role(slot);
    if (role == MB_AIR || role == MB_DORMANT) {
        return 1u;
    }
    if (role < MB_MAIN || role > MB_DESCENDANT) {
        return 0u;
    }
    if (boss.intro) {
        return 1u; /* Intro: the boss ignores damage until the fight starts. */
    }
    BossActor *actor = &boss.actors[slot];
    if (mb_is_split_pose(actor->pose) || actor->pose == MB_SEPARATE || !damage) {
        return 1u;
    }
    actor->hp = mb_damage_remaining(actor->hp, actor->maximum, role, damage);
    ENEMY_HIT_REACTION(slot) = 16u;
    if (!actor->hp) {
        retire((unsigned char)slot);
        /* The last actor's death cry plays with the defeat (tick). */
        for (unsigned char other = 1u; other <= 11u; ++other) {
            if (boss.actors[other].role) {
                enemy_play_boss_death_cry();
                break;
            }
        }
        return 1u;
    }
    boss_cry(CRY_HIT);
    if ((role == MB_MAIN && actor->hp == actor->maximum / 2u) ||
               (role == MB_CHILD && actor->hp == actor->maximum / 4u)) {
        actor->pose = MB_BRACE;
        actor->timer = SPLIT_TICKS;
        actor->volley = 0u;
    }
    return 1u;
}

unsigned char mausoleum_boss_contact(unsigned int slot) {
    unsigned char role = mausoleum_boss_role(slot);
    if (role && boss.actors[slot].pose == MB_SEPARATE) {
        return 1u;
    }
    /* Intro flights neither harm nor wake; the intro body is not yet hostile. */
    if ((role == MB_AIR && (boss.intro_air & (1u << slot))) ||
        (boss.intro && role >= MB_MAIN && role <= MB_DESCENDANT)) {
        return 1u;
    }
    if (role == MB_AIR || role == MB_DORMANT) {
        if (role == MB_DORMANT) {
            audio_sfx_play(SFX_AWAKEN);
        }
        boss.actors[slot].role = MB_AWAKE;
        boss.actors[slot].pose = MB_WALK;
        ENEMY_MOVE_TIMER(slot) = 0u;
        ENEMY_METASTATE(slot) = 0u;
        return role == MB_DORMANT;
    }
    return 0u;
}

static unsigned char overlap(unsigned char slot) {
    for (unsigned char player = 0u; player < g_player_count && player < 4u; ++player) {
        short player_x = player ? PLAYER(player).x : LINK_X;
        short player_y = player ? PLAYER(player).y : LINK_Y;
        short dx = player_x - (short)ENEMY_X(slot);
        short dy = player_y - (short)ENEMY_Y(slot);
        if (dx > -13 && dx < 13 && dy > -13 && dy < 13) {
            return 1u;
        }
    }
    return 0u;
}

static unsigned char count_family(void) {
    unsigned char count = 0u;
    for (unsigned char slot = 1u; slot <= 11u; ++slot) {
        if (boss.actors[slot].role >= MB_MAIN && boss.actors[slot].role <= MB_DESCENDANT) {
            ++count;
        }
    }
    return count;
}

static unsigned char capacity(void) {
    unsigned char count = 0u;
    for (unsigned char slot = 1u; slot <= 11u; ++slot) {
        if (!boss.actors[slot].role && !ENEMY_TYPE(slot)) {
            ++count;
        }
    }
    return mb_throw_capacity(count, count_family());
}

static void split(unsigned char slot) {
    const BossActor parent = boss.actors[slot];
    const unsigned char other_slot = free_slot();
    if (!other_slot) {
        return; /* Preserve the complete parent until replacement fits. */
    }
    const unsigned char x = ENEMY_X(slot), y = ENEMY_Y(slot);
    const unsigned char role = parent.role == MB_MAIN ? MB_CHILD : MB_DESCENDANT;
    const unsigned char spread = parent.role == MB_MAIN ? 20u : 10u;
    const unsigned char left = x > 32u + spread ? x - spread : 32u;
    const unsigned char right = x < 224u - spread ? x + spread : 224u;

    /* Both children start where the parent stood and move apart over twelve ticks. */
    boss_cry(CRY_SPLIT);
    spawn(slot, role, x, y, mb_split_child_hp(parent.hp, 0));
    spawn(other_slot, role, x, y, mb_split_child_hp(parent.hp, 1));
    const unsigned char slots[2] = {slot, other_slot};
    for (unsigned char index = 0u; index < 2u; ++index) {
        BossActor *child = &boss.actors[slots[index]];
        child->pose = MB_SEPARATE;
        child->timer = SEPARATE_TICKS;
        child->origin_x = x;
        child->target_x = index ? right : left;
        ENEMY_HIT_REACTION(slots[index]) = 16u;
    }
}

/* One guard leaves the thrower's hand side toward a fixed landing anchor. */
static unsigned char launch(unsigned char thrower, unsigned char index,
                            unsigned char target_x, unsigned char target_y) {
    unsigned char destination = free_slot();
    if (!destination) {
        return 0u;
    }
    unsigned char x = ENEMY_X(thrower) + (index & 1u ? 12 : -12);
    unsigned char y = ENEMY_Y(thrower) - 8u;
    spawn(destination, MB_AIR, x, y, 0u);
    BossActor *thrown = &boss.actors[destination];
    thrown->origin_x = x;
    thrown->origin_y = y;
    thrown->target_x = target_x;
    thrown->target_y = target_y;
    thrown->timer = FLIGHT_TICKS;
    return destination;
}

/* Intro volley: two guards, untouchable while airborne, each to the first
 * spot on its side that lands clear of every (halted) party body and of
 * every guard already thrown (airborne targets and landed statues). */
static void intro_volley(unsigned char thrower, unsigned char volley) {
    short xs[4u + MB_INTRO_THROWS], ys[4u + MB_INTRO_THROWS];
    unsigned char bodies = 0u, launched = 0u;
    for (unsigned char player = 0u; player < g_player_count && player < 4u; ++player) {
        xs[bodies] = player ? PLAYER(player).x : LINK_X;
        ys[bodies] = player ? PLAYER(player).y : LINK_Y;
        ++bodies;
    }
    for (unsigned char slot = 1u; slot <= 11u && bodies < 4u + MB_INTRO_THROWS; ++slot) {
        if (boss.actors[slot].role == MB_AIR || boss.actors[slot].role == MB_DORMANT) {
            xs[bodies] = boss.actors[slot].target_x;
            ys[bodies] = boss.actors[slot].target_y;
            ++bodies;
        }
    }
    for (unsigned char side = 0u; side < 2u; ++side) {
        const unsigned char index = (unsigned char)(volley * 2u + side);
        const unsigned char k = mb_intro_pick(index, xs, ys, bodies);
        if (k == MB_INTRO_NO_SPOT) {
            continue;
        }
        const unsigned char slot = launch(thrower, index, mb_intro_spot_x(index, k),
                                          mb_intro_spot_y(index, k));
        if (slot) {
            boss.intro_air |= (unsigned short)(1u << slot);
            launched = 1u;
        }
    }
    if (launched) {
        boss_cry(CRY_THROW);
    }
}

static unsigned char intro_main_slot(void) {
    for (unsigned char slot = 1u; slot <= 11u; ++slot) {
        if (boss.actors[slot].role == MB_MAIN) {
            return slot;
        }
    }
    return 0u;
}

/* Stationary intro: hold/release poses and the two scheduled volleys. */
static void run_intro(void) {
    const unsigned char thrower = intro_main_slot();
    const unsigned char volley = mb_intro_volley_at(boss.intro_tick);
    if (thrower) {
        if (volley != MB_INTRO_NO_VOLLEY) {
            intro_volley(thrower, volley);
        }
        boss.actors[thrower].pose = mb_intro_pose(boss.intro_tick);
    }
    if (boss.intro_tick < 255u) {
        ++boss.intro_tick;
    }
}

static void intro_finish(void) {
    boss.intro = 0u;
    intro_release_party();
    const unsigned char thrower = intro_main_slot();
    if (thrower) {
        boss.actors[thrower].pose = MB_WALK;
        boss.actors[thrower].timer = REST_TICKS;
        boss.actors[thrower].throws_since_rest = 0u;
    }
}

static void throw_volley(unsigned char slot) {
    BossActor *actor = &boss.actors[slot];
    unsigned char count = actor->volley;
    if (capacity() < count) {
        actor->timer = 1u;
        return;
    }
    /* Every statue travels toward a snapshot of the launch-time target. */
    for (unsigned char index = 0u; index < count; ++index) {
        short target_x = (short)LINK_X + ((short)index - (short)count / 2) * 20;
        short target_y = (short)LINK_Y + ((index & 1u) ? 12 : -12);
        if (target_x < 24) {
            target_x = 24;
        }
        if (target_x > 232) {
            target_x = 232;
        }
        if (target_y < 88) {
            target_y = 88;
        }
        if (target_y > 216) {
            target_y = 216;
        }
        (void)launch(slot, index, (unsigned char)target_x, (unsigned char)target_y);
    }
    if (count) {
        boss_cry(CRY_THROW); /* One throw roar per volley. */
    }
    ++actor->throws_since_rest;
    actor->pose = MB_RELEASE;
    actor->timer = RELEASE_TICKS;
    actor->volley = 0u;
}

void mausoleum_boss_tick(void) {
    if (!boss.enabled) {
        return;
    }
    ++boss.clock;
    if (!boss.started) {
        /* T-440 (user 2026-11-06): a Gauntlet crypt floor starts the fight
         * as soon as the party has landed: the walk-in is over and the
         * cave mode updates (IsUpdatingMode 1, live submode 0). No emblem. */
        if (gg_active() && F_ram_0011_R != 0u && F_ram_0013_R == 0u) {
            unsigned char slot = free_slot();
            if (slot) {
                start_fight(slot);
            }
            return;
        }
        for (unsigned char player = 0u; player < g_player_count && player < 4u; ++player) {
            short player_x = player ? PLAYER(player).x : LINK_X;
            short player_y = player ? PLAYER(player).y : LINK_Y;
            if (point_on_emblem(player_x, player_y) &&
                (fairy_action_player(player)->spin || g_inventory.triforce == 255u ||
                 gg_active())) {   /* T-265: a Gauntlet crypt floor is the summons */
                unsigned char slot = free_slot();
                if (slot) {
                    start_fight(slot);
                }
                break;
            }
        }
        return;
    }
    if (boss.finished) {
        reward_tick();
        return;
    }
    if (boss.intro) {
        intro_hold_party();
        run_intro();
    }
    unsigned char live = 0u, landed = 0u;
    for (unsigned char slot = 1u; slot <= 11u; ++slot) {
        BossActor *actor = &boss.actors[slot];
        if (!actor->role) {
            continue;
        }
        if (ENEMY_TYPE(slot) != 0x1Eu) {
            boss.reward_x = ENEMY_X(slot);
            boss.reward_y = ENEMY_Y(slot);
            actor->role = 0u;
            boss.intro_air &= (unsigned short)~(1u << slot);
            continue;
        }
        ++live;
        if (actor->role >= MB_AIR) {
            /* Land next tick, after every party body pass saw the final flight frame. */
            if (actor->role == MB_AIR && !actor->timer) {
                actor->role = MB_DORMANT;
                ENEMY_X(slot) = actor->target_x;
                ENEMY_Y(slot) = actor->target_y;
                /* Landed intro guards become ordinary touch-to-wake statues. */
                boss.intro_air &= (unsigned short)~(1u << slot);
                landed = 1u;
            }
            continue;
        }
        if (boss.intro) {
            continue; /* Stationary intro: no walk, volleys or rests. */
        }
        if (actor->timer) {
            --actor->timer;
        }
        if (actor->pose == MB_SEPARATE) {
            const unsigned char elapsed = SEPARATE_TICKS - actor->timer;
            ENEMY_X(slot) = (unsigned char)mb_separate_position(actor->origin_x, actor->target_x, elapsed);
            if (!actor->timer) {
                actor->pose = MB_WALK;
                actor->timer = REST_TICKS;
            }
            continue;
        }
        if (mb_is_split_pose(actor->pose)) {
            if (actor->timer > 32u) {
                actor->pose = MB_BRACE;
            } else if (actor->timer > 16u) {
                actor->pose = MB_COMPRESS;
            } else {
                actor->pose = MB_BURST;
            }
            if (!actor->timer) {
                split(slot);
            }
            continue;
        }
        if (actor->pose == MB_WINDUP && !actor->timer) {
            actor->pose = mb_next_throw_pose(actor->pose);
            actor->timer = HOLD_TICKS;
        } else if (actor->pose == MB_HOLD && !actor->timer) {
            throw_volley(slot);
        } else if (actor->pose == MB_RELEASE && !actor->timer) {
            actor->pose = mb_next_throw_pose(actor->pose);
            actor->timer = RECOVER_TICKS;
        } else if (actor->pose == MB_RECOVER && !actor->timer) {
            if (mb_rest_due(actor->throws_since_rest)) {
                actor->pose = MB_REST;
                actor->timer = BREAK_TICKS;
                actor->throws_since_rest = 0u;
            } else {
                actor->pose = mb_next_throw_pose(actor->pose);
                actor->timer = REST_TICKS;
            }
        } else if (actor->pose == MB_REST && !actor->timer) {
            actor->pose = mb_next_throw_pose(actor->pose);
            actor->timer = REST_TICKS;
        } else if (actor->pose == MB_WALK && !actor->timer && actor->role != MB_DESCENDANT) {
            const unsigned char max = mb_volley_max(actor->hp, actor->maximum, actor->role);
            const unsigned char count = 1u + ENEMY_RNG_A(slot) % max;
            if (capacity() >= count) {
                actor->volley = count;
                actor->pose = MB_WINDUP;
                actor->timer = WINDUP_TICKS;
            } else {
                actor->timer = 16u;
            }
        }
    }
    if (landed) {
        audio_sfx_play(SFX_LAND); /* At most one thud per tick. */
    }
    if (boss.intro && mb_intro_done(boss.intro_tick, boss.intro_air,
                                    g_boss_overlay.banner_timer)) {
        intro_finish();
    }
    if (!live) {
        enemy_play_boss_death_cry();
        reward_begin_defeat();
    }
}

unsigned char mausoleum_boss_intercept_update(unsigned int slot) {
    unsigned char role = mausoleum_boss_role(slot);
    if (!role) {
        return 0u;
    }
    BossActor *actor = &boss.actors[slot];
    if (role == MB_AIR) {
        unsigned char elapsed = FLIGHT_TICKS - actor->timer + 1u;
        /* Signed path (an unsigned 48u divisor wrapped every left/upward throw). */
        short x = mb_flight_position(actor->origin_x, actor->target_x, elapsed);
        short y = mb_flight_position(actor->origin_y, actor->target_y, elapsed);
        short arc = mb_flight_arc(elapsed);
        ENEMY_X(slot) = (unsigned char)x;
        ENEMY_Y(slot) = (unsigned char)(y - arc);
        /* Check contact before landing, including the final airborne tick.
         * Intro flights pass over the party without any contact. */
        if (!(boss.intro_air & (1u << slot))) {
            link_collision_check_link_collision(slot);
            if (overlap((unsigned char)slot)) {
                mausoleum_boss_contact(slot);
            }
        }
        if (actor->role == MB_AIR && actor->timer) {
            --actor->timer;
        }
        return 1u;
    }
    if (role == MB_DORMANT) {
        if (overlap((unsigned char)slot)) {
            mausoleum_boss_contact(slot);
        }
        return 1u;
    }
    if (actor->pose == MB_SEPARATE || boss.intro) {
        return 1u; /* Intro body is stationary and outside combat. */
    }
    if (role == MB_MAIN || role == MB_CHILD) {
        /* Large family keeps normal combat with bounded, slow room movement. */
        if (actor->pose == MB_WALK && (boss.clock & 7u) == 0u) {
            if (ENEMY_X(slot) < LINK_X && ENEMY_X(slot) < 224u) {
                ++ENEMY_X(slot);
            } else if (ENEMY_X(slot) > LINK_X && ENEMY_X(slot) > 32u) {
                --ENEMY_X(slot);
            }
            if (ENEMY_Y(slot) < LINK_Y && ENEMY_Y(slot) < 208u) {
                ++ENEMY_Y(slot);
            } else if (ENEMY_Y(slot) > LINK_Y &&
                       ENEMY_Y(slot) > (role == MB_MAIN ? MB_INTRO_Y : 112u)) {
                /* The 64px main stops at its back-wall start row. */
                --ENEMY_Y(slot);
            }
            ENEMY_DRAW_FRAME(slot) ^= 2u;
        }
        link_collision_check_monster_collisions(slot);
        return 1u;
    }
    return 0u;
}
