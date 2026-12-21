// input.c -- see input.h
#include <stdlib.h>
#include "input.h"
#include "cvinput.h"
#include "gamepad.h"

static int32_t ramp[2];             // the 8-way stick's push on each axis, -4096..4096
static int last_key;
static uint32_t last_buttons;

void input_init(void) { ramp[0] = ramp[1] = 0; last_key = -1; last_buttons = 0; }

// a digital axis: held this way (-1, 0, 1). From 1/3 at once to all the way in 1/4 s, back in 1/10 s
static int32_t ramp_axis(int32_t a, int dir) {
    if (dir == 0) {
        const int32_t back = 4096 / 6;
        return a > back ? a - back : a < -back ? a + back : 0;
    }
    if (dir > 0 && a < 1365) a = 1365;
    if (dir < 0 && a > -1365) a = -1365;
    a += dir * (4096 / 15);
    return a > 4096 ? 4096 : a < -4096 ? -4096 : a;
}

// an analog axis: a dead zone, then gentle near the middle
static int32_t analog(int32_t v) {
    const int32_t dead = 300, max = GP_STICK_MAX - dead;
    if (v > -dead && v < dead) return 0;
    v = v > 0 ? v - dead : v + dead;
    if (v > max) v = max;
    if (v < -max) v = -max;
    const int32_t a = abs(v);
    return (int32_t)((int64_t)v * (a + max) * 4096 / ((int64_t)2 * max * max));
}

void input_map(const input_raw_t *r, game_in_t *g) {
    const uint32_t b = r->pad ? r->buttons : 0;
    const uint32_t pressed = b & ~last_buttons;
    const int dx = ((r->held & CVIN_RIGHT) || (b & GP_RIGHT) ? 1 : 0) - ((r->held & CVIN_LEFT) || (b & GP_LEFT) ? 1 : 0);
    const int dy = ((r->held & CVIN_UP) || (b & GP_UP) ? 1 : 0) - ((r->held & CVIN_DOWN) || (b & GP_DOWN) ? 1 : 0);
    ramp[0] = ramp_axis(ramp[0], dx);
    ramp[1] = ramp_axis(ramp[1], dy);
    const int32_t ax = r->pad ? analog(r->lx) : 0, ay = r->pad ? analog(r->ly) : 0;
    g->sx = (int16_t)(ax ? ax : ramp[0]);
    g->sy = (int16_t)(ay ? ay : ramp[1]);
    const int k = r->key;
    g->fire = (r->held & CVIN_FIRE_L) || (b & GP_SOUTH);
    g->bomb = (r->held & CVIN_FIRE_R) || (b & GP_EAST);
    g->boost = k == 3 || k == 12 || (b & (GP_R | GP_ZR));
    g->brake = k == 1 || k == 13 || (b & (GP_L | GP_ZL));
    g->spin = k == 5 || (b & GP_NORTH);
    const bool key_new = k != last_key;
    // Select and Start held together are the way back to the menu (the SDK's): neither acts then
    g->pause = (key_new && k == 11) || ((pressed & GP_PLUS) && !(b & GP_MINUS));
    g->roll = (key_new && k == 0) || ((pressed & GP_MINUS) && !(b & GP_PLUS));
    g->numbers = (key_new && k == 8) || (pressed & GP_RSTICK);
    g->invert = (key_new && k == 2) || (pressed & GP_LSTICK);
    last_key = k;
    last_buttons = b;
}
