// Boot sound through the board's ES8311 codec and the speaker on the SPK connector.
#pragma once

#include <stdbool.h>

typedef enum { SOUND_OFF = 0, SOUND_LOW = 1, SOUND_MEDIUM = 2 } sound_level_t;

// "Gentle": four soft sine notes rising D5 A5 D6 F#6, 220 ms apart, with one
// quiet echo; about 3.2 s. Synthesised into a PSRAM buffer first, then streamed
// to the codec (no audio files). Plays in its own task and returns at once.
// Does nothing at SOUND_OFF.
void sound_play_boot(sound_level_t level);
// The boot sound plays only after a power-on (USB or battery). Restarts from
// the panel, crashes, watchdogs and brown-outs stay silent.
bool sound_boot_wanted(void);
