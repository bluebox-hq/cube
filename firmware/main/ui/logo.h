#pragma once

#include "lvgl.h"

// The Bluebox mark drawn as four filled facets on a canvas (same geometry as
// docs/design). `height` in px; width follows the mark's aspect ratio.
// `palette` holds the four facet colours (left, bottom, right, top) or NULL for the brand blues.
lv_obj_t *logo_create(lv_obj_t *parent, int height, const uint32_t palette[4]);
int logo_width_for(int height);

extern const uint32_t LOGO_BRAND[4];
extern const uint32_t LOGO_AMBER[4];
extern const uint32_t LOGO_SLEEP[4];
