// Turns the whole UI to match how the board sits in the enclosure.
#pragma once

#include <stdint.h>

#include "lvgl.h"

// quarter_turns 0-3. LVGL lays the screens out rotated and maps touch to match;
// a wrapper around the display's flush callback turns each rendered block before
// it goes to the panel (the BSP's adapter does not rotate QSPI panels itself).
// Call once, after bsp_display_start() and before ui_init().
void ui_rotate_display(lv_display_t *disp, int quarter_turns);
// Asks for another rotation while running (auto-rotation, the web panel). Never blocks and
// takes no lock: the LVGL task applies it between two frames and redraws everything.
void ui_set_rotation(int quarter_turns);
// What the screen shows now, and what was asked for last (equal once applied).
int ui_rotation(void);
int ui_rotation_requested(void);
// Blocks sent to the panel since boot; the UI liveness check reads it.
uint32_t ui_rotate_flush_count(void);
