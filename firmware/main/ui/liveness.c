#include "ui/liveness.h"

#include <stdio.h>
#include <string.h>

#include "bsp/esp32_s3_touch_amoled_1_75.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "src/display/lv_display_private.h"

#include "ui/rotate.h"
#include "ui/ui.h"

static const char *TAG = "liveness";

#define PULSE_MS 500 // the LVGL timer that proves the LVGL task runs
#define CHECK_MS 1000
#define RECORD_MAGIC 0x55494652u // "UIFR"

// What the UI was doing when it froze. Kept in RTC memory: it survives esp_restart(), so the
// next boot can put it into the log ring the web panel reads (the ring itself does not survive).
typedef struct {
    uint32_t magic;
    uint32_t uptime_s;
    uint32_t pulses, flushes;
    int32_t rotation, requested;
    int32_t lvgl_state; // eTaskState of the LVGL task, -1 when unknown
    int32_t flushing, rendering; // lv_display_t: a block is on its way to the panel / a refresh is running
    uint32_t heap_free, heap_largest_dma, psram_free;
    uint32_t lvgl_stack_free; // high-water mark of the LVGL task's stack
    char screen[24];
} freeze_record_t;

static RTC_NOINIT_ATTR freeze_record_t s_record;
static char s_last[256];

static lv_display_t *s_disp;
static volatile uint32_t s_pulses;
static TaskHandle_t s_lvgl_task;

static void pulse(lv_timer_t *t)
{
    (void)t;
    s_pulses++;
    s_lvgl_task = xTaskGetCurrentTaskHandle(); // whichever task runs lv_timer_handler()
}

static const char *task_state_name(int32_t state)
{
    switch (state) {
    case eRunning:
        return "running";
    case eReady:
        return "ready";
    case eBlocked:
        return "blocked";
    case eSuspended:
        return "suspended";
    case eDeleted:
        return "deleted";
    default:
        return "unknown";
    }
}

static void describe(const freeze_record_t *r, char *out, size_t cap)
{
    snprintf(out, cap,
        "UI froze after %lu s on screen \"%s\": rotation %ld (requested %ld), LVGL task %s, "
        "flush in progress %ld, refresh in progress %ld, pulses %lu, flushes %lu, heap %lu "
        "(largest DMA block %lu), psram %lu, LVGL stack free %lu",
        (unsigned long)r->uptime_s, r->screen, (long)r->rotation, (long)r->requested,
        task_state_name(r->lvgl_state), (long)r->flushing, (long)r->rendering, (unsigned long)r->pulses,
        (unsigned long)r->flushes, (unsigned long)r->heap_free, (unsigned long)r->heap_largest_dma,
        (unsigned long)r->psram_free, (unsigned long)r->lvgl_stack_free);
}

// Reads plain fields only; never takes the display lock, which is what a frozen UI holds.
static void snapshot(freeze_record_t *r)
{
    memset(r, 0, sizeof(*r));
    r->magic = RECORD_MAGIC;
    r->uptime_s = (uint32_t)(esp_timer_get_time() / 1000000);
    r->pulses = s_pulses;
    r->flushes = ui_rotate_flush_count();
    r->rotation = ui_rotation();
    r->requested = ui_rotation_requested();
    r->lvgl_state = s_lvgl_task ? (int32_t)eTaskGetState(s_lvgl_task) : -1;
    r->lvgl_stack_free = s_lvgl_task ? (uint32_t)uxTaskGetStackHighWaterMark(s_lvgl_task) : 0;
    r->flushing = s_disp ? s_disp->flushing : -1;
    r->rendering = s_disp ? (int32_t)s_disp->rendering_in_progress : -1;
    r->heap_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    r->heap_largest_dma = heap_caps_get_largest_free_block(MALLOC_CAP_DMA);
    r->psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    strlcpy(r->screen, ui_screen_id(), sizeof(r->screen));
}

static void checker(void *arg)
{
    (void)arg;
    uint32_t seen = s_pulses;
    uint32_t stale_s = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(CHECK_MS));
        uint32_t now = s_pulses;
        if (now != seen) {
            seen = now;
            stale_s = 0;
            continue;
        }
        if (++stale_s < UI_LIVENESS_TIMEOUT_S) {
            continue;
        }
        freeze_record_t r;
        snapshot(&r);
        char text[sizeof(s_last)];
        describe(&r, text, sizeof(text));
        ESP_LOGE(TAG, "%s", text);
        ESP_LOGE(TAG, "the LVGL task has not run its timers for %lu s - restarting the cube",
            (unsigned long)stale_s);
        s_record = r;
        vTaskDelay(pdMS_TO_TICKS(200)); // let the lines reach the console
        esp_restart();
    }
}

void ui_liveness_start(lv_display_t *disp)
{
    s_disp = disp;
    if (s_record.magic == RECORD_MAGIC) {
        describe(&s_record, s_last, sizeof(s_last));
        ESP_LOGE(TAG, "previous run: %s", s_last);
    }
    memset(&s_record, 0, sizeof(s_record));
    ESP_LOGI(TAG, "reset reason %d; restarting if the UI stops for %d s", (int)esp_reset_reason(),
        UI_LIVENESS_TIMEOUT_S);
    bsp_display_lock((uint32_t)-1);
    lv_timer_create(pulse, PULSE_MS, NULL);
    bsp_display_unlock();
    // Above the LVGL task (priority 6 in the adapter), so it runs even while that task spins.
    xTaskCreate(checker, "ui_live", 5120, NULL, 7, NULL);
}

const char *ui_liveness_last_freeze(void)
{
    return s_last;
}
