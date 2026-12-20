// frame.c -- see frame.h. The loop of lib/g2buf's README and the kit's
// 3d-games reference: a picture drawn when the last one is on its way out
// and the next is due, held so each is shown two lists after it was drawn,
// for a steady 30 a second.
#include <stdio.h>
#include <string.h>
#include "frame.h"
#include "g2buf/g2buf.h"
#include "poly/poly.h"
#include "sound.h"

frame_stats_t frame_stats;
static g2buf_t g2;
static uint8_t canvas[2][POLY_W * POLY_H];
static int cur;
static bool have_prev;
static uint32_t frame, next_pic, drawn_at, window_start, window_shown;

void frame_init(void) {
    memset(&frame_stats, 0, sizeof frame_stats);
    g2buf_init(&g2);
    // the HUD's row first, then the near rows, the sky's last: what runs short of tiles is the far part
    uint8_t rows[24];
    for (int i = 0; i < 24; i++) rows[i] = (uint8_t)(23 - i);
    g2buf_order(&g2, rows);
    cur = 0;
    have_prev = false;
    frame = next_pic = drawn_at = window_start = window_shown = 0;
    game_init();
    sound_init();
}

static void shown(void) {
    frame_stats.shown++;
    window_shown++;
    if (frame - drawn_at > 2) frame_stats.late++;
    frame_stats.last_bytes = g2.last.bytes;
    if (frame_stats.shown > 3) {
        frame_stats.bytes += g2.last.bytes;
        if (g2.last.bytes > frame_stats.bytes_max) frame_stats.bytes_max = g2.last.bytes;
    }
}

size_t frame_list(const game_in_t *in, uint8_t *list) {
    frame++;
    frame_stats.lists++;
    if (frame - window_start >= 60) { frame_stats.pics_per_s = window_shown; window_shown = 0; window_start = frame; }
#ifdef REEF_AUTOPILOT
    game_in_t pilot;
    game_autopilot(&pilot);
    pilot.roll = in->roll; pilot.numbers = in->numbers; pilot.pause = in->pause;
    in = &pilot;
#endif
    game_step(in);
    size_t n = 0;
    uint32_t cost = G2_START_T;
    g2.hold = (int32_t)(frame - drawn_at) < 2;
    if (g2.state == G2_FLIP && g2buf_vblank(&g2, list, &n, &cost, G2_BLANK_LIMIT - G2_END_T)) shown();
    if (g2buf_idle(&g2) && (int32_t)(frame - next_pic) >= 0) {
        char numbers[32];
        snprintf(numbers, sizeof numbers, "PICS %u LATE %u B %u", (unsigned)frame_stats.pics_per_s,
                 (unsigned)frame_stats.late, (unsigned)frame_stats.last_bytes);
        game_draw(canvas[cur], numbers);
        g2buf_picture(&g2, canvas[cur], have_prev ? canvas[cur ^ 1] : NULL);
        have_prev = true;
        cur ^= 1;
        next_pic = frame + 2;
        drawn_at = frame;
        g2.hold = true;
        frame_stats.drawn++;
    }
    if (g2buf_vblank(&g2, list, &n, &cost, G2_BLANK_LIMIT - G2_END_T)) shown();
    list[n++] = 0;
    cost += G2_END_T;
    uint8_t psg[SOUND_BYTES];
    const int k = sound_frame(psg);
    list[n++] = 2;
    list[n++] = (uint8_t)k;
    memcpy(list + n, psg, (size_t)k);
    n += (size_t)k;
    cost += G2_PSG_T(k);
    g2buf_active(&g2, list, &n, &cost, G2_LIST_LIMIT - G2_END_T);
    list[n++] = 0;
    return n;
}
