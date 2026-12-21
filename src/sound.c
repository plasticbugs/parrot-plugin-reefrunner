// sound.c -- see sound.h. Voice 0: the cannon and the warning. Voice 1: a
// hit, a ring and the pickups. Voice 2: the hum. The noise: booms.
#include <string.h>
#include "sound.h"

enum { RING_LEN = 20 };    // frames: 3 of the low note, then the high one fading out

static int shot_t, boom_t, boom_len, hurt_t, pick_t, ring_t, warn_t, torp_t, first;
static int32_t speed;

void sound_init(void) { shot_t = boom_t = hurt_t = pick_t = ring_t = warn_t = torp_t = 0; boom_len = 1; first = 2; speed = 1365; }

void sound_event(int what) {
    switch (what) {
        case SND_SHOT: shot_t = 6; break;
        case SND_BOOM: if (boom_t < 12) { boom_t = boom_len = 18; } break;
        case SND_BIGBOOM: boom_t = boom_len = 40; break;
        case SND_HURT: hurt_t = 14; break;
        case SND_PICK: pick_t = 15; break;
        case SND_RING: ring_t = RING_LEN; break;
        case SND_WARN: warn_t = 150; break;
        case SND_TORP: torp_t = 10; break;
    }
}

void sound_speed(int32_t q12) { speed = q12 < 0 ? 0 : q12 > 4096 ? 4096 : q12; }

static int period(int hz) { int n = 3579545 / (32 * (hz < 1 ? 1 : hz)); return n > 1023 ? 1023 : n < 1 ? 1 : n; }
static void voice(uint8_t *p, int ch, int hz, int att) {
    const int n = period(hz);
    p[0] = (uint8_t)(0x80 | ch << 5 | (n & 15));
    p[1] = (uint8_t)(n >> 4);
    p[2] = (uint8_t)(0x90 | ch << 5 | (att > 15 ? 15 : att < 0 ? 0 : att));
}

int sound_frame(uint8_t psg[SOUND_BYTES]) {
    // voice 0: the cannon (a quick fall in pitch), or the warning's two notes
    if (warn_t) { voice(psg, 0, (warn_t / 15) & 1 ? 880 : 660, 5); warn_t--; }
    else if (shot_t) { voice(psg, 0, 600 + shot_t * 120, 5 + (6 - shot_t)); shot_t--; }
    else if (torp_t) { voice(psg, 0, 300 + torp_t * 40, 7); torp_t--; }
    else voice(psg, 0, 440, 15);
    // voice 1: a hit (a low buzz), a ring (a chime) or a pickup (three notes up)
    if (hurt_t) { voice(psg + 3, 1, hurt_t & 2 ? 150 : 170, 3); hurt_t--; }
    else if (ring_t) {
        // a ring: a short high chime, a note and then the fifth above it, ringing out
        if (ring_t > RING_LEN - 3) voice(psg + 3, 1, 1175, 4);
        else voice(psg + 3, 1, 1760, 3 + (RING_LEN - 3 - ring_t) * 12 / (RING_LEN - 3));
        ring_t--;
    }
    else if (pick_t) {
        static const int up[3] = {1047, 1319, 1568};
        const int i = (15 - pick_t) / 5;                    // 0, 1, 2 as pick_t runs down from 15
        voice(psg + 3, 1, up[i < 0 ? 0 : i > 2 ? 2 : i], 6);
        pick_t--;
    }
    else voice(psg + 3, 1, 440, 15);
    // voice 2: the hum, higher with the speed
    voice(psg + 6, 2, 112 + (int)(speed * 60 / 4096), 12);
    // the noise: a boom fading out
    int att = 15;
    if (boom_t) { att = 2 + (boom_len - boom_t) * 13 / boom_len; boom_t--; }
    psg[9] = (uint8_t)(0xF0 | att);
    if (first) { psg[10] = 0xE6; first--; return SOUND_BYTES; }    // white noise, a low rumble (sent twice: a misread byte)
    return SOUND_BYTES - 1;
}
