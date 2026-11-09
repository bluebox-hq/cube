#include "ui/rotate.h"

#include <string.h>

#include "bsp/esp32_s3_touch_amoled_1_75.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "src/display/lv_display_private.h"

static const char *TAG = "rotate";

static const lv_display_rotation_t TURNS[] = {
    LV_DISPLAY_ROTATION_0, LV_DISPLAY_ROTATION_90, LV_DISPLAY_ROTATION_180, LV_DISPLAY_ROTATION_270};

static lv_display_t *s_disp;
static lv_display_flush_cb_t s_panel_flush;
static uint8_t *s_buf; // one block on its way to the panel; LVGL waits for flush_ready before the next flush
static size_t s_buf_size;
static int s_quarter;

static void rotated_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    lv_display_rotation_t rotation = lv_display_get_rotation(disp);
    lv_color_format_t cf = lv_display_get_color_format(disp);
    int32_t w = lv_area_get_width(area);
    int32_t h = lv_area_get_height(area);

    lv_area_t panel_area = *area;
    lv_display_rotate_area(disp, &panel_area);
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
        ESP_LOGI(TAG, "flush buffer: %u bytes of DMA memory, largest block left %u", (unsigned)s_buf_size,
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
    } else {
        ESP_LOGW(TAG, "no DMA memory for the flush buffer; using PSRAM, frames may be lost");
        s_buf = heap_caps_aligned_alloc(64, s_buf_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!s_buf) {
        ESP_LOGE(TAG, "no memory for the flush buffer; screen stays unrotated");
        return;
    }
    s_disp = disp;
    bsp_display_lock((uint32_t)-1);
    s_panel_flush = disp->flush_cb;
    lv_display_set_flush_cb(disp, rotated_flush); // installed for every rotation, so it can change later
    lv_display_set_rotation(disp, TURNS[quarter_turns]);
    bsp_display_unlock();
    s_quarter = quarter_turns;
    ESP_LOGI(TAG, "UI turned %d degrees", quarter_turns * 90);
}

void ui_set_rotation(int quarter_turns)
{
    if (!s_disp || !s_buf || quarter_turns < 0 || quarter_turns > 3 || quarter_turns == s_quarter) {
        return;
    }
    bsp_display_lock((uint32_t)-1);
    lv_display_set_rotation(s_disp, TURNS[quarter_turns]);
    // Same resolution both ways on a square panel, so LVGL may not redraw on its own.
    lv_obj_invalidate(lv_display_get_screen_active(s_disp));
    lv_obj_invalidate(lv_display_get_layer_top(s_disp));
    lv_obj_invalidate(lv_display_get_layer_sys(s_disp));
    bsp_display_unlock();
    s_quarter = quarter_turns;
    ESP_LOGI(TAG, "UI turned %d degrees", quarter_turns * 90);
}

int ui_rotation(void)
{
    return s_quarter;
}
