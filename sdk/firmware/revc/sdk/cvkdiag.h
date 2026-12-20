// cvkdiag.h -- a fault handler and a watchdog for a screen-kernel plugin
// (cvkernel.h). Opt in with parrotcart_screen(target FAULTS), or
// cvkdiag_use(target) after cvkernel_use() (cvplugin.cmake). The plugin's
// code doesn't change: cvk_start() starts it, and cvk_task() feeds the
// watchdog. Without it, a fault stops core 0 where it is, the picture
// freezes and RESET does nothing.
//
//   a fault    a bad pointer, a stack past its limit, an undefined
//              instruction, or panic() (out of memory, a hard assert,
//              TinyUSB's host). Core 0 stops the plugin, silences the
//              sound and sends the console one last screen: PLUGIN
//              STOPPED, what stopped it, its PC, LR and CFSR (and the
//              address a bus or memory fault was at), and PRESS RESET FOR
//              THE MENU. Then it does what cvk_task() does, and no more:
//              RESET, the console going off or the controllers' way back
//              takes it to the menu, whose bottom line says "fault pc...
//              cfsr...", "stack sp... pc..." or "panic <message> <caller>",
//              as cvdiag.h's do for the frame kernel.
//   a hang     the watchdog not fed (cvk_task(), watchdog_update()) for
//              CVK_WATCHDOG_MS less CVKD_WARN_MS (7 s): a sampler that
//              looks at core 0 20 times a second stops it the same way,
//              with the note "hung pc... lr...", where core 0 was. With interrupts off, or stuck in an
//              interrupt of the highest priority, the sampler can't run:
//              the watchdog then reboots into the menu at CVK_WATCHDOG_MS
//              (8 s), with no screen and no note.
//
// The note goes into the return block (cvlaunch.h) as the stop starts, so
// it survives a reboot by the watchdog. The exit function (cvk_on_exit)
// doesn't run after a stop: the plugin's state may be what broke.
//
// CVK_WATCHDOG_MS: the card's start (up to 1.5 s) and a long swzip_read()
// fit in it with room to spare, and it is past CVK_EXIT_MS. A plugin with a
// longer step calls watchdog_update() during it (don't set the watchdog:
// the sampler reads its time), or builds with a longer CVK_WATCHDOG_MS
// (target_compile_definitions; 16000 at most, the chip's limit; the
// models on a computer keep 8000).
//
// The screen and the note are made here without the pico-sdk
// (cvkdiag_list.c), so the models on a computer (test/host, sim/) show the
// same screen.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CVK_WATCHDOG_MS
#define CVK_WATCHDOG_MS 8000
#endif
#define CVKD_WARN_MS 1000                  // a hang: stopped this long before the watchdog's reboot
#define CVKD_WAIT_MS 500                   // the stop's screen: the console's list waited for at most this long
#define CVKD_LIST_MAX 4096                 // the screen's list (mailbox.h's LIST_SIZE)

enum { CVKD_FAULT, CVKD_STACK, CVKD_PANIC, CVKD_HUNG };

typedef struct {
    int why;                               // CVKD_*
    uint32_t pc, lr;                       // where: a fault's or a hang's; for a panic, pc is its caller
    uint32_t cfsr, addr;                   // a fault's CFSR, and the address (BFAR, MMFAR) when CFSR has one
    uint32_t sp;                           // the stack pointer at the fault
    const char *msg;                       // a panic's message (panic()'s format), or NULL
} cvkd_stop_t;

// the note for the menu's bottom line (at most 30 characters, cvdiag.h's)
void cvkd_note(char note[33], const cvkd_stop_t *s);

// the stop's screen as one list (mailbox.h, vdp.h), whatever the console's
// VRAM holds: every byte put(ctx, i, byte), i from 0. Returns its length,
// at most CVKD_LIST_MAX, the end mark included. No allocation, no printf.
size_t cvkd_list(const cvkd_stop_t *s, void (*put)(void *ctx, size_t i, uint8_t b), void *ctx);
size_t cvkd_list_buf(const cvkd_stop_t *s, uint8_t list[CVKD_LIST_MAX]);

// its lines, for the tests: up to CVKD_LINES of text at a tile's row and
// column (0-23, 0-31), at a scale, in a colour (vdp.h's C_*)
#define CVKD_LINES 10
typedef struct {
    uint8_t row, col, scale, colour;
    char text[29];
} cvkd_line_t;
int cvkd_lines(const cvkd_stop_t *s, cvkd_line_t out[CVKD_LINES]);

// the cart's side (cvkdiag.c), with CVK_DIAG: cvk_start() calls
// cvkd_start(), which puts in the handlers and starts the watchdog; a
// handler calls cvk_stop() (cvkernel.c), which doesn't return
#if defined(__GNUC__) || defined(__clang__)
#define CVKD_NORETURN __attribute__((noreturn))
#else
#define CVKD_NORETURN
#endif
void cvkd_start(void);
CVKD_NORETURN void cvk_stop(const cvkd_stop_t *s);
bool cvk_leaving(void);                    // the way back has begun (the exit function may be running)

#ifdef __cplusplus
}
#endif
