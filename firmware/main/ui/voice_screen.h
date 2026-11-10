// Talking to the cube (docs/adr/0008): the screens shown while the owner holds the screen and
// speaks, while the cloud answers, while the answer plays, and when something went wrong. They take
// the background, ring and accent of the current context (theme_ctx_t). One at a time; ui.c owns it.
#pragma once

#include "lvgl.h"
#include "ui/theme.h"

typedef enum {
    VOICE_SCREEN_LISTENING, // a disc that swells with the microphone level, ripples, a 15 s arc
    VOICE_SCREEN_THINKING, // a breathing disc with three dots in turn
    VOICE_SCREEN_SPEAKING, // five bars in the disc follow the playback level
    VOICE_SCREEN_ERROR, // "!" in amber or red, a title and a hint
} voice_screen_kind_t;

// A full-size root on `parent`. `title` and `hint` may be NULL. `alert` is the error colour
// (C_AMBER or C_RED); other kinds ignore it.
lv_obj_t *voice_screen(lv_obj_t *parent, const theme_ctx_t *ctx, voice_screen_kind_t kind, const char *title,
    const char *hint, uint32_t alert);
// 0-100, the microphone or playback level; smoothed here. Call every frame or so; cheap.
void voice_screen_level(int level);
// 0-1000 of the listening time used (the arc at the edge). Listening only.
void voice_screen_progress(int permille);
