#include "ui/rotate.h"

#include <string.h>

#include "bsp/esp32_s3_touch_amoled_1_75.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "src/display/lv_display_private.h"

static const char *TAG = "rotate";

static const lv_display_rotation_t TURNS[] = {
    LV_DISPLAY_ROTATION_0, LV_DISPLAY_ROTATION_90, LV_DISPLAY_ROTATION_180, LV_DISPLAY_ROTATION_270};

#define APPLY_PERIOD_MS 50 // how soon a requested rotation is picked up by the LVGL task

static lv_display_t *s_disp;
static lv_display_flush_cb_t s_panel_flush;
static uint8_t *s_buf; // one block on its way to the panel; LVGL waits for flush_ready before the next flush
static size_t s_buf_size;
static volatile int s_quarter; // what the screen shows; written only by the LVGL task
static volatile int s_requested; // what the cube asked for; written by any task, read by the LVGL task
// The rotation every block of the current refresh is turned with. Taken once per refresh
// (LV_EVENT_REFR_START), so a frame can never mix two rotations, whatever changes mid-frame.
static lv_display_rotation_t s_frame_rotation;
static volatile uint32_t s_flushes;

// lv_display_rotate_area() reads the display's current rotation; this one takes the frame's.
static void rotate_area(lv_display_rotation_t rotation, lv_area_t *area)
{
    int32_t w = lv_area_get_width(area);
    int32_t h = lv_area_get_height(area);
    switch (rotation) {
    case LV_DISPLAY_ROTATION_90:
        area->y2 = BSP_LCD_V_RES - area->x1 - 1;
        area->x1 = area->y1;
        area->x2 = area->x1 + h - 1;
        area->y1 = area->y2 - w + 1;
        break;
    case LV_DISPLAY_ROTATION_180:
        area->y2 = BSP_LCD_V_RES - area->y1 - 1;
        area->y1 = area->y2 - h + 1;
        area->x2 = BSP_LCD_H_RES - area->x1 - 1;
        area->x1 = area->x2 - w + 1;
        break;
    case LV_DISPLAY_ROTATION_270:
        area->x1 = BSP_LCD_H_RES - area->y2 - 1;
        area->y2 = area->x2;
        area->x2 = area->x1 + h - 1;
        area->y1 = area->y2 - w + 1;
        break;
    default:
        break;
    }
}

static void rotated_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    s_flushes++;
    lv_display_rotation_t rotation = s_frame_rotation;
    lv_color_format_t cf = lv_display_get_color_format(disp);
    int32_t w = lv_area_get_width(area);
    int32_t h = lv_area_get_height(area);

    lv_area_t panel_area = *area;
    rotate_area(rotation, &panel_area);
    uint32_t src_stride = lv_draw_buf_width_to_stride(w, cf);
    uint32_t dst_stride = lv_draw_buf_width_to_stride(lv_area_get_width(&panel_area), cf);
    if (dst_stride * (size_t)lv_area_get_height(&panel_area) > s_buf_size) {
        ESP_LOGE(TAG, "block of %ldx%ld does not fit the flush buffer", (long)w, (long)h);
        lv_display_flush_ready(disp);
        return;
    }
    if (rotation == LV_DISPLAY_ROTATION_0) {
        memcpy(s_buf, px_map, src_stride * (size_t)h);
    } else {
        lv_draw_sw_rotate(px_map, s_buf, w, h, src_stride, dst_stride, rotation, cf);
    }
    // The adapter's flush packs rows using the stride of LVGL's active draw buffer, not of the block it
    // is given. A rotated block has a different width, so tell it the rotated stride for this call
    // (the packing runs synchronously inside the call), then put LVGL's value back.
    uint32_t lvgl_stride = disp->buf_act->header.stride;
    disp->buf_act->header.stride = dst_stride;
    s_panel_flush(disp, &panel_area, s_buf);
    disp->buf_act->header.stride = lvgl_stride;
}

static void on_refr_start(lv_event_t *e)
{
    (void)e;
    s_frame_rotation = lv_display_get_rotation(s_disp);
}

// Runs as an LVGL timer, i.e. in the LVGL task between two refreshes: the only place where
// the display's rotation may change.
static void apply_requested(lv_timer_t *t)
{
    (void)t;
    int want = s_requested;
    if (want == s_quarter) {
        return;
    }
    // lv_display_set_rotation() -> update_resolution() drops pending invalid areas, invalidates the
    // whole display and marks every layout dirty; the next refresh redraws everything rotated.
    lv_display_set_rotation(s_disp, TURNS[want]);
    lv_obj_invalidate(lv_display_get_screen_active(s_disp)); // belt and braces on a square panel
    s_quarter = want;
    ESP_LOGI(TAG, "UI turned %d degrees", want * 90);
}

void ui_rotate_display(lv_display_t *disp, int quarter_turns)
{
    if (!disp || quarter_turns < 0 || quarter_turns > 3) {
        return;
    }
    // Internal DMA memory, taken once at boot and before Wi-Fi. A block in PSRAM makes the SPI driver
    // allocate a contiguous internal DMA copy for every transfer, and that fails (ESP_ERR_NO_MEM, frame
    // lost) while TLS and Wi-Fi are using the internal heap. A block is at most one LVGL draw buffer.
    s_buf_size = disp->buf_1->data_size;
    s_buf = heap_caps_malloc(s_buf_size, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (s_buf) {
        size_t left = heap_caps_get_largest_free_block(MALLOC_CAP_DMA);
        ESP_LOGI(TAG, "flush buffer: %u DMA bytes, largest free %u", (unsigned)s_buf_size, (unsigned)left);
    } else {
        ESP_LOGW(TAG, "no DMA memory for the flush buffer; using PSRAM, frames may be lost");
        s_buf = heap_caps_aligned_alloc(64, s_buf_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!s_buf) {
        ESP_LOGE(TAG, "no memory for the flush buffer; screen stays unrotated");
        return;
    }
    s_disp = disp;
    s_quarter = s_requested = quarter_turns;
    s_frame_rotation = TURNS[quarter_turns];
    bsp_display_lock((uint32_t)-1);
    s_panel_flush = disp->flush_cb;
    lv_display_set_flush_cb(disp, rotated_flush); // installed for every rotation, so it can change later
    lv_display_add_event_cb(disp, on_refr_start, LV_EVENT_REFR_START, NULL);
    lv_display_set_rotation(disp, TURNS[quarter_turns]);
    lv_timer_create(apply_requested, APPLY_PERIOD_MS, NULL);
    bsp_display_unlock();
    ESP_LOGI(TAG, "UI turned %d degrees", quarter_turns * 90);
}

void ui_set_rotation(int quarter_turns)
{
    if (!s_disp || !s_buf || quarter_turns < 0 || quarter_turns > 3 || quarter_turns == s_requested) {
        return;
    }
    s_requested = quarter_turns; // no lock: the LVGL task picks it up within APPLY_PERIOD_MS
    ESP_LOGI(TAG, "UI turning to %d degrees", quarter_turns * 90);
}

int ui_rotation(void)
{
    return s_quarter;
}

int ui_rotation_requested(void)
{
    return s_requested;
}

uint32_t ui_rotate_flush_count(void)
{
    return s_flushes;
}
