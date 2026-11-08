#include "ui/rotate.h"

#include "bsp/esp32_s3_touch_amoled_1_75.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "soc/soc_caps.h"
#include "src/display/lv_display_private.h"

static const char *TAG = "rotate";

static lv_display_flush_cb_t s_panel_flush;
static uint8_t *s_buf; // one rotated block; LVGL waits for flush_ready before the next flush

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
    lv_draw_sw_rotate(px_map, s_buf, w, h, src_stride, dst_stride, rotation, cf);
    s_panel_flush(disp, &panel_area, s_buf);
}

void ui_rotate_display(lv_display_t *disp, int quarter_turns)
{
    if (!disp || quarter_turns <= 0 || quarter_turns > 3) {
        return;
    }
    size_t size = (size_t)BSP_LCD_H_RES * BSP_LCD_V_RES * (BSP_LCD_BITS_PER_PIXEL / 8);
    // Same kind of memory the adapter draws from: PSRAM the panel's SPI DMA can read, cache-line aligned.
    uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
#if SOC_PSRAM_DMA_CAPABLE
    caps |= MALLOC_CAP_DMA;
#endif
    s_buf = heap_caps_aligned_alloc(64, size, caps);
    if (!s_buf) {
        ESP_LOGE(TAG, "no memory for the rotation buffer; screen stays unrotated");
        return;
    }
    static const lv_display_rotation_t turns[] = {
        LV_DISPLAY_ROTATION_0, LV_DISPLAY_ROTATION_90, LV_DISPLAY_ROTATION_180, LV_DISPLAY_ROTATION_270};
    bsp_display_lock((uint32_t)-1);
    s_panel_flush = disp->flush_cb;
    lv_display_set_flush_cb(disp, rotated_flush);
    lv_display_set_rotation(disp, turns[quarter_turns]);
    bsp_display_unlock();
    ESP_LOGI(TAG, "UI turned %d degrees", quarter_turns * 90);
}
