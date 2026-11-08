// Turns the whole UI to match how the board sits in the enclosure.
#pragma once

#include "lvgl.h"

// quarter_turns 0-3. LVGL lays the screens out rotated and maps touch to match;
// a wrapper around the display's flush callback turns each rendered block before
// it goes to the panel (the BSP's adapter does not rotate QSPI panels itself).
// Call once, after bsp_display_start() and before ui_init().
void ui_rotate_display(lv_display_t *disp, int quarter_turns);
// Changes the rotation while running (auto-rotation, the web panel); redraws everything.
void ui_set_rotation(int quarter_turns);
int ui_rotation(void);
