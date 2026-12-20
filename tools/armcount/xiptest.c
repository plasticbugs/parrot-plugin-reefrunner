// SPDX-License-Identifier: MIT
// tools/armcount/xiptest.c -- the self-test's XIP bench (selftest.sh), built
// with build.sh --xip: the code and a 32 KB table in flash at 0x10000000,
// as an XIP plugin has them. Each list reads the table a word every 8 bytes,
// twice the 16 KB cache, so each read is a line the cache doesn't have:
// armcount.py counts 4,096 flash lines a list for the table. The loop that
// reads it is in SRAM (.time_critical), so its own code costs no line; the
// rest of the code is a few lines, read once and then kept.
#include <stdint.h>

#include "benchclock.h"

#define N 8192
static const uint32_t table[N] = {[0] = 1, [N - 1] = 2};   // (in .rodata: flash)
volatile uint32_t xip_sum;
volatile uint32_t xip_lists;                                 // (selftest.sh reads it with --print)

void __attribute__((noinline)) bench_mark(void) { __asm volatile("" ::: "memory"); }

static uint32_t __attribute__((noinline, section(".time_critical.xiptest"))) sum_table(const volatile uint32_t *t) {
    uint32_t s = 0;
    for (uint32_t i = 0; i < N; i += 2) s += t[i];
    return s;
}

int main(void) {
    for (uint32_t list = 0;; list++) {
        xip_sum = sum_table(table);
        xip_lists = list + 1;
        bench_mark();
    }
}

extern uint32_t __stack_top;
void __attribute__((naked, noreturn)) _start(void) { __asm volatile("ldr sp, =__stack_top\n bl main\n b ."); }
void *_sbrk(int n) {
    (void)n;
    return (void *)-1;
}
