// input.h -- the controllers into the game's input: the console's 8-way
// stick with a ramp (a tap steers a little, a hold all the way), a USB
// pad's analog stick as it is, and the keys. Plain C.
//
//   console          USB pad
//   stick            left stick (or the d-pad, with the ramp)    steer
//   left fire        A (south)                                   cannon (hold)
//   right fire       B (east)                                    depth charge
//   3, purple        R, ZR                                       boost
//   1, blue          L, ZL                                       brake
//   5                Y (north)                                   spin: turns shots away
//   #                Start (+)                                   pause
//   0                Select (-)                                  camera roll on/off
//   8                right stick click                           the numbers line
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "game.h"

typedef struct {
    uint8_t held;               // cvinput.h's CVIN_*: the console's stick and fire buttons
    int key;                    // the console's keypad: -1, 0-9, 10 *, 11 #, 12 purple, 13 blue (SAC)
    bool pad;                   // a USB pad is there
    uint32_t buttons;           // its GP_* (gamepad.h)
    int16_t lx, ly;             // its left stick, -2048..2047, y up
} input_raw_t;

void input_init(void);
void input_map(const input_raw_t *r, game_in_t *g);    // once a TV frame
