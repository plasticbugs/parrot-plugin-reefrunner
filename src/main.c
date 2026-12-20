// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// Reef Runner -- skim a hover-skiff over a coral sea and stop the
// mechanical swarm. A flat-shaded 3D game at 30 pictures a second, drawn
// on the cart (lib/poly, lib/fix3d) and shown in Graphics II without
// tearing (lib/g2buf), on the frame kernel.
//
// This file is the cart's part: the kernel, the controllers, the USB pad,
// and handing each list to the console. The game is game.c, the picture
// render.c and models.c, the frame frame.c, the controls input.c, the
// sound sound.c: none of them use the SDK, so the bench and the models run
// the same code.
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"

#include "cvdiag.h"             // a crash or a hang becomes a note on the menu's bottom line
#include "cvframes.h"           // the console: cvf_*
#include "cvinput.h"            // the keypad's lines as keys
#include "cvusb.h"              // the USB port: pads
#include "gbkernel.h"           // made by the build: the frame kernel
#include "handoff.h"            // made by the build: the ROM that parks the console between firmwares

#include "frame.h"
#include "input.h"

static uint8_t list[CVF_LIST_MAX];
static size_t len;

#ifdef REEF_FAULT_TEST
// the fault test (TEST.txt): 9 held 2 s is a fault (an undefined instruction, CFSR 00010000), 7 held 2 s
// a hang (a loop with no cvf_task()). Each should go back to the menu with its note.
#if defined(__arm__)
#define FAULT() __asm volatile("udf #0")
#else
void host_fault(uint32_t cfsr, uint32_t addr);
#define FAULT() host_fault(0x00010000u, 0)
#endif
static void fault_test(int key) {
    static int held_key = -1, held;
    held = key == held_key ? held + 1 : 0;
    held_key = key;
    if (held < 120) return;
    if (key == 9) { cvf_note("fault test: a fault"); FAULT(); }
    if (key == 7) {
        cvf_note("fault test: a hang");
        for (volatile uint32_t spin = 0;; spin++) {}
    }
}
#endif

static void read_controls(input_raw_t *r) {
    uint8_t joy, fire, key;
    cvf_input(&joy, &fire, &key);                           // the console's controller, low = pressed
    r->held = (uint8_t)((~joy & 0x0F) | (fire & 1 ? 0 : CVIN_FIRE_L) | (fire & 2 ? 0 : CVIN_FIRE_R));
    const int sac = cvin_sac_button(key & 15);
    r->key = sac == CVIN_SAC_PURPLE ? 12 : sac == CVIN_SAC_BLUE ? 13 : cvin_decode_key(key & 15);
    gamepad_t p;
    r->pad = cvusb_pad(0, &p);
    r->buttons = r->pad ? p.buttons : 0;
    r->lx = r->pad ? p.lx : 0;
    r->ly = r->pad ? p.ly : 0;
}

int main(void) {
    static const cvf_config_t cfg = {gbkernel_bin, GBKERNEL_BIN_LEN, handoff_bin, HANDOFF_BIN_LEN};
    cvf_start(&cfg);            // first: the console is parked, waiting
    cvd_start();
    cvf_note("Reef Runner");
    cvusb_start();              // after the kernel's start: a host, for a pad on the hub
    frame_init();
    input_init();
    bool pending = false;       // a list is made and not taken yet
    uint32_t seen = 0, best_noted = 0;
    for (;;) {
        cvf_task(time_us_32()); // every pass: power, RESET and the way back to the menu
        cvusb_task();
        // never drop a list: g2buf counts on every one. Offer it until it's taken
        if (pending && cvf_publish(list, len)) pending = false;
        if (pending || cvf_frames() == seen) continue;
        seen = cvf_frames();    // a TV frame has started: make the list for the next
        input_raw_t raw;
        read_controls(&raw);
#ifdef REEF_FAULT_TEST
        fault_test(raw.key);
#endif
        game_in_t in;
        input_map(&raw, &in);
        len = frame_list(&in, list);
        pending = true;
        if (game_info.best > best_noted && game_info.state != GS_PLAY) {
            static char note[33];
            snprintf(note, sizeof note, "Reef Runner: best %u", (unsigned)game_info.best);
            cvf_note(note);
            best_noted = game_info.best;
        }
    }
}
