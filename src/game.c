// game.c -- see game.h. Units: 1/256 m (U), steps of 1/60 s, angles 65536 a turn.
#include <stdio.h>
#include <string.h>
#include "game.h"
#include "models.h"
#include "sound.h"

#define M(x) ((int32_t)((x) * U))           // metres
#define MPS(x) ((int32_t)((x) * U / 60))    // metres a second, as units a step
#define SEC(x) ((int32_t)((x) * 60))        // steps

game_info_t game_info;

static uint32_t seed_level, seed_play;
static int rnd(uint32_t *s, int n) { *s = *s * 1664525u + 1013904223u; return (int)((*s >> 8) % (uint32_t)n); }

// ---- the skiff ----------------------------------------------------------------------------
static struct {
    int32_t x, y, z, vx, vy;
    int32_t speed16;                        // units a step x 16
    int32_t bank, pitch;                    // the look, angles
    int spin_t, spin_cool, hurt_t, fire_cool, torp;
    bool bomb_was, spin_was;
} pl;

// ---- things in the world ------------------------------------------------------------------
enum { O_NONE, O_ROCK, O_ARCH, O_ISLAND, O_RING, O_GRING, O_PICK, O_JELLY, O_CRAB, O_BOAT };
typedef struct {
    uint8_t type, model;
    int16_t hp, t, fire_t, hit_t;
    int32_t x, y, z, x0, y0, vx, vz;
    uint16_t yaw, phase;
    bool passed;
} obj_t;
#define MAXOBJ 96
static obj_t obj[MAXOBJ];

typedef struct { int32_t x, y, z, vx, vy, vz; int16_t life; uint8_t kind; } shot_t;    // kind: 0 bolt, 1 torpedo
#define MAXBOLT 24
#define MAXESHOT 32
static shot_t bolt[MAXBOLT], eshot[MAXESHOT];
typedef struct { int32_t x, y, z, r; int16_t t, len; } boom_t;
#define MAXBOOM 24
static boom_t boom[MAXBOOM];

static struct {
    int phase;                              // 0 none, 1 rising, 2 fighting, 3 sinking
    int32_t x, y, dz;
    int t, hatch_t, volley_t, hit_t, hp;
    uint16_t arm_yaw;
} boss;

static int32_t next_seg_z;
static int wave_i;
static char notice[12];
static int notice_t;
static int over_t;
static bool fire_was;

static void say(const char *s) { snprintf(notice, sizeof notice, "%s", s); notice_t = SEC(1.6); }

static obj_t *spawn(int type, int model, int32_t x, int32_t y, int32_t z) {
    for (int i = 0; i < MAXOBJ; i++)
        if (!obj[i].type) {
            obj_t *o = &obj[i];
            memset(o, 0, sizeof *o);
            o->type = (uint8_t)type; o->model = (uint8_t)model;
            o->x = o->x0 = x; o->y = o->y0 = y; o->z = z;
            return o;
        }
    return NULL;
}

// an explosion's look with no sound (a ring's sparkle); true when there was room for it
static bool sparkle(int32_t x, int32_t y, int32_t z, int32_t r, int len) {
    for (int i = 0; i < MAXBOOM; i++)
        if (!boom[i].len) {
            boom[i] = (boom_t){x, y, z, r, 0, (int16_t)len};
            return true;
        }
    return false;
}

static void explode(int32_t x, int32_t y, int32_t z, int32_t r, int len) {
    if (sparkle(x, y, z, r, len) && r >= M(3)) sound_event(len >= 40 ? SND_BIGBOOM : SND_BOOM);
}

static void enemy_shot(int32_t x, int32_t y, int32_t z, int32_t speed) {
    // at where the skiff will be when it gets there: the skiff keeps on forward, so lead that (not
    // its turns: a skiff that keeps still is hit, one on the move dodges)
    const int32_t dx = pl.x - x, dy = pl.y - y, ahead = pl.speed16 / 16;
    int32_t dz = pl.z - z;
    uint32_t d = 0;
    for (int i = 0; i < 3; i++) {
        d = fx3_isqrt((uint64_t)((int64_t)dx * dx + (int64_t)dy * dy + (int64_t)dz * dz));
        if (!d) return;
        dz = pl.z - z + (int32_t)((int64_t)ahead * d / speed);   // where it is after the d / speed steps the shot takes
    }
    for (int i = 0; i < MAXESHOT; i++)
        if (!eshot[i].life) {
            eshot[i] = (shot_t){x, y, z, (int32_t)((int64_t)dx * speed / d), (int32_t)((int64_t)dy * speed / d),
                                (int32_t)((int64_t)dz * speed / d), SEC(5), 0};
            return;
        }
}

// ---- the reef: a piece every 60 m, from the level's own seed (the same every run) ----------
static void segment(int32_t z) {
    const int t = (int)(game_info.frames / 60);
    const int kind = rnd(&seed_level, 10);
    switch (kind) {
        case 0: break;                                      // open water
        case 1: case 2: {                                   // a few stacks
            const int n = 1 + rnd(&seed_level, 3);
            for (int i = 0; i < n; i++)
                spawn(O_ROCK, MD_ROCK_S + rnd(&seed_level, 2), M(rnd(&seed_level, 90) - 45), 0, z + M(rnd(&seed_level, 50)));
            break;
        }
        case 3: {                                           // an arch, a stack beside it
            const int32_t x = M(rnd(&seed_level, 50) - 25);
            spawn(O_ARCH, MD_ARCH, x, 0, z);
            spawn(O_ROCK, MD_ROCK_L, x + (x > 0 ? -M(34) : M(34)), 0, z + M(30));
            break;
        }
        case 4: case 5: {                                   // an island, crabs on it later in the run
            const int32_t x = M(rnd(&seed_level, 70) - 35);
            spawn(O_ISLAND, MD_ISLAND, x, 0, z);
            if (t > 20 && game_info.state == GS_PLAY) {
                obj_t *c = spawn(O_CRAB, MD_CRAB, x + M(4), M(1.4), z - M(4));
                if (c) { c->hp = 3; c->fire_t = (int16_t)(60 + rnd(&seed_level, 90)); }
                if (t > 70 && (c = spawn(O_CRAB, MD_CRAB, x - M(6), M(1.4), z + M(5)))) { c->hp = 3; c->fire_t = 120; }
            }
            break;
        }
        case 6: case 7: {                                   // rings in a line, now and then a green one
            const int32_t x = M(rnd(&seed_level, 50) - 25), y = M(6 + rnd(&seed_level, 12));
            const bool green = rnd(&seed_level, 4) == 0;
            for (int i = 0; i < 3; i++) spawn(green && i == 1 ? O_GRING : O_RING, green && i == 1 ? MD_GRING : MD_RING,
                                              x + M(i * 6) - M(6), y, z + M(i * 16));
            break;
        }
        case 8: {                                           // a big stack, a crate in its lee
            const int32_t x = M(rnd(&seed_level, 70) - 35);
            spawn(O_ROCK, MD_ROCK_L, x, 0, z);
            if (rnd(&seed_level, 2)) spawn(O_PICK, MD_PICK, x + (x > 0 ? -M(9) : M(9)), M(5), z + M(12));
            break;
        }
        default:                                            // a scatter of small stacks
            for (int i = 0; i < 4; i++) spawn(O_ROCK, MD_ROCK_S, M(rnd(&seed_level, 100) - 50), 0, z + M(rnd(&seed_level, 60)));
            break;
    }
}

// ---- the swarm, by the clock --------------------------------------------------------------
enum { W_LINE, W_VEE, W_BOATS, W_PAIRS, W_SAY };
static const struct { int16_t at, kind, n; const char *text; } WAVES[] = {
    {4, W_LINE, 4, 0}, {11, W_VEE, 5, 0}, {18, W_BOATS, 3, 0}, {24, W_LINE, 6, 0}, {31, W_PAIRS, 4, 0},
    {38, W_VEE, 5, 0}, {45, W_BOATS, 4, 0}, {52, W_LINE, 6, 0}, {60, W_SAY, 0, "WAVE 2"}, {62, W_PAIRS, 6, 0},
    {69, W_VEE, 7, 0}, {76, W_BOATS, 5, 0}, {82, W_LINE, 8, 0}, {90, W_PAIRS, 6, 0}, {97, W_VEE, 7, 0},
    {104, W_BOATS, 6, 0}, {110, W_SAY, 0, "WAVE 3"}, {112, W_LINE, 8, 0}, {118, W_PAIRS, 8, 0}, {125, W_VEE, 9, 0},
    {131, W_BOATS, 6, 0},
};

static void jelly(int32_t x, int32_t y, int32_t z, int amp, int fire_t) {
    obj_t *o = spawn(O_JELLY, MD_JELLY, x, y, z);
    if (!o) return;
    o->hp = 2;
    o->vz = -MPS(7);
    o->phase = (uint16_t)rnd(&seed_play, 65536);
    o->t = (int16_t)amp;
    o->fire_t = (int16_t)fire_t;
}

static void wave(int kind, int n) {
    const int32_t z = pl.z + M(200);
    switch (kind) {
        case W_LINE:
            for (int i = 0; i < n; i++) jelly(M(-30) + M(60) * i / (n > 1 ? n - 1 : 1), M(8 + 4 * (i & 1)), z + M(6 * i), 8, 80 + 40 * i);
            break;
        case W_VEE:
            for (int i = 0; i < n; i++) {
                const int k = i - n / 2;
                jelly(pl.x + M(7) * k, M(12) + M(2) * (k < 0 ? -k : k), z + M(10) * (k < 0 ? -k : k), 4, 60 + 30 * i);
            }
            break;
        case W_BOATS:
            for (int i = 0; i < n; i++) {
                const bool left = i & 1;
                obj_t *o = spawn(O_BOAT, MD_BOAT, left ? M(-70) : M(70), 0, z + M(25) * i);
                if (o) { o->hp = 3; o->vx = left ? MPS(15) : -MPS(15); o->yaw = left ? 16384 : 49152; o->fire_t = (int16_t)(90 + 40 * i); }
            }
            break;
        case W_PAIRS:
            for (int i = 0; i < n; i++) jelly(i & 1 ? M(-12) : M(12), M(10 + 3 * (i % 3)), z + M(18) * (i / 2), 20, 50 + 25 * i);
            break;
    }
}

// ---- the run ------------------------------------------------------------------------------
static void reset_world(void) {
    memset(obj, 0, sizeof obj);
    memset(bolt, 0, sizeof bolt);
    memset(eshot, 0, sizeof eshot);
    memset(boom, 0, sizeof boom);
    memset(&boss, 0, sizeof boss);
    memset(&pl, 0, sizeof pl);
    pl.y = M(8);
    pl.speed16 = MPS(36) * 16;
    seed_level = 0x5EEDu;
    seed_play = 0xC0FFEEu;
    next_seg_z = M(120);
    wave_i = 0;
    notice_t = 0;
    game_info.frames = 0;
    game_info.boss_hp = -1;
}

void game_init(void) {
    static bool built;
    if (!built) { models_init(); built = true; }
    const uint32_t best = game_info.best, runs = game_info.runs, deaths = game_info.deaths, clears = game_info.clears;
    const bool roll = game_info.roll_on, numbers = game_info.numbers, invert = game_info.invert_on;
    memset(&game_info, 0, sizeof game_info);
    game_info.best = best; game_info.runs = runs; game_info.deaths = deaths; game_info.clears = clears;
    game_info.roll_on = roll; game_info.numbers = numbers; game_info.invert_on = invert;
    reset_world();
    game_info.state = GS_TITLE;
}

void game_start(void) {
    reset_world();
    game_info.state = GS_PLAY;
    game_info.score = 0;
    game_info.shield = 100;
    game_info.bombs = 3;
    game_info.runs++;
    say("GO!");
}

static void hurt(int n) {
    if (pl.hurt_t || game_info.state != GS_PLAY) return;
    game_info.shield -= n;
    pl.hurt_t = SEC(1);
    sound_event(SND_HURT);
    if (game_info.shield <= 0) {
        game_info.shield = 0;
        game_info.state = GS_DEAD;
        game_info.deaths++;
        over_t = 0;
        for (int i = 0; i < 4; i++) explode(pl.x + M(i - 1.5), pl.y + M(i & 1), pl.z + M(2 * i), M(5 + 2 * i), 40 + 10 * i);
    }
}

static void score(uint32_t n) {
    game_info.score += n;
    if (game_info.score > game_info.best) game_info.best = game_info.score;
}

static void kill(obj_t *o) {
    static const uint16_t pts[] = {[O_JELLY] = 100, [O_CRAB] = 200, [O_BOAT] = 150};
    score(pts[o->type]);
    explode(o->x, o->y + M(1), o->z, M(4), 30);
    o->type = O_NONE;
}

static bool near3(int32_t ax, int32_t ay, int32_t az, int32_t bx, int32_t by, int32_t bz, int32_t r) {
    const int32_t dx = ax - bx, dy = ay - by, dz = az - bz;
    return dx > -r && dx < r && dy > -r && dy < r && dz > -r && dz < r;
}

// the boss's core, in the world
static void core_at(int32_t *x, int32_t *y, int32_t *z) { *x = boss.x; *y = boss.y + M(1.4); *z = pl.z + boss.dz - M(6.2); }   // (the dredger is turned: its bow at the skiff

static void boss_damage(int n) {
    if (boss.phase != 2) return;
    boss.hp -= n;
    boss.hit_t = 8;
    if (boss.hp <= 0) {
        boss.hp = 0;
        boss.phase = 3;
        boss.t = 0;
        score(5000);
        say("SUNK IT!");
    }
    game_info.boss_hp = boss.hp;
}

static void burst(int32_t x, int32_t y, int32_t z) {
    explode(x, y, z, M(14), 36);
    for (int i = 0; i < MAXOBJ; i++) {
        obj_t *o = &obj[i];
        if ((o->type == O_JELLY || o->type == O_CRAB || o->type == O_BOAT) && near3(o->x, o->y, o->z, x, y, z, M(16))) kill(o);
    }
    for (int i = 0; i < MAXESHOT; i++)
        if (eshot[i].life && near3(eshot[i].x, eshot[i].y, eshot[i].z, x, y, z, M(16))) eshot[i].life = 0;
    if (boss.phase == 2) {
        int32_t cx, cy, cz;
        core_at(&cx, &cy, &cz);
        if (near3(cx, cy, cz, x, y, z, M(18))) boss_damage(boss.hatch_t >= SEC(4) ? 8 : 2);
    }
}

static void skiff_step(const game_in_t *in) {
    const bool flying = game_info.state == GS_PLAY || game_info.state == GS_TITLE;
    int32_t sx = in->sx, sy = game_info.invert_on ? -in->sy : in->sy;    // inverted: up dives, down climbs
    if (game_info.state == GS_TITLE) {                      // the title: it cruises by itself
        sx = (int32_t)(fx3_sin((uint16_t)(game_info.frames * 90)) / 12);
        sy = 0;
    }
    if (!flying) sx = sy = 0;
    pl.vx = sx * MPS(26) / 4096;
    pl.vy = sy * MPS(18) / 4096;
    pl.x += pl.vx;
    pl.y += pl.vy;
    if (pl.x < -M(38)) pl.x = -M(38);
    if (pl.x > M(38)) pl.x = M(38);
    if (pl.y < M(2.5)) pl.y = M(2.5);
    if (pl.y > M(24)) pl.y = M(24);
    const int32_t want = in->boost && flying ? MPS(60) * 16 : in->brake && flying ? MPS(20) * 16 : MPS(36) * 16;
    pl.speed16 += (want - pl.speed16) / 12;
    if (game_info.state == GS_DEAD || game_info.state == GS_OVER) pl.speed16 -= pl.speed16 / 30;
    pl.z += pl.speed16 / 16;
    sound_speed((pl.speed16 - MPS(20) * 16) * 4096 / ((MPS(60) - MPS(20)) * 16));
    pl.bank += (-sx * FX3_DEG(35) / 4096 - pl.bank) / 6;
    pl.pitch += (sy * FX3_DEG(12) / 4096 - pl.pitch) / 8;
    if (pl.spin_t) pl.spin_t--;
    if (pl.spin_cool) pl.spin_cool--;
    if (pl.hurt_t) pl.hurt_t--;
    if (pl.fire_cool) pl.fire_cool--;
    if (game_info.state != GS_PLAY) return;
    if (in->spin && !pl.spin_was && !pl.spin_cool) { pl.spin_t = 36; pl.spin_cool = 90; }
    pl.spin_was = in->spin;
    if (in->fire && !pl.fire_cool)
        for (int side = -1, k = 0; side <= 1 && k < MAXBOLT; side += 2)
            for (; k < MAXBOLT; k++)
                if (!bolt[k].life) {
                    bolt[k] = (shot_t){pl.x + side * M(1.3), pl.y + M(0.2), pl.z + M(2.5), pl.vx / 3, 0,
                                       pl.speed16 / 16 + MPS(150), 48, 0};
                    pl.fire_cool = 7;
                    sound_event(SND_SHOT);
                    break;
                }
    if (in->bomb && !pl.bomb_was && game_info.bombs > 0 && !pl.torp)
        for (int k = 0; k < MAXBOLT; k++)
            if (!bolt[k].life) {
                bolt[k] = (shot_t){pl.x, pl.y - M(0.5), pl.z + M(2), pl.vx / 2, 0, pl.speed16 / 16 + MPS(70), 54, 1};
                pl.torp = 1;
                game_info.bombs--;
                sound_event(SND_TORP);
                break;
            }
    pl.bomb_was = in->bomb;
}

static void shots_step(void) {
    for (int i = 0; i < MAXBOLT; i++) {
        shot_t *b = &bolt[i];
        if (!b->life) continue;
        b->x += b->vx; b->y += b->vy; b->z += b->vz;
        b->life--;
        bool done = !b->life;
        for (int k = 0; k < MAXOBJ && !done; k++) {
            obj_t *o = &obj[k];
            const int32_t r = b->kind ? M(5) : o->type == O_BOAT ? M(2.6) : M(2.2);
            if ((o->type == O_JELLY || o->type == O_CRAB || o->type == O_BOAT) && near3(b->x, b->y, b->z, o->x, o->y + M(0.6), o->z, r)) {
                done = true;
                if (!b->kind && --o->hp <= 0) kill(o);
                else if (!b->kind) o->hit_t = 6;
            }
            if ((o->type == O_ROCK || o->type == O_ARCH) && !b->kind && near3(b->x, 0, b->z, o->x, 0, o->z, M(2.5)) && b->y < M(10))
                done = true;
        }
        if (!done && boss.phase == 2) {
            int32_t cx, cy, cz;
            core_at(&cx, &cy, &cz);
            const int32_t r = b->kind ? M(6) : M(3);
            if (b->x > cx - r && b->x < cx + r && b->z > cz - r && b->z < cz + r && b->y < M(5.5)) {
                done = true;
                if (!b->kind) { if (boss.hatch_t >= SEC(4)) boss_damage(1); else explode(b->x, b->y, b->z, M(1), 8); }
            } else if (near3(b->x, b->y, b->z, boss.x, boss.y + M(2), pl.z + boss.dz, M(10)) && b->z > pl.z + boss.dz - M(6)) {
                done = true;                                    // the hull: a spark
                explode(b->x, b->y, b->z, M(1), 8);
            }
        }
        if (done) {
            if (b->kind) { burst(b->x, b->y, b->z); pl.torp = 0; }
            b->life = 0;
        }
    }
    for (int i = 0; i < MAXESHOT; i++) {
        shot_t *s = &eshot[i];
        if (!s->life) continue;
        s->x += s->vx; s->y += s->vy; s->z += s->vz;
        s->life--;
        if (s->z < pl.z - M(20) || s->y < 0) { s->life = 0; continue; }
        if (game_info.state == GS_PLAY && near3(s->x, s->y, s->z, pl.x, pl.y, pl.z, M(1.8))) {
            s->life = 0;
            if (pl.spin_t) explode(s->x, s->y, s->z, M(1.2), 10);      // turned away by the spin
            else { hurt(10); explode(s->x, s->y, s->z, M(2), 16); }
        }
    }
    for (int i = 0; i < MAXBOOM; i++)
        if (boom[i].len && ++boom[i].t >= boom[i].len) boom[i].len = 0;
}

static void objects_step(void) {
    const int32_t ahead = M(320);
    while (boss.phase == 0 && next_seg_z < pl.z + ahead) { segment(next_seg_z); next_seg_z += M(60); }
    for (int i = 0; i < MAXOBJ; i++) {
        obj_t *o = &obj[i];
        if (!o->type) continue;
        if (o->z < pl.z - M(30)) { o->type = O_NONE; continue; }
        const int32_t dz = o->z - pl.z;
        if (o->hit_t) o->hit_t--;
        switch (o->type) {
            case O_JELLY:
                o->z += o->vz;
                o->phase += 300;
                o->x = o->x0 + o->t * (fx3_sin(o->phase) * (U / 4)) / 32768 * 4;
                o->y = o->y0 + (fx3_sin((uint16_t)(o->phase * 2)) * U) / 32768;
                o->yaw += 500;
                break;
            case O_CRAB: {
                const int32_t dx = pl.x - o->x;
                o->yaw = fx3_atan2(dx, -dz);                // facing the skiff
                break;
            }
            case O_BOAT:
                o->x += o->vx;
                if (o->x < -M(90) || o->x > M(90)) o->type = O_NONE;
                break;
            case O_PICK: o->yaw += 900; break;
        }
        if (!o->type) continue;
        // firing
        if ((o->type == O_JELLY || o->type == O_CRAB || o->type == O_BOAT) && game_info.state == GS_PLAY && --o->fire_t <= 0) {
            o->fire_t = (int16_t)(o->type == O_CRAB ? 150 : 130 + rnd(&seed_play, 90));
            if (dz > M(35) && dz < M(140)) enemy_shot(o->x, o->y + M(1), o->z - M(1), MPS(o->type == O_CRAB ? 26 : 22));
        }
        if (game_info.state != GS_PLAY) continue;
        // the skiff against it
        switch (o->type) {
            case O_ROCK: case O_ARCH: {
                const int32_t r = o->type == O_ARCH ? M(2.3) : o->model == MD_ROCK_L ? M(5) : o->model == MD_ROCK_M ? M(3.6) : M(2.9);
                const int32_t h = o->model == MD_ROCK_L ? M(19) : o->model == MD_ROCK_M ? M(11) : o->type == O_ARCH ? M(13.4) : M(6.5);
                const int32_t xs[2] = {o->type == O_ARCH ? o->x - M(7) : o->x, o->x + M(7)};
                for (int k = 0; k < (o->type == O_ARCH ? 2 : 1); k++) {
                    const int32_t dx = pl.x - xs[k];
                    if (dx > -(r + M(1.6)) && dx < r + M(1.6) && dz > -(r + M(2)) && dz < r + M(2) && pl.y < h) {
                        hurt(20);
                        pl.x = xs[k] + (dx >= 0 ? r + M(1.7) : -(r + M(1.7)));
                    }
                }
                if (o->type == O_ARCH) {                                    // the span, and through it
                    if (dz > -M(2) && dz < M(2) && pl.x > o->x - M(9) && pl.x < o->x + M(9) && pl.y > M(10.4) && pl.y < M(14))
                        hurt(20);
                    if (!o->passed && dz < 0 && pl.x > o->x - M(5) && pl.x < o->x + M(5) && pl.y < M(11)) {
                        o->passed = true;
                        score(100);
                        say("ARCH +100");
                    }
                }
                break;
            }
            case O_RING: case O_GRING:
                if (!o->passed && dz < M(1) && dz > -M(2)) {
                    o->passed = true;
                    if (near3(pl.x, pl.y, 0, o->x, o->y, 0, M(3.3))) {
                        if (o->type == O_RING) score(50);
                        else { game_info.shield = game_info.shield + 25 > 100 ? 100 : game_info.shield + 25; say("SHIELD+"); }
                        sparkle(o->x, o->y, o->z, M(3.5), 14);     // a sparkle, and a chime instead of a boom
                        sound_event(SND_RING);
                        o->type = O_NONE;
                    }
                }
                break;
            case O_PICK:
                if (near3(pl.x, pl.y, pl.z, o->x, o->y, o->z, M(2.6))) {
                    if (game_info.bombs < 6) game_info.bombs++;
                    say("+CHARGE");
                    sound_event(SND_PICK);
                    o->type = O_NONE;
                }
                break;
            case O_JELLY: case O_BOAT:
                if (near3(pl.x, pl.y, pl.z, o->x, o->y + M(0.5), o->z, M(2.4))) { hurt(15); kill(o); }
                break;
        }
    }
}

static void boss_step(void) {
    const int at = SEC(REEF_BOSS_AT);
    if (boss.phase == 0 && game_info.state == GS_PLAY && (int)game_info.frames >= at) {
        boss.phase = 1;
        boss.t = 0;
        boss.dz = M(170);
        boss.y = -M(14);
        boss.hp = 60;
        game_info.boss_hp = boss.hp;
        say("WARNING");
        sound_event(SND_WARN);
    }
    if (!boss.phase) return;
    boss.t++;
    if (boss.hit_t) boss.hit_t--;
    boss.x = (fx3_sin((uint16_t)(boss.t * 70)) * M(10)) / 32768;
    boss.arm_yaw = (uint16_t)(fx3_sin((uint16_t)(boss.t * 110)) / 3 + 32768);
    switch (boss.phase) {
        case 1:                                             // it comes up out of the water and closes in
            if (boss.y < 0) boss.y += M(0.08);
            if (boss.dz > M(56)) boss.dz -= M(0.4);
            else { boss.dz = M(56); boss.phase = 2; boss.hatch_t = 0; boss.volley_t = SEC(2); }
            break;
        case 2: {
            boss.y = 0;
            boss.hatch_t = (boss.hatch_t + 1) % SEC(7);     // shut for 4 s, open for 3
            const bool angry = boss.hp <= 30;
            if (--boss.volley_t <= 0) {
                boss.volley_t = angry ? SEC(1.1) : SEC(1.8);
                const int32_t z = pl.z + boss.dz - M(3.1);
                for (int s = -1; s <= 1; s += 2) enemy_shot(boss.x + s * M(6.6), boss.y + M(4.6), z, MPS(angry ? 30 : 24));
                if (angry) enemy_shot(boss.x, M(10), z - M(3), MPS(20));
            }
            if (angry && boss.t % SEC(6) == 0) {
                jelly(boss.x - M(8), M(10), pl.z + boss.dz - M(4), 6, 60);
                jelly(boss.x + M(8), M(14), pl.z + boss.dz - M(4), 6, 90);
            }
            break;
        }
        case 3:                                             // sinking, on fire
            boss.y -= M(0.05);
            if (boss.t % 9 == 0)
                explode(boss.x + M(rnd(&seed_play, 18) - 9), boss.y + M(2 + rnd(&seed_play, 8)), pl.z + boss.dz + M(rnd(&seed_play, 10) - 5), M(5), 30);
            if (boss.t > SEC(3.5) && game_info.state == GS_PLAY) {
                game_info.state = GS_CLEAR;
                game_info.clears++;
                score((uint32_t)game_info.shield * 50);
                over_t = 0;
            }
            if (boss.y < -M(16)) boss.phase = 4;
            break;
    }
}

void game_step(const game_in_t *in) {
    if (in->roll) { game_info.roll_on = !game_info.roll_on; say(game_info.roll_on ? "ROLL ON" : "ROLL OFF"); }
    if (in->invert) { game_info.invert_on = !game_info.invert_on; say(game_info.invert_on ? "INVERT ON" : "INVERT OFF"); }
    if (in->numbers) game_info.numbers = !game_info.numbers;
    if (in->pause && (game_info.state == GS_PLAY)) game_info.paused = !game_info.paused;
    const bool fire_now = in->fire && !fire_was;
    fire_was = in->fire;
    if (game_info.paused) return;
    switch (game_info.state) {
        case GS_TITLE: if (fire_now) { game_start(); return; } break;
        case GS_DEAD: if (++over_t > SEC(2)) { game_info.state = GS_OVER; over_t = 0; } break;
        case GS_OVER: case GS_CLEAR:
            if (++over_t > SEC(7) || (over_t > SEC(1.5) && fire_now)) { game_start(); return; }
            break;
    }
    game_info.frames++;
    while (game_info.state == GS_PLAY && wave_i < (int)(sizeof WAVES / sizeof WAVES[0]) && (int)game_info.frames >= SEC(WAVES[wave_i].at)) {
        if (boss.phase == 0) {
            if (WAVES[wave_i].kind == W_SAY) say(WAVES[wave_i].text);
            else wave(WAVES[wave_i].kind, WAVES[wave_i].n);
        }
        wave_i++;
    }
    skiff_step(in);
    objects_step();
    boss_step();
    shots_step();
    if (notice_t) notice_t--;
}

// ---- the picture ----------------------------------------------------------------------------
static fx3_cam cam;
static int16_t cam_pitch = -1;

static void camera(void) {
    // behind and above: the skiff stays below the middle at any height, and moves a little either way
    const fx3_v eye = {pl.x * 13 / 16, pl.y * 7 / 8 + M(4.5), pl.z - M(15)};
    const uint16_t yaw = (uint16_t)((int16_t)fx3_atan2(pl.x - eye.x, M(15)) / 2);
    if (cam_pitch < 0) {                                    // the pitch that puts the horizon on its row
        int lo = 0, hi = FX3_DEG(30);
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            fx3_cam_set(&cam, eye, 0, (int16_t)mid, 128 * 16, 92 * 16, 170, M(7));
            fx3_v d = fx3_dir_to_cam(&cam, (fx3_v){0, 0, 1 << 20});
            poly_v s;
            fx3_project(&cam, d, &s);
            if (s.y > HORIZON * 16) lo = mid + 1; else hi = mid;
        }
        cam_pitch = (int16_t)lo;
    }
    fx3_cam_set(&cam, eye, yaw, cam_pitch, 128 * 16, 92 * 16, 170, M(7));   // near: 7 m, half way to the skiff
}

static void draw_hud(void) {
    render_rect(0, VIEW_H, 256, 8, K_BLACK);
    if (game_info.state == GS_TITLE) render_text(152, VIEW_H, "BEST", K_GRAY);     // and the best score at the right
    else {                                              // the shield, then the depth charges
        const int s = game_info.shield, w = s * 64 / 100;
        render_rect(8, VIEW_H + 1, w, 6, s < 30 ? K_LRED : K_LGREEN);
        render_rect(8 + w, VIEW_H + 1, 64 - w, 6, s < 30 ? K_DRED : K_DGREEN);
        for (int i = 0; i < game_info.bombs; i++) render_rect(80 + 8 * i, VIEW_H + 1, 5, 6, K_LYELLOW);
    }
    if (notice_t && (notice_t > SEC(0.5) || notice_t & 8)) render_text(128, VIEW_H, notice, K_WHITE);
    else if (game_info.boss_hp > 0) {
        render_text(128, VIEW_H, "CORE", K_LRED);
        render_rect(164, VIEW_H + 2, game_info.boss_hp / 2, 4, K_LRED);
    }
    char sc[8];
    snprintf(sc, sizeof sc, "%06u", (unsigned)((game_info.state == GS_TITLE ? game_info.best : game_info.score) % 1000000));
    render_text(200, VIEW_H, sc, K_WHITE);
}

void game_draw(uint8_t *canvas, const char *numbers) {
    camera();
    const uint16_t roll = game_info.roll_on ? (uint16_t)(-pl.bank * 5 / 8) : 0;
    render_begin(canvas, &cam, roll);
    render_background(cam.eye.z);
    rot_t r;
    rot_ypr(&r, 0, 0, 0);
    // the skiff's shadow on the water
    if (game_info.state != GS_OVER && game_info.state != GS_DEAD) render_water(pl.x, pl.z, M(1.1), M(1.5), K_BLACK);
    for (int i = 0; i < MAXOBJ; i++) {
        const obj_t *o = &obj[i];
        if (!o->type) continue;
        rot_ypr(&r, o->yaw, 0, 0);
        render_model(&models[o->model], (fx3_v){o->x, o->y, o->z}, &r, o->hit_t & 2);
    }
    if (boss.phase && boss.phase < 4) {
        const int32_t bz = pl.z + boss.dz;          // (its bow, the core's side, faces +z: the skiff is behind it)
        rot_ypr(&r, 32768, 0, 0);                   // so turn it round: the bow at the skiff
        render_model(&models[MD_DREDGER], (fx3_v){boss.x, boss.y, bz}, &r, boss.hit_t & 2);
        rot_ypr(&r, boss.arm_yaw, 0, 0);
        render_model(&models[MD_ARM], (fx3_v){boss.x, boss.y + M(10.6), bz + M(2.5)}, &r, 0);
        const int32_t lift = boss.phase == 2 && boss.hatch_t >= SEC(4) ? M(2.7) : 0;
        rot_ypr(&r, 32768, 0, 0);
        render_model(&models[MD_HATCH], (fx3_v){boss.x, boss.y + M(0.25) + lift, bz - M(6.55)}, &r, 0);
    }
    for (int i = 0; i < MAXBOLT; i++)
        if (bolt[i].life) render_ball((fx3_v){bolt[i].x, bolt[i].y, bolt[i].z}, bolt[i].kind ? M(0.7) : M(0.4),
                                      bolt[i].kind ? K_WHITE : K_LYELLOW, bolt[i].kind ? 6 : 4, 0);
    for (int i = 0; i < MAXESHOT; i++)
        if (eshot[i].life) render_ball((fx3_v){eshot[i].x, eshot[i].y, eshot[i].z}, M(0.55), K_LRED, 4, (uint16_t)(eshot[i].life * 1500));
    for (int i = 0; i < MAXBOOM; i++)
        if (boom[i].len) {                          // a flash, then puffs that spread and go out
            const boom_t *b = &boom[i];
            const int k = b->t * 4 / b->len;
            const int32_t grow = b->r * (b->t + 3) / (b->len + 3), out = b->r * b->t / b->len;
            if (k == 0) render_ball((fx3_v){b->x, b->y, b->z}, grow, K_WHITE, 8, (uint16_t)(b->t * 900));
            else if (b->r >= M(3)) {
                static const uint8_t colour[4] = {K_WHITE, K_LYELLOW, K_DYELLOW, K_GRAY};
                const int32_t puff = b->r * (b->len - b->t) / (b->len * 2) + M(0.3);
                for (int j = 0; j < 4; j++) {
                    const uint16_t a = (uint16_t)(j * 16384 + i * 5000);
                    const int32_t px = b->x + out * fx3_sin(a) / 32768, py = b->y + out * fx3_cos(a) / 65536 + out / 4;
                    render_ball((fx3_v){px, py, b->z}, puff, colour[k], 6, (uint16_t)(b->t * 900 + j * 3000));
                }
                if (k == 1) render_ball((fx3_v){b->x, b->y, b->z}, grow / 2, K_LRED, 6, 0);
            } else render_ball((fx3_v){b->x, b->y, b->z}, grow / (k + 1), k == 1 ? K_LYELLOW : K_DYELLOW, 6, (uint16_t)(b->t * 900));
        }
    if (game_info.state == GS_PLAY || game_info.state == GS_TITLE || game_info.state == GS_CLEAR) {
        const uint16_t spin = pl.spin_t ? (uint16_t)((36 - pl.spin_t) * 65536 / 36) : 0;
        rot_ypr(&r, 0, (uint16_t)pl.pitch, (uint16_t)(-pl.bank + spin));
        render_model(&models[MD_SKIFF], (fx3_v){pl.x, pl.y, pl.z}, &r, pl.hurt_t & 4);
    }
    render_flush();
    if (game_info.state == GS_PLAY) render_cross((fx3_v){pl.x + pl.vx * 20, pl.y, pl.z + M(45)}, K_WHITE);
    draw_hud();
    if (numbers && game_info.numbers) render_box_text(1, numbers, K_WHITE, K_DBLUE);
    switch (game_info.state) {
        case GS_TITLE:
            render_box_text(7, "REEF RUNNER", K_LYELLOW, K_DBLUE);
            render_box_text(10, "FIRE TO START", K_WHITE, K_DBLUE);
            break;
        case GS_OVER: render_box_text(9, "GAME OVER", K_WHITE, K_DRED); break;
        case GS_CLEAR: render_box_text(9, "REEF CLEAR", K_LYELLOW, K_DBLUE); break;
    }
    if (game_info.paused) render_box_text(11, "PAUSED", K_WHITE, K_DBLUE);
}

#ifdef REEF_AUTOPILOT
// ---- a test pilot -------------------------------------------------------------------------------
void game_autopilot(game_in_t *in) {
    static uint32_t n;
    n++;
    memset(in, 0, sizeof *in);
    if (game_info.state != GS_PLAY) { in->fire = game_info.state == GS_TITLE && (n / 20) & 1; return; }   // the title; the ends run out
    in->fire = true;
    int32_t tx = 0, ty = M(9), best = M(150);
    int crowd = 0;
    for (int i = 0; i < MAXOBJ; i++) {                       // the nearest drone ahead
        const obj_t *o = &obj[i];
        if (o->type != O_JELLY && o->type != O_CRAB && o->type != O_BOAT) continue;
        const int32_t dz = o->z - pl.z;
        if (dz < M(12) || dz > M(150)) continue;
        if (dz < M(60)) crowd++;
        if (dz < best) { best = dz; tx = o->x; ty = o->y + M(0.6); }
    }
    if (boss.phase == 2) {
        int32_t cx, cy, cz;
        core_at(&cx, &cy, &cz);
        tx = cx; ty = M(3);
        if (boss.hatch_t >= SEC(4.3) && boss.hatch_t < SEC(6.5) && game_info.bombs > 0 && n % 50 == 0) in->bomb = true;
        if (ty < M(3)) ty = M(3);
    }
    for (int i = 0; i < MAXOBJ; i++) {                       // the stacks and arches ahead: go round or over
        const obj_t *o = &obj[i];
        if (o->type != O_ROCK && o->type != O_ARCH) continue;
        const int32_t dz = o->z - pl.z;
        if (dz < 0 || dz > M(45)) continue;
        const int32_t dx = pl.x - o->x;
        if (dx > -M(9) && dx < M(9)) { tx = o->x + (dx >= 0 ? M(12) : -M(12)); if (o->model == MD_ROCK_L) ty = M(22); }
    }
    for (int i = 0; i < MAXESHOT; i++)                      // a shot about to land: spin
        if (eshot[i].life && near3(eshot[i].x, eshot[i].y, eshot[i].z, pl.x, pl.y, pl.z, M(9))) in->spin = true;
    if (crowd >= 4 && game_info.bombs > 1 && n % 30 == 0) in->bomb = true;
    const int32_t ex = tx - pl.x, ey = ty - pl.y;
    in->sx = (int16_t)(ex > M(3) ? 4096 : ex < -M(3) ? -4096 : ex * 4096 / M(3));
    in->sy = (int16_t)(ey > M(3) ? 4096 : ey < -M(3) ? -4096 : ey * 4096 / M(3));
    in->boost = boss.phase == 0 && best == M(150) && (n / 240) % 3 == 0;
}
#endif
