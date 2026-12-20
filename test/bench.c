// SPDX-License-Identifier: MIT
// test/bench.c -- Reef Runner's work for each list, for tools/armcount: the
// game's step, a picture every other list (render.c into lib/poly's canvas,
// lib/g2buf's tiles) and the list, as main.c makes them, with an autopilot
// at the controls: the cannon held, the stick round the box, a depth charge
// every few seconds.
//
//   tools/armcount/build.sh /tmp/reef.elf test/bench.c src/frame.c src/game.c src/input.c src/models.c \
//       src/render.c src/sound.c lib/poly/poly.c lib/fix3d/fix3d.c lib/g2buf/g2buf.c -- -Isrc
//   $ARM_PY tools/armcount/armcount.py /tmp/reef.elf --lists 1800 --from 120 \
//       --print bench_pics bench_late bench_bytes bench_bytes_max bench_state bench_boss
//
// (one command, on two lines). -DREEF_BOSS_AT=10 brings the dredger in 10 s
// into the run. On the computer, tools/armcount/host.sh with the same files.
#include <stdint.h>
#include <string.h>

#include "benchclock.h"
#include "frame.h"
#include "game.h"
#include "input.h"
#include "cvframes.h"
#include "cvinput.h"

uint8_t bench_data[4];
static uint8_t list[CVF_LIST_MAX];

// what the run ends on (--print)
uint32_t bench_stack, bench_pics, bench_late, bench_bytes, bench_bytes_max, bench_drawn, bench_state, bench_boss, bench_score, bench_len_max;

static void autopilot(uint32_t n, input_raw_t *r) {
    static const uint8_t dirs[8] = {CVIN_LEFT, CVIN_LEFT | CVIN_UP, CVIN_UP, CVIN_UP | CVIN_RIGHT, CVIN_RIGHT,
                                    CVIN_RIGHT | CVIN_DOWN, CVIN_DOWN, 0};
    memset(r, 0, sizeof *r);
    r->key = -1;
    if (n < 30) return;                                     // the title
    if (n < 40) { r->held = CVIN_FIRE_L; return; }          // fire to start
    if (n < 45) return;
    r->held = (uint8_t)(CVIN_FIRE_L | dirs[(n / 48) % 8]);
    if (n % 400 < 4) r->held |= CVIN_FIRE_R;                // a depth charge
    if (n % 700 > 600) r->key = 3;                          // boost
}

static void bench_list(void) {
    static uint32_t n;
    input_raw_t raw;
    autopilot(n++, &raw);
    game_in_t in;
    input_map(&raw, &in);
    const size_t len = frame_list(&in, list);
    if (len > bench_len_max) bench_len_max = (uint32_t)len;
    bench_pics = frame_stats.shown;
    bench_drawn = frame_stats.drawn;
    bench_late = frame_stats.late;
    bench_bytes = frame_stats.shown > 3 ? frame_stats.bytes / (frame_stats.shown - 3) : 0;
    bench_bytes_max = frame_stats.bytes_max;
    bench_state = (uint32_t)game_info.state;
    bench_boss = (uint32_t)game_info.boss_hp;
    bench_score = game_info.score;
}

#ifdef BENCH_HOST
#include <stdio.h>
#include <stdlib.h>
void bench_mark(void) {
    static uint32_t lists, limit, t0;
    if (!limit) {
        const char *s = getenv("BENCH_LISTS");
        limit = s && atoi(s) > 0 ? (uint32_t)atoi(s) : 600;
        t0 = bench_us();
    }
    if (++lists >= limit) {
        printf("%u lists in %u ms on this computer: %u pictures shown (%u drawn), %u late, %u bytes a picture (most %u), "
               "list %u bytes at most, state %u, core %d, score %u\n",
               (unsigned)lists, (unsigned)((bench_us() - t0) / 1000), (unsigned)bench_pics, (unsigned)bench_drawn,
               (unsigned)bench_late, (unsigned)bench_bytes, (unsigned)bench_bytes_max, (unsigned)bench_len_max,
               (unsigned)bench_state, (int)bench_boss, (unsigned)bench_score);
        exit(0);
    }
}
#else
void __attribute__((noinline)) bench_mark(void) { __asm volatile("" ::: "memory"); }
#endif

#ifndef BENCH_HOST
// the stack's depth: the 16 KB under the stack's top painted at the start (from just under main()'s
// frame down), the deepest touched word found after each list, counted from the top
#define PAINT_WORDS 4096
extern uint32_t __stack_top;
static void __attribute__((noinline)) paint(void) {
    uint32_t *sp;
    __asm volatile("mov %0, sp" : "=r"(sp));
    for (uint32_t *p = &__stack_top - PAINT_WORDS; p < sp - 16; p++) *(volatile uint32_t *)p = 0xA5A5A5A5u;
}
static void stack_check(void) {
    const volatile uint32_t *p = &__stack_top - PAINT_WORDS;
    while (*p == 0xA5A5A5A5u) p++;
    const uint32_t used = (uint32_t)((const uint32_t *)&__stack_top - (const uint32_t *)p) * 4;
    if (used > bench_stack) bench_stack = used;
}
#else
static void paint(void) {}
static void stack_check(void) {}
#endif

int main(void) {
    paint();
    bench_load(bench_data, sizeof bench_data);
    frame_init();
    input_init();
    for (;;) {
        bench_list();
        stack_check();
        bench_mark();
    }
}

#ifndef BENCH_HOST
void __attribute__((naked, noreturn)) _start(void) {
    __asm volatile("ldr sp, =__stack_top\n bl main\n b .");
}
void *_sbrk(int n) { (void)n; return (void *)-1; }
#endif
