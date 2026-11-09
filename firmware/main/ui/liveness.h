// Notices a frozen UI (the LVGL task stopped running its timers) and restarts the cube.
#pragma once

#include "lvgl.h"

// Call once after ui_init(). Starts an LVGL timer that proves the LVGL task is alive and a
// small task that checks it once a second without ever taking the display lock. When the
// timer has not advanced for UI_LIVENESS_TIMEOUT_S while that task still runs, the state of
// the UI (screen, rotation, heap, LVGL task state, flush in progress) is written to the log
// and to RTC memory, and the cube restarts. The next boot logs that record, so the web
// panel's Logs tab shows what the screen was doing when it froze.
void ui_liveness_start(lv_display_t *disp);

// Text describing the freeze the previous run ended with, or "" if it ended otherwise.
const char *ui_liveness_last_freeze(void);

#define UI_LIVENESS_TIMEOUT_S 10
