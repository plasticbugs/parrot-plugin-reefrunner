// test/faults: a screen plugin built with FAULTS (cvkdiag.h), which stops
// itself on a key. Not an example to copy: a plugin for test/run.sh,
// sim/test.sh and the console test plan (docs/testing.md).
//
//   1  a fault: an undefined instruction (CFSR 00010000)
//   2  panic("TEST PANIC")
//   3  a hang: a loop that never calls cvk_task(), so the sampler stops it
//      7 s later ("hung pc...")
//   4  a fault in a timer's callback, an interrupt
//   5  a hang with interrupts off: the sampler can't see it, and the
//      watchdog reboots into the menu 8 s later, with no screen and no note
//      (on the cart; the models have no interrupts to turn off, and take
//      it as 3)
//
// The models on a computer have no faults of their own: there the fault is
// host_fault() (test/host/host.c), with the CFSR the cart would have.
#include <stdio.h>

#include "pico/stdlib.h"

#include "cvkernel.h"
#include "cvscreen.h"
#include "handoff.h"
#include "rom_image.h"
#include "wired.h"

#if defined(__arm__)
#include "hardware/sync.h"
#define FAULT() __asm volatile("udf #0")
#else
void host_fault(uint32_t cfsr, uint32_t addr);
#define FAULT() host_fault(0x00010000u, 0)
#endif

static cvs_t screen;
static uint8_t list[CVS_LIST_MAX];
static wired_t pad;

static int64_t fault_now(alarm_id_t id, void *ctx) {
    (void)id;
    (void)ctx;
    FAULT();
    return 0;
}

static void draw(canvas_t *c, bool all, void *ctx) {
    (void)all;
    (void)ctx;
    cvs_line(c, 16, 16, 224, "FAULT TEST", C_LYELLOW, C_BLACK, 1);
    cvs_line(c, 16, 40, 224, "1: A FAULT", C_WHITE, C_BLACK, 1);
    cvs_line(c, 16, 52, 224, "2: PANIC()", C_WHITE, C_BLACK, 1);
    cvs_line(c, 16, 64, 224, "3: A HANG", C_WHITE, C_BLACK, 1);
    cvs_line(c, 16, 76, 224, "4: A FAULT IN A TIMER", C_WHITE, C_BLACK, 1);
    cvs_line(c, 16, 88, 224, "5: A HANG, INTERRUPTS OFF", C_WHITE, C_BLACK, 1);
}

int main(void) {
    static const cvk_config_t cfg = {rom_image, addr_line, data_bit, handoff_bin, HANDOFF_BIN_LEN};
    cvk_start(&cfg);
    cvs_init(&screen);
    wired_init(&pad);
    cvk_note("no fault");
    uint32_t t_step = 0;
    for (;;) {
        const uint32_t t = time_us_32();
        cvk_task(t);
        int kind;
        uint8_t bits;
        while (cvk_report(t, &kind, &bits)) {
            if (kind == REPORT_KIND_HELLO || kind == REPORT_KIND_ACK) cvs_report(&screen, kind == REPORT_KIND_HELLO, bits & 31, t);
            else wired_report(&pad, kind, bits);
        }
        switch (wired_key(&pad)) {
        case 1: FAULT(); break;
        case 2: panic("TEST PANIC"); break;
        case 5:
#if defined(__arm__)
            (void)save_and_disable_interrupts();
#endif
            // fall through
        case 3: for (;;) busy_wait_us(1000); break;
        case 4: add_alarm_in_ms(10, fault_now, NULL, true); break;
        default: break;
        }
        if (t - t_step < 20000) continue;
        t_step = t;
        const size_t n = cvs_update(&screen, draw, NULL, list, sizeof list, t);
        if (n) cvk_list(list, n, screen.out_full, screen.seq);
    }
}
