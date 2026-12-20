// frame.h -- one TV frame of Reef Runner: the game's step, a picture every
// other frame (lib/poly into a canvas, lib/g2buf to the console), and the
// frame kernel's list. Plain C, no SDK: main.c publishes the lists, the
// bench (test/bench.c) counts them.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "game.h"

typedef struct {
    uint32_t lists;             // frames made
    uint32_t drawn, shown;      // pictures drawn, and switched onto the TV
    uint32_t late;              // shown more than 2 lists after they were drawn
    uint32_t bytes, bytes_max;  // VRAM bytes the pictures needed (after the first few)
    uint32_t pics_per_s;        // pictures shown in the last 60 lists
    uint32_t last_bytes;
} frame_stats_t;
extern frame_stats_t frame_stats;

void frame_init(void);                                      // after cvf_start(): the frame kernel's VRAM
size_t frame_list(const game_in_t *in, uint8_t *list);      // the next list (CVF_LIST_MAX bytes)
