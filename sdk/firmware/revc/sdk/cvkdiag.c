// cvkdiag.c -- cvkdiag.h on the cart: the fault handler, panic(), the
// sampler that sees a hang, and the watchdog. Each stops the plugin the
// same way: on core 0's own stack again from its top (the old one may be
// what failed), with its limit (MSPLIM) lifted and interrupts off, into
// cvk_stop() (cvkernel.c), which puts the screen up and waits for the way
// back. cvdiag.c is the frame kernel's.
#include "cvkdiag.h"

#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/structs/scb.h"
#include "hardware/structs/systick.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"

#include "../sdplayer/htrace.h"

#define TICK_HZ 20
#define CFSR  (*(volatile uint32_t *)0xE000ED28u)
#define MMFAR (*(volatile uint32_t *)0xE000ED34u)
#define BFAR  (*(volatile uint32_t *)0xE000ED38u)
#define CFSR_MMARVALID 0x00000080u
#define CFSR_BFARVALID 0x00008000u
#define CFSR_STKOF     0x00100000u

enum { MK_FAULT = 43, MK_SP = 44 };        // cvdiag.c's marks, in the trace the menu prints

static cvkd_stop_t why;                    // (not on a stack: the stop starts a new one)
static volatile bool started, stopping;

// where it was, in the plugin's boot phase of the handoff trace
static void __not_in_flash_func(marks)(void) {
    const uint32_t t = timer_hw->timerawl;
    ht_phase_t *ph = &HTR->ph[HT_Y_BOOT];
    if (ph->nmk > HT_MK - 5) ph->nmk = HT_MK - 5;   // room for these
    ht_mark(HT_Y_BOOT, t, MK_FAULT, why.pc);
    ht_mark(HT_Y_BOOT, t, MK_FAULT, why.lr);
    ht_mark(HT_Y_BOOT, t, MK_FAULT, why.cfsr);
    ht_mark(HT_Y_BOOT, t, MK_FAULT, why.addr);
    ht_mark(HT_Y_BOOT, t, MK_SP, why.sp);
}

// every stop ends here, on the new stack. A fault in the stop itself (its
// note is in the return block by then): straight back to the menu.
void __attribute__((noreturn, used)) __not_in_flash_func(cvkd_stop_now)(void) {
    if (stopping) {
        watchdog_reboot(0, 0, 1);
        for (;;) tight_loop_contents();
    }
    stopping = true;
    marks();
    cvk_stop(&why);
}

// cvkd_stop_now() on core 0's stack from its top, the limit lifted, interrupts off
static void __attribute__((naked, noreturn)) __not_in_flash_func(restack)(void) {
    __asm volatile("cpsid i\n\t"
                   "movs r0, #0\n\t"
                   "msr msplim, r0\n\t"
                   "ldr r0, =__StackTop\n\t"
                   "mov sp, r0\n\t"
                   "ldr r0, =cvkd_stop_now\n\t"
                   "bx r0\n\t"
                   ".ltorg\n");
}

// ---- a fault ---------------------------------------------------------------------------
// The exception's frame (r0-r3, r12, lr, pc, xpsr; EXC_RETURN bit 2: the
// process stack) is read before the stack is started again, and only if
// it is in SRAM. A stack overflow's frame isn't stacked (SP is left at the
// limit): its PC and LR are whatever was there.
void __attribute__((used)) __not_in_flash_func(cvkd_fault)(uint32_t sp, uint32_t pc, uint32_t lr) {
    if (!stopping) {
        const uint32_t cfsr = CFSR;
        why.why = cfsr & CFSR_STKOF ? CVKD_STACK : CVKD_FAULT;
        why.pc = pc;
        why.lr = lr;
        why.cfsr = cfsr;
        why.addr = cfsr & CFSR_BFARVALID ? BFAR : cfsr & CFSR_MMARVALID ? MMFAR : 0;
        why.sp = sp;
        why.msg = NULL;
    }
    cvkd_stop_now();
}

static void __attribute__((naked, noreturn)) __not_in_flash_func(fault_stub)(void) {
    __asm volatile("movs r0, #0\n\t"
                   "msr msplim, r0\n\t"         // a stack overflow's fault runs at the limit
                   "tst lr, #4\n\t"
                   "ite eq\n\t"
                   "mrseq r0, msp\n\t"
                   "mrsne r0, psp\n\t"
                   "movs r1, #0\n\t"            // pc and lr, 0 unless the frame is in SRAM
                   "movs r2, #0\n\t"
                   "ldr r3, =0x20000000\n\t"
                   "cmp r0, r3\n\t"
                   "blo 1f\n\t"
                   "ldr r3, =0x20081fe0\n\t"    // (SRAM's end less a frame)
                   "cmp r0, r3\n\t"
                   "bhi 1f\n\t"
                   "ldr r1, [r0, #24]\n\t"
                   "ldr r2, [r0, #20]\n\t"
                   "1:\n\t"
                   "ldr r3, =__StackTop\n\t"
                   "mov sp, r3\n\t"
                   "ldr r3, =cvkd_fault\n\t"
                   "bx r3\n\t"
                   ".ltorg\n");
}

// ---- panic() (cvplugin.cmake: PICO_PANIC_FUNCTION=cvkd_panic) ---------------------------
// The pico-sdk's panic() pushes its caller's return address and calls this:
// out of memory, a hard assert, TinyUSB's host.
void __attribute__((used)) __not_in_flash_func(cvkd_panic_c)(const char *fmt, uint32_t caller, uint32_t sp) {
    if (!started) for (;;) __breakpoint();   // before cvk_start(): as without cvkdiag
    if (!stopping) {
        why.why = CVKD_PANIC;
        why.pc = caller;
        why.lr = (uint32_t)fmt;              // (its message's address, for the marks)
        why.cfsr = why.addr = 0;
        why.sp = sp;
        why.msg = fmt;
    }
    cvkd_stop_now();
}

void __attribute__((naked, noreturn)) __not_in_flash_func(cvkd_panic)(__unused const char *fmt, ...) {
    __asm volatile("ldr r1, [sp]\n\t"          // panic()'s caller
                   "mov r2, sp\n\t"
                   "cpsid i\n\t"
                   "movs r3, #0\n\t"
                   "msr msplim, r3\n\t"
                   "ldr r3, =__StackTop\n\t"
                   "mov sp, r3\n\t"
                   "ldr r3, =cvkd_panic_c\n\t"
                   "bx r3\n\t"
                   ".ltorg\n");
}

// ---- a hang: the sampler -----------------------------------------------------------------
// 20 times a second, at the highest priority: once the watchdog has less
// than CVKD_WARN_MS left (cvk_task() feeds it), stop where core 0 is. Not
// on the way back, whose exit function has the watchdog to itself.
void __attribute__((used)) __not_in_flash_func(cvkd_tick)(const uint32_t *frame) {
    const uint32_t c = watchdog_hw->ctrl;
    if (stopping || cvk_leaving() || !(c & WATCHDOG_CTRL_ENABLE_BITS) ||
        (c & WATCHDOG_CTRL_TIME_BITS) >= CVKD_WARN_MS * 1000u)     // (TIME counts us on the RP2350)
        return;
    why.why = CVKD_HUNG;
    why.pc = frame[6];
    why.lr = frame[5];
    why.cfsr = why.addr = 0;
    why.sp = (uint32_t)frame;
    why.msg = NULL;
    restack();
}

static void __attribute__((naked)) __not_in_flash_func(tick_stub)(void) {
    __asm volatile("tst lr, #4\n\t"
                   "ite eq\n\t"
                   "mrseq r0, msp\n\t"
                   "mrsne r0, psp\n\t"
                   "ldr r1, =cvkd_tick\n\t"
                   "bx r1\n\t"
                   ".ltorg\n");
}

// ---- the start ---------------------------------------------------------------------------
// The handlers go straight into the vector table (in RAM), in place of the
// pico-sdk's or the plugin's own (Lua's isr_hardfault, say).
void cvkd_start(void) {
    if (started) return;
    started = true;
    void (**vt)(void) = (void (**)(void))scb_hw->vtor;
    const uint32_t save = save_and_disable_interrupts();
    vt[3] = fault_stub;                        // HardFault
    vt[15] = tick_stub;                        // SysTick
    scb_hw->shpr[2] &= ~(0xFFu << 24);         // SysTick at the highest priority (SHPR3: the PPB has no atomic aliases)
    __dsb();
    __isb();
    restore_interrupts(save);
    systick_hw->csr = 0;
    systick_hw->rvr = clock_get_hz(clk_sys) / TICK_HZ - 1;
    systick_hw->cvr = 0;
    systick_hw->csr = 7;                       // the processor's clock, the interrupt, on
    watchdog_enable(CVK_WATCHDOG_MS, true);
}
