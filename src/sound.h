// sound.h -- Reef Runner's sound effects on the console's SN76489: the
// cannon, booms, a hit, pickups, the warning and a low hum. Plain C: the
// game calls sound_event(), frame.c puts sound_frame()'s bytes in each list.
#pragma once
#include <stdint.h>

#define SOUND_BYTES 11          // the whole chip every list, and the noise's kind on the first
enum { SND_SHOT, SND_BOOM, SND_BIGBOOM, SND_HURT, SND_PICK, SND_WARN, SND_TORP, SND_RING };
void sound_init(void);
void sound_event(int what);
void sound_speed(int32_t q12);  // the skiff's speed, 0 (slow) .. 4096 (boosting): the hum's pitch
int sound_frame(uint8_t psg[SOUND_BYTES]);   // this list's bytes; returns how many
