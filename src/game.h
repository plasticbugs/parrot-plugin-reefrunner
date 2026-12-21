// game.h -- Reef Runner: a hover-skiff over a coral sea. The game steps 60
// times a second and draws a picture when asked. Plain C, no SDK: the
// plugin (main.c), the bench (test/bench.c) and the models all run it.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int16_t sx, sy;             // the stick, -4096..4096 each way (Q12), y up
    bool fire, bomb, boost, brake, spin;        // held now
    bool pause, roll, numbers, invert;  // pressed since the last step
} game_in_t;

enum { GS_TITLE, GS_PLAY, GS_DEAD, GS_OVER, GS_CLEAR };

typedef struct {
    int state;
    bool paused, roll_on, numbers, invert_on;  // invert_on: up and down swapped
    uint32_t score, best, frames;   // frames: steps since the run began
    int shield, bombs;
    int boss_hp;                // -1 before the boss
    uint32_t runs, deaths, clears;
} game_info_t;
extern game_info_t game_info;

void game_init(void);                       // the title, from the start
void game_start(void);                      // a run, from the start of the reef
void game_step(const game_in_t *in);        // 1/60 s
void game_draw(uint8_t *canvas, const char *numbers);   // the picture of now; numbers: the top line when shown

#ifndef REEF_BOSS_AT
#define REEF_BOSS_AT 140            // seconds into a run when the dredger comes (a test build sets it sooner)
#endif

#ifdef REEF_AUTOPILOT
// a test pilot (the bench's, and the clip's): steers at the nearest drone or the open core, round the
// stacks, fires all the time, drops a charge into a crowd, spins at a shot. Fills in what a player would press.
void game_autopilot(game_in_t *in);
#endif
