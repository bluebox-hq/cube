// Bluebox Cube firmware entry point. The device renders the IoT Hub twin and
// reports gestures; every decision is made in the cloud (see AGENTS.md).
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "bsp/esp32_s3_touch_amoled_1_75.h"
#include "cJSON.h"
#include "driver/gpio.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "app_config.h"
#include "cube_state.h"
#include "demo.h"
#include "hw/leds.h"
#include "hw/motion.h"
#include "hw/sound.h"
#include "net/cloud.h"
#include "net/dps.h"
#include "net/iothub.h"
#include "net/logbuf.h"
#include "net/logship.h"
#include "net/ota.h"
#include "net/portal.h"
#include "net/voice.h"
#include "net/webpanel.h"
#include "net/wifi.h"
#include "ui/liveness.h"
#include "ui/rotate.h"
#include "ui/ui.h"

static const char *TAG = "cube";

// The app descriptor's version: the release tag (firmware/version.txt in release builds) or git describe.
#define FIRMWARE_VERSION (esp_app_get_description()->version)
#define BOOT_BUTTON GPIO_NUM_0
#define OFFLINE_GRACE_S 20
#define PAIRED_SPLASH_MS 4000

typedef enum {
    EV_WIFI,
    EV_HUB,
    EV_TWIN_EMPTY, // twin without `cube` and without `pairing`: ask the cloud for a pairing code
    EV_STATE, // s_pending_state is ready
    EV_PAIRING,
    EV_REPORT,
    EV_HOLD_TOKEN,
    EV_MERGE_RESULT,
    EV_GET_REPORT,
    EV_HOLD_START,
    EV_HOLD_COMPLETE,
    EV_HOLD_CANCEL,
    EV_SCREEN,
    EV_MOTION,
    EV_DEMO,
    EV_SELF_PAIRING, // self-registration: code from DeviceHello, page URL in s_self_pair_url
    EV_SELF_APPROVED,
    EV_NEED_CLOUD_CODE, // no cloud address, or it did not answer: s_cloud_note says why
    EV_CLOUD_CODE, // typed on the cube, in ev.text
    EV_TICK,
    EV_SLEEP, // the UI's sleep screen came up (flag true) or went away
    EV_SCREEN_BRIGHTNESS // web panel: try ev.value percent on the awake screen, 0 = back to the saved value
} ev_type_t;

typedef struct {
    ev_type_t type;
    union {
        bool flag;
        int value;
        char text[CS_SHORT];
        cs_pr_t pr;
        motion_event_t motion;
        struct {
            char code[16];
            time_t expires_at;
        } pairing;
        struct {
            char request_id[CS_SHORT];
            char token[96];
            char error[CS_SHORT];
        } hold_token;
        struct {
            bool merged;
            char error[CS_TEXT];
        } merge;
    };
} ev_t;

static QueueHandle_t s_queue;
static EventGroupHandle_t s_net_bits;
#define BIT_WIFI_UP BIT0
#define BIT_CLOUD_SET BIT1

static cube_state_t s_pending_state; // written by the MQTT task, consumed by main under s_state_lock
static cube_report_t s_pending_report;
static SemaphoreHandle_t s_state_lock;

static cube_state_t s_state;
static bool s_have_state;
static ui_phase_t s_phase = UI_PHASE_BOOT;
static bool s_wifi_up, s_hub_up;
// Source states for the web panel's device hero, copied from s_state by the main task in
// apply_state() so the web server's task reads plain values only (never s_state itself).
static const char *volatile s_panel_src[3]; // bluebox, github, agents; NULL = no state yet
static int s_offline_s;
static char s_ap_ssid[32];
static int s_join_s;
#define JOIN_TIMEOUT_S 45
static void ap_name(char *out, size_t cap);

static struct {
    bool active;
    cs_pr_t pr;
    char request_id[CS_SHORT];
    char token[96];
    bool token_ready;
    bool complete_requested;
    int counter;
} s_hold;

static int s_request_counter;

static char s_self_pair_url[160];
static char s_cloud_note[128];

static bool s_demo;
static int s_demo_idx;
static int s_demo_s;

static void post(const ev_t *ev)
{
    if (s_queue) {
        xQueueSend(s_queue, ev, 0);
    }
}

static void post_type(ev_type_t type)
{
    ev_t ev = {.type = type};
    post(&ev);
}

static void iso_now(char *buf, size_t cap)
{
    time_t now = time(NULL);
    struct tm tm;
    gmtime_r(&now, &tm);
    strftime(buf, cap, "%Y-%m-%dT%H:%M:%SZ", &tm);
}

static void next_request_id(char *buf, size_t cap)
{
    snprintf(buf, cap, "r%ld-%d", (long)time(NULL), ++s_request_counter);
}

// ------------------------------------------------------------------ cloud callbacks (MQTT task)

static void on_hub_connected(bool connected)
{
    ev_t ev = {.type = EV_HUB, .flag = connected};
    post(&ev);
}

static void on_desired(const cJSON *desired)
{
    const cJSON *cube = cJSON_GetObjectItemCaseSensitive(desired, "cube");
    const cJSON *pairing = cJSON_GetObjectItemCaseSensitive(desired, "pairing");
    bool is_full_twin = cJSON_HasObjectItem(desired, "$version") && !cube && !pairing;
    ota_note_cloud(); // health check of a freshly updated image

    if (cJSON_IsObject(cube)) {
        xSemaphoreTake(s_state_lock, portMAX_DELAY);
        bool ok = cube_state_parse_obj(cube, &s_pending_state);
        xSemaphoreGive(s_state_lock);
        if (ok) {
            post_type(EV_STATE);
        } else {
            ESP_LOGW(TAG, "twin `cube` rejected (version?)");
        }
    }
    if (cJSON_IsObject(pairing)) {
        ev_t ev = {.type = EV_PAIRING};
        const cJSON *code = cJSON_GetObjectItemCaseSensitive(pairing, "code");
        const cJSON *exp = cJSON_GetObjectItemCaseSensitive(pairing, "expiresAt");
        if (cJSON_IsString(code)) {
            strlcpy(ev.pairing.code, code->valuestring, sizeof(ev.pairing.code));
        }
        if (cJSON_IsString(exp)) {
            ev.pairing.expires_at = cube_state_parse_time(exp->valuestring);
        }
        post(&ev);
    } else if (is_full_twin) {
        post_type(EV_TWIN_EMPTY);
    }
}

static void on_message(const cJSON *msg)
{
    const cJSON *type = cJSON_GetObjectItemCaseSensitive(msg, "type");
    if (!cJSON_IsString(type)) {
        return;
    }
    const cJSON *rid = cJSON_GetObjectItemCaseSensitive(msg, "requestId");
    const char *request_id = cJSON_IsString(rid) ? rid->valuestring : "";

    if (!strcmp(type->valuestring, "report")) {
        xSemaphoreTake(s_state_lock, portMAX_DELAY);
        bool ok = cube_report_parse_obj(msg, &s_pending_report);
        xSemaphoreGive(s_state_lock);
        if (ok) {
            post_type(EV_REPORT);
        }
    } else if (!strcmp(type->valuestring, "hold_token")) {
        ev_t ev = {.type = EV_HOLD_TOKEN};
        strlcpy(ev.hold_token.request_id, request_id, sizeof(ev.hold_token.request_id));
        const cJSON *tok = cJSON_GetObjectItemCaseSensitive(msg, "token");
        const cJSON *err = cJSON_GetObjectItemCaseSensitive(msg, "error");
        if (cJSON_IsString(tok)) {
            strlcpy(ev.hold_token.token, tok->valuestring, sizeof(ev.hold_token.token));
        }
        if (cJSON_IsString(err)) {
            strlcpy(ev.hold_token.error, err->valuestring, sizeof(ev.hold_token.error));
        }
        post(&ev);
    } else if (!strcmp(type->valuestring, "merge_result")) {
        ev_t ev = {.type = EV_MERGE_RESULT};
        ev.merge.merged = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(msg, "merged"));
        const cJSON *err = cJSON_GetObjectItemCaseSensitive(msg, "error");
        if (cJSON_IsString(err)) {
            strlcpy(ev.merge.error, err->valuestring, sizeof(ev.merge.error));
        }
        post(&ev);
    } else if (!strcmp(type->valuestring, "error")) {
        const cJSON *m = cJSON_GetObjectItemCaseSensitive(msg, "message");
        ESP_LOGW(TAG, "cloud error: %s", cJSON_IsString(m) ? m->valuestring : "?");
        ev_t ev = {.type = EV_MERGE_RESULT, .merge.merged = false};
        strlcpy(ev.merge.error, cJSON_IsString(m) ? m->valuestring : "cloud error", sizeof(ev.merge.error));
        post(&ev);
    }
}

// ------------------------------------------------------------------ UI handlers (LVGL task)

static void ui_get_report(const char *investigation_id)
{
    ev_t ev = {.type = EV_GET_REPORT};
    strlcpy(ev.text, investigation_id, sizeof(ev.text));
    post(&ev);
}

static void ui_hold_start(const cs_pr_t *pr)
{
    ev_t ev = {.type = EV_HOLD_START, .pr = *pr};
    post(&ev);
}

static void ui_hold_complete(const cs_pr_t *pr)
{
    ev_t ev = {.type = EV_HOLD_COMPLETE, .pr = *pr};
    post(&ev);
}

static void ui_hold_cancel(void)
{
    post_type(EV_HOLD_CANCEL);
}

static void ui_demo(void)
{
    post_type(EV_DEMO);
}

static void ui_cloud_code(const char *code)
{
    ev_t ev = {.type = EV_CLOUD_CODE};
    strlcpy(ev.text, code, sizeof(ev.text));
    post(&ev);
}

static void ui_screen_changed(const char *id)
{
    ev_t ev = {.type = EV_SCREEN};
    strlcpy(ev.text, id, sizeof(ev.text));
    post(&ev);
}

// Runs in the LVGL task: only queue it. The panel brightness is set from the main task.
static void ui_sleep_changed(bool asleep)
{
    ev_t ev = {.type = EV_SLEEP, .flag = asleep};
    post(&ev);
}

// Web panel (HTTP task): the screen brightness is set from the main task only, like the sleep dimming.
static void panel_screen_brightness(int percent)
{
    ev_t ev = {.type = EV_SCREEN_BRIGHTNESS, .value = percent};
    post(&ev);
}

_Static_assert(LEDS_PALETTE_COUNT == APP_CFG_LED_COLORS, "LED palette size");
_Static_assert(LEDS_MAX_MIN == APP_CFG_LED_MAX_MIN && LEDS_MAX_MAX == APP_CFG_LED_MAX_MAX, "LED cap range");

// Screen brightness: the saved awake level (web panel), or a value being tried there for up to
// LEDS_PREVIEW_S. Asleep, SLEEP_BRIGHTNESS, never brighter than awake.
static bool s_asleep;
static int s_screen_try; // percent, 0 = none
static int s_screen_try_s; // seconds left
static void apply_screen_brightness(void)
{
    int awake = s_screen_try ? s_screen_try : app_config_get()->screen_brightness;
    bsp_display_brightness_set(s_asleep ? (awake < SLEEP_BRIGHTNESS ? awake : SLEEP_BRIGHTNESS) : awake);
}

static void on_motion(const motion_event_t *m)
{
    ev_t ev = {.type = EV_MOTION, .motion = *m};
    post(&ev);
    ota_note_activity(); // no automatic update while someone handles the cube
}

static void on_wifi(bool connected)
{
    ev_t ev = {.type = EV_WIFI, .flag = connected};
    post(&ev);
    if (connected) {
        xEventGroupSetBits(s_net_bits, BIT_WIFI_UP);
    } else {
        xEventGroupClearBits(s_net_bits, BIT_WIFI_UP);
    }
}

// ------------------------------------------------------------------ outgoing messages

static void send_event(cJSON *obj)
{
    if (s_demo) {
        cJSON_Delete(obj); // demo mode never talks to the cloud
        return;
    }
    char at[32];
    iso_now(at, sizeof(at));
    cJSON_AddStringToObject(obj, "at", at);
    char *json = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);
    if (json) {
        if (!iothub_send_event(json)) {
            ESP_LOGW(TAG, "event not sent (offline)");
        }
        cJSON_free(json);
    }
}

static void send_simple(const char *type)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "type", type);
    send_event(o);
}

// A twin patch counts against the hub's daily message quota (8 000 on the free tier), and the carousel
// changes screen every few seconds. So a screen change alone is reported at most this often; anything
// else in the report (orientation, rotation, a new connection) still goes out at once.
#define SCREEN_REPORT_MIN_S 300

// Warnings and errors go to the cloud, and from there to Dynatrace (ADR 0025), at most this often.
// The free hub meters a message per 0.5 KB, so one event of up to 2 KB every 5 min is at most
// about 1 150 of its 8 000 messages a day, and only on a day with warnings all the time.
#define LOGSHIP_INTERVAL_S 300
static int s_logship_s; // seconds until the next log event may go out

static void ship_logs(void)
{
    if (!s_hub_up || s_demo || --s_logship_s > 0) {
        return;
    }
    s_logship_s = LOGSHIP_INTERVAL_S;
    cJSON *ev = logship_collect();
    if (ev) {
        cJSON_AddStringToObject(ev, "version", FIRMWARE_VERSION);
        send_event(ev);
    }
}
static char s_reported[256]; // the last report sent on this connection
static int64_t s_reported_at; // esp_timer time of it
static bool s_screen_unreported;

// `now` = false: only the screen changed, so the report may wait (EV_TICK sends it later).
static void report_properties(bool now)
{
    if (s_demo) {
        return;
    }
    if (!now && s_reported[0] && esp_timer_get_time() - s_reported_at < SCREEN_REPORT_MIN_S * 1000000LL) {
        s_screen_unreported = true;
        return;
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "firmware", FIRMWARE_VERSION);
    cJSON_AddBoolToObject(o, "docked", true);
    cJSON_AddStringToObject(o, "orientation", motion_orientation_name(motion_orientation()));
    cJSON_AddNumberToObject(o, "gravityQuarter", motion_gravity_quarter());
    cJSON_AddNumberToObject(o, "currentRotation", ui_rotation());
    cJSON_AddBoolToObject(o, "autoMergePaused", motion_orientation() == MOTION_SIDE);
    cJSON_AddStringToObject(o, "screen", ui_screen_id());
    char *json = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (json) {
        // The hub already has an identical report: nothing to send.
        if (strcmp(json, s_reported) != 0 && iothub_report(json)) {
            strlcpy(s_reported, json, sizeof(s_reported));
            s_reported_at = esp_timer_get_time();
        }
        s_screen_unreported = false;
        cJSON_free(json);
    }
}

static void send_hold_merge(void)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "type", "hold_merge");
    cJSON_AddStringToObject(o, "requestId", s_hold.request_id);
    cJSON_AddStringToObject(o, "repo", s_hold.pr.repo);
    cJSON_AddNumberToObject(o, "number", s_hold.pr.number);
    cJSON_AddStringToObject(o, "sha", s_hold.pr.sha);
    cJSON_AddStringToObject(o, "token", s_hold.token);
    send_event(o);
    s_hold.complete_requested = false;
    s_hold.token_ready = false;
}

static int ready_pr_count(void)
{
    int n = 0;
    for (int i = 0; s_have_state && i < s_state.github.pr_count; i++) {
        n += strcmp(s_state.github.prs[i].status, "ready") == 0;
    }
    return n;
}

// The page the phone opens: the origin of the pairing start URL plus /api/pair.
// The function key stays in the start URL, which only the cube uses.
static void pairing_page_url(char *out, size_t cap)
{
    const char *base = app_config_get()->pairing_url;
    const char *host = strstr(base, "://");
    const char *path = host ? strchr(host + 3, '/') : NULL;
    if (!host || !path) {
        out[0] = '\0';
        return;
    }
    snprintf(out, cap, "%.*s/api/pair", (int)(path - base), base);
}

// Asks the cloud for a pairing code when the twin is still empty. The URL comes
// from the DPS enrollment payload (or the portal) and is optional.
static void request_pairing_code(void)
{
    const app_config_t *cfg = app_config_get();
    if (!cfg->pairing_url[0] || !s_wifi_up) {
        return;
    }
    char url[400];
    const char *q = strchr(cfg->pairing_url, '?');
    if (q) {
        snprintf(url, sizeof(url), "%.*s/%s%s", (int)(q - cfg->pairing_url), cfg->pairing_url,
            cfg->registration_id, q);
    } else {
        snprintf(url, sizeof(url), "%s/%s", cfg->pairing_url, cfg->registration_id);
    }
    esp_http_client_config_t hc = {.url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 10000,
        .crt_bundle_attach = esp_crt_bundle_attach};
    esp_http_client_handle_t c = esp_http_client_init(&hc);
    if (!c) {
        return;
    }
    esp_http_client_set_header(c, "Content-Length", "0");
    esp_err_t err = esp_http_client_perform(c);
    ESP_LOGI(TAG, "pairing start -> %s %d", esp_err_to_name(err), esp_http_client_get_status_code(c));
    esp_http_client_cleanup(c);
}

// ------------------------------------------------------------------ network task

static void net_task(void *arg)
{
    (void)arg;
    const app_config_t *cfg = app_config_get();
    xEventGroupWaitBits(s_net_bits, BIT_WIFI_UP, pdFALSE, pdTRUE, portMAX_DELAY);

    ui_boot_step(UI_BOOT_TIME);
    while (!wifi_sync_time(15000)) {
        ESP_LOGW(TAG, "SNTP: no answer in 15 s - retrying");
        ui_boot_problem(UI_BOOT_TIME, "The time server isn't answering yet - trying again");
        xEventGroupWaitBits(s_net_bits, BIT_WIFI_UP, pdFALSE, pdTRUE, portMAX_DELAY);
    }
    ui_boot_step(UI_BOOT_CLOUD);

    char hub[128];
    strlcpy(hub, cfg->assigned_hub, sizeof(hub));
    if (!hub[0] && !app_config_has_identity()) {
        // Self-registration: the cube makes its own id and key and waits for the owner's approval.
        app_config_ensure_self_identity();
        ui_set_identity(cfg->wifi_ssid, cfg->registration_id);
        int failures = 0;
        while (!hub[0]) {
            if (!cfg->cloud_url[0]) {
                // No cloud baked in or saved: the owner types the code scripts/deploy.sh printed.
                xEventGroupClearBits(s_net_bits, BIT_CLOUD_SET);
                post_type(EV_NEED_CLOUD_CODE);
                xEventGroupWaitBits(s_net_bits, BIT_CLOUD_SET, pdTRUE, pdTRUE, portMAX_DELAY);
                failures = 0;
            }
            cloud_hello_t r;
            if (cloud_hello(cfg->cloud_url, cfg->registration_id, cfg->device_key, &r)) {
                if (r.status == CLOUD_APPROVED) {
                    app_config_set_assigned_hub(r.hub);
                    strlcpy(hub, r.hub, sizeof(hub));
                    post_type(EV_SELF_APPROVED);
                    break;
                }
                strlcpy(s_self_pair_url, r.pair_url, sizeof(s_self_pair_url));
                ev_t ev = {.type = EV_SELF_PAIRING};
                strlcpy(ev.pairing.code, r.code, sizeof(ev.pairing.code));
                ev.pairing.expires_at = r.expires_at;
                post(&ev);
                vTaskDelay(pdMS_TO_TICKS(5000));
            } else {
                ESP_LOGW(TAG, "hello failed: %s (HTTP %d)", r.error, r.http_status);
                ui_boot_problem(UI_BOOT_CLOUD,
                    r.http_status < 0 ? "Azure isn't answering yet - trying again in 15 s"
                                      : "Azure answered with an error - trying again in 15 s");
                // Only a cloud that never answers points at a wrong code. One that answers with an
                // error (HTTP 4xx/5xx, an unreadable body) exists: keep the code and keep trying,
                // the status line shows what it said.
                if (r.status == CLOUD_ERROR && r.http_status < 0) {
                    failures++;
                } else {
                    failures = 0;
                }
                if (failures >= 3) {
                    // Most likely a wrong code: forget it and ask again.
                    const char *host =
                        strstr(cfg->cloud_url, "://") ? strstr(cfg->cloud_url, "://") + 3 : cfg->cloud_url;
                    char name[48];
                    strlcpy(name, host, sizeof(name));
                    char *dot = strchr(name, '.');
                    if (dot) {
                        *dot = '\0';
                    }
                    snprintf(s_cloud_note, sizeof(s_cloud_note), "%s did not answer - check the code", name);
                    app_config_clear_cloud_url();
                    continue;
                }
                vTaskDelay(pdMS_TO_TICKS(15000));
            }
            xEventGroupWaitBits(s_net_bits, BIT_WIFI_UP, pdFALSE, pdTRUE, portMAX_DELAY);
        }
    }
    while (!hub[0]) {
        dps_result_t r;
        char err[96];
        if (dps_register(cfg->dps_id_scope, cfg->registration_id, cfg->device_key, &r, err, sizeof(err))) {
            app_config_set_assigned_hub(r.assigned_hub);
            if (r.pairing_url[0]) {
                app_config_set_pairing_url(r.pairing_url);
            }
            strlcpy(hub, r.assigned_hub, sizeof(hub));
        } else {
            ESP_LOGE(TAG, "DPS: %s", err);
            ui_boot_problem(UI_BOOT_CLOUD, "Azure isn't answering yet - trying again in 30 s");
            vTaskDelay(pdMS_TO_TICKS(30000));
            xEventGroupWaitBits(s_net_bits, BIT_WIFI_UP, pdFALSE, pdTRUE, portMAX_DELAY);
            ui_boot_step(UI_BOOT_CLOUD);
        }
    }

    ui_set_identity(cfg->wifi_ssid, cfg->registration_id);
    const iothub_callbacks_t cb = {
        .on_connected = on_hub_connected, .on_desired = on_desired, .on_message = on_message};
    while (!iothub_start(hub, cfg->registration_id, cfg->device_key, &cb)) {
        ESP_LOGE(TAG, "IoT Hub client did not start: internal free %u, largest block %u",
            (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
            (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        ui_boot_problem(UI_BOOT_CLOUD, "I couldn't open the line to Azure - trying again in 10 s");
        vTaskDelay(pdMS_TO_TICKS(10000));
        ui_boot_step(UI_BOOT_CLOUD);
    }
    // Voice starts once the hub client has its memory (docs/adr/0008); it is useless without the cloud.
    voice_start();
    vTaskDelete(NULL);
}

// Holding BOOT for 5 s wipes Wi-Fi and identity (the cube must be re-paired).
static void reset_button_task(void *arg)
{
    (void)arg;
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << BOOT_BUTTON, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    gpio_config(&io);
    int held_ms = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        if (gpio_get_level(BOOT_BUTTON) == 0) {
            held_ms += 100;
            if (held_ms >= 5000) {
                ESP_LOGW(TAG, "factory reset");
                app_config_erase();
                esp_restart();
            }
        } else {
            held_ms = 0;
        }
    }
}

static void tick_task(void *arg)
{
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        post_type(EV_TICK);
    }
}

// Turns the UI so that it stays upright when the cube rests on its left or right side.
// The configured rotation belongs to the upright pose; the gravity quarter seen in that pose
// is learned once and kept in NVS. Each quarter the cube is turned adds one to the rotation
// (or subtracts one, in "mirrored" mode, for a board whose IMU is oriented the other way).
static void apply_auto_rotation(int quarter)
{
    const app_config_t *cfg = app_config_get();
    if (quarter < 0 || cfg->auto_rotate == 0) {
        return;
    }
    if (cfg->rotation_ref < 0) {
        // The first steady pose with the screen standing is taken as upright. The web panel
        // re-learns it whenever the rotation is set there.
        app_config_set_rotation_ref(quarter);
        ESP_LOGI(TAG, "upright pose learned (gravity quarter %d)", quarter);
        return;
    }
    int sign = cfg->auto_rotate == 2 ? -1 : 1;
    int r = ((cfg->display_rotation - sign * (quarter - cfg->rotation_ref)) % 4 + 4) % 4;
    if (r != ui_rotation_requested()) {
        ESP_LOGI(TAG, "auto-rotation: gravity quarter %d, upright %d, mode %d -> rotation %d", quarter,
            cfg->rotation_ref, cfg->auto_rotate, r);
    }
    ui_set_rotation(r); // a request only; the LVGL task turns the UI between two frames
}

// Runs in the web server's task; reads plain flags only.
static void panel_status(cJSON *o)
{
    cJSON_AddStringToObject(o, "firmware", FIRMWARE_VERSION);
    cJSON_AddBoolToObject(o, "wifi", s_wifi_up);
    cJSON_AddBoolToObject(o, "iothub", s_hub_up);
    cJSON_AddStringToObject(o, "screen", ui_screen_id());
    cJSON_AddStringToObject(o, "context", ui_context_id());
    cJSON_AddBoolToObject(o, "demo", s_demo);
    cJSON_AddStringToObject(o, "orientation", motion_orientation_name(motion_orientation()));
    cJSON_AddNumberToObject(o, "gravityQuarter", motion_gravity_quarter());
    cJSON_AddNumberToObject(o, "currentRotation", ui_rotation());
    cJSON_AddNumberToObject(o, "requestedRotation", ui_rotation_requested());
    cJSON_AddStringToObject(o, "resetReason", sound_boot_wanted() ? "power-on" : "restart");
    cJSON_AddStringToObject(o, "lastFreeze", ui_liveness_last_freeze()); // "" unless the UI froze last time
    ota_status_json(o); // lastUpdate
    // Read-only, for the panel's source chips: "ok" | "error" | "not_connected", absent before the
    // first state arrives.
    static const char *const names[] = {"bluebox", "github", "agents"};
    cJSON *src = cJSON_AddObjectToObject(o, "sources");
    for (int i = 0; src && i < 3; i++) {
        const char *v = s_panel_src[i];
        if (v) {
            cJSON_AddStringToObject(src, names[i], v);
        }
    }
}

// ------------------------------------------------------------------ main loop

static void set_phase(ui_phase_t phase)
{
    s_phase = phase;
    ui_set_phase(phase);
}

static const char *panel_source_name(cs_source_status_t st)
{
    return st == CS_SOURCE_OK ? "ok" : st == CS_SOURCE_NOT_CONNECTED ? "not_connected" : "error";
}

// The top fields (ADR 0010): what the twin says, red in an incident, the neutral glow when the cloud
// writes no fields, and REPO held amber while the cube lies on its side (auto-merge paused).
static void apply_fields(void)
{
    if (s_state.incident_mode) {
        leds_fields_all(CS_LED_RED, CS_PAT_BREATHE);
        return;
    }
    if (!s_state.fields_present) {
        leds_fields_neutral();
        return;
    }
    cs_led_t fields[CS_FIELD_COUNT];
    memcpy(fields, s_state.fields, sizeof(fields));
    if (motion_orientation() == MOTION_SIDE) {
        fields[CS_FIELD_REPO] = (cs_led_t){CS_LED_AMBER, CS_PAT_SOLID, CS_LED_OFF};
    }
    leds_apply_fields(fields);
}

static void apply_state(void)
{
    s_panel_src[0] = panel_source_name(s_state.sources.bluebox.status);
    s_panel_src[1] = panel_source_name(s_state.sources.github.status);
    cs_section_state_t ag = s_state.agents.state;
    s_panel_src[2] = ag == CS_SECTION_OK ? "ok" : ag == CS_SECTION_MISSING ? "not_connected" : "error";
    ui_set_state(&s_state);
    if (s_phase == UI_PHASE_LIVE) {
        if (s_state.incident_mode) {
            leds_all(CS_LED_RED, CS_PAT_BREATHE);
        } else {
            leds_apply(s_state.leds);
        }
        apply_fields();
    }
    ui_set_paused(motion_orientation() == MOTION_SIDE, ready_pr_count());
}

static void handle(const ev_t *ev)
{
    static int paired_splash_s = -1;
    switch (ev->type) {
    case EV_WIFI:
        s_wifi_up = ev->flag;
        if (!s_wifi_up && !s_have_state) {
            // wifi.c tries again at once; the log has the reason.
            char line[96];
            snprintf(line, sizeof(line), "I can't reach Wi-Fi \"%.32s\" yet - retrying",
                app_config_get()->wifi_ssid);
            ui_boot_problem(UI_BOOT_WIFI, line);
        }
        if (s_wifi_up) {
            static bool announced;
            ui_boot_done(UI_BOOT_WIFI); // "Connected to <SSID>"; net_task goes on with the time
            if (webpanel_start(panel_status) == ESP_OK && !announced) {
                announced = true; // once per boot: where to find the panel
                char ip[16];
                wifi_ip(ip, sizeof(ip));
                ui_show_notice_compact("Admin panel", ip, 15);
            }
        }
        break;
    case EV_HUB:
        s_hub_up = ev->flag;
        if (s_hub_up) {
            s_offline_s = 0;
            ui_set_offline(false);
            ui_boot_step(UI_BOOT_SIGNALS);
            s_reported[0] = '\0'; // a new connection always reports
            report_properties(true);
        } else if (!s_have_state && s_wifi_up) {
            ui_boot_problem(UI_BOOT_CLOUD, "Azure isn't answering yet - trying again"); // MQTT reconnects
        }
        break;
    case EV_TWIN_EMPTY:
        if (!s_have_state && !app_config_has_identity()) {
            // Self-registered and approved: the cloud writes the first state right after the claim.
            set_phase(UI_PHASE_CONNECTING);
            ui_boot_step(UI_BOOT_SIGNALS);
        } else if (!s_have_state) {
            set_phase(UI_PHASE_PAIRING);
            char page[160];
            pairing_page_url(page, sizeof(page));
            ui_set_pairing_info(page, "", 0);
            leds_all(CS_LED_BLUE, CS_PAT_BREATHE);
            request_pairing_code();
        }
        break;
    case EV_PAIRING:
        if (!s_have_state) {
            int left = (int)(ev->pairing.expires_at - time(NULL));
            set_phase(UI_PHASE_PAIRING);
            char page[160];
            pairing_page_url(page, sizeof(page));
            ui_set_pairing_info(page, ev->pairing.code, left > 0 ? left : 0);
            leds_all(CS_LED_BLUE, CS_PAT_BREATHE);
        }
        break;
    case EV_STATE:
        xSemaphoreTake(s_state_lock, portMAX_DELAY);
        s_state = s_pending_state;
        xSemaphoreGive(s_state_lock);
        if (!s_have_state) {
            s_have_state = true;
            if (s_phase == UI_PHASE_PAIRING) {
                set_phase(UI_PHASE_PAIRED); // greeting, then live after the splash
                paired_splash_s = PAIRED_SPLASH_MS / 1000;
            } else if (s_phase != UI_PHASE_LIVE) {
                ui_boot_finish(); // "All caught up. Let's build." for UI_BOOT_FINAL_MS, then live
                set_phase(UI_PHASE_LIVE);
            }
        }
        apply_state();
        break;
    case EV_REPORT:
        xSemaphoreTake(s_state_lock, portMAX_DELAY);
        ui_show_report(&s_pending_report);
        xSemaphoreGive(s_state_lock);
        break;
    case EV_GET_REPORT: {
        if (s_demo) {
            cube_report_t rep;
            demo_report(&s_state, ev->text, &rep);
            ui_show_report(&rep);
            break;
        }
        cJSON *o = cJSON_CreateObject();
        char rid[CS_SHORT];
        next_request_id(rid, sizeof(rid));
        cJSON_AddStringToObject(o, "type", "get_report");
        cJSON_AddStringToObject(o, "requestId", rid);
        cJSON_AddStringToObject(o, "investigationId", ev->text);
        send_event(o);
        break;
    }
    case EV_HOLD_START: {
        memset(&s_hold, 0, sizeof(s_hold));
        s_hold.active = true;
        s_hold.pr = ev->pr;
        next_request_id(s_hold.request_id, sizeof(s_hold.request_id));
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "type", "issue_hold_token");
        cJSON_AddStringToObject(o, "requestId", s_hold.request_id);
        cJSON_AddStringToObject(o, "repo", ev->pr.repo);
        cJSON_AddNumberToObject(o, "number", ev->pr.number);
        cJSON_AddStringToObject(o, "sha", ev->pr.sha);
        send_event(o);
        break;
    }
    case EV_HOLD_TOKEN:
        if (!s_hold.active || strcmp(ev->hold_token.request_id, s_hold.request_id) != 0) {
            break;
        }
        if (ev->hold_token.error[0]) {
            s_hold.active = false;
            const char *why = ev->hold_token.error;
            const char *text = "unknown pull request";
            if (!strcmp(why, "paused")) {
                text = "auto-merge is paused";
            } else if (!strcmp(why, "sha_mismatch")) {
                text = "the PR changed - look again";
            } else if (!strcmp(why, "not_ready")) {
                text = "not ready any more";
            }
            ui_hold_result(false, text);
            break;
        }
        strlcpy(s_hold.token, ev->hold_token.token, sizeof(s_hold.token));
        s_hold.token_ready = true;
        if (s_hold.complete_requested) {
            send_hold_merge();
        }
        break;
    case EV_HOLD_COMPLETE:
        if (!s_hold.active) {
            break;
        }
        if (s_demo) {
            s_hold.active = false;
            ui_hold_result(true, "Demo: nothing was merged.");
            leds_all(CS_LED_GREEN, CS_PAT_PULSE);
            break;
        }
        if (s_hold.token_ready) {
            send_hold_merge();
        } else {
            s_hold.complete_requested = true; // merge as soon as the token lands
        }
        break;
    case EV_HOLD_CANCEL:
        s_hold.active = false;
        break;
    case EV_MERGE_RESULT:
        s_hold.active = false;
        ui_hold_result(ev->merge.merged, ev->merge.error);
        if (ev->merge.merged) {
            leds_all(CS_LED_GREEN, CS_PAT_PULSE);
        }
        break;
    case EV_SCREEN:
        if (s_hub_up) {
            report_properties(false);
        }
        break;
    case EV_SLEEP:
        s_asleep = ev->flag;
        apply_screen_brightness();
        break;
    case EV_SCREEN_BRIGHTNESS:
        s_screen_try = ev->value >= APP_CFG_SCREEN_MIN && ev->value <= APP_CFG_SCREEN_MAX ? ev->value : 0;
        s_screen_try_s = LEDS_PREVIEW_S;
        if (s_screen_try && s_asleep) {
            ui_note_motion(motion_is_lifted()); // wakes the screen; EV_SLEEP follows and applies the level
        }
        apply_screen_brightness();
        break;
    case EV_MOTION:
        // Any movement stops the carousel and wakes the sleep screen (a nudge is the sensitive one).
        ui_note_motion(ev->motion.type == MOTION_EVENT_PUT_DOWN ? false
                : ev->motion.type == MOTION_EVENT_LIFT          ? true
                                                                : motion_is_lifted());
        switch (ev->motion.type) {
        case MOTION_EVENT_LIFT:
            send_simple("lift");
            break;
        case MOTION_EVENT_PUT_DOWN:
            send_simple("put_down");
            break;
        case MOTION_EVENT_TILT:
            apply_auto_rotation(ev->motion.quarter);
            break;
        case MOTION_EVENT_NUDGE:
            break; // local only: wakes the screen and stops the carousel, nothing for the cloud
        case MOTION_EVENT_IN_HAND:
        case MOTION_EVENT_OUT_OF_HAND:
            // Local only: picking the cube up starts a conversation, putting it down stops listening (ADR
            // 0009).
            ui_voice_hand(ev->motion.type == MOTION_EVENT_IN_HAND);
            break;
        case MOTION_EVENT_ORIENTATION: {
            cJSON *o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "type", "orientation");
            cJSON_AddStringToObject(o, "orientation", motion_orientation_name(ev->motion.orientation));
            send_event(o);
            report_properties(true);
            ui_set_paused(ev->motion.orientation == MOTION_SIDE, ready_pr_count());
            if (ev->motion.orientation == MOTION_SIDE) {
                leds_all(CS_LED_AMBER, CS_PAT_BREATHE);
                if (s_have_state) {
                    apply_fields();
                }
            } else if (s_have_state) {
                apply_state();
            }
            break;
        }
        }
        break;
    case EV_SELF_PAIRING: {
        static char shown[16];
        if (!s_have_state && strcmp(shown, ev->pairing.code) != 0) {
            strlcpy(shown, ev->pairing.code, sizeof(shown));
            int left = (int)(ev->pairing.expires_at - time(NULL));
            set_phase(UI_PHASE_PAIRING);
            ui_set_pairing_info(s_self_pair_url, ev->pairing.code, left > 0 ? left : 0);
            leds_all(CS_LED_BLUE, CS_PAT_BREATHE);
        }
        break;
    }
    case EV_NEED_CLOUD_CODE:
        if (!s_have_state) {
            set_phase(UI_PHASE_CLOUD_CODE);
            ui_set_status(s_cloud_note[0] ? s_cloud_note : "from the cloud deployment");
            leds_all(s_cloud_note[0] ? CS_LED_AMBER : CS_LED_WHITE, CS_PAT_BREATHE);
        }
        break;
    case EV_CLOUD_CODE:
        app_config_set_cloud_url(ev->text);
        s_cloud_note[0] = '\0';
        ESP_LOGI(TAG, "cloud %s", app_config_get()->cloud_url);
        set_phase(UI_PHASE_CONNECTING);
        ui_boot_step(UI_BOOT_CLOUD);
        leds_all(CS_LED_BLUE, CS_PAT_SPIN);
        xEventGroupSetBits(s_net_bits, BIT_CLOUD_SET);
        break;
    case EV_SELF_APPROVED:
        if (!s_have_state) {
            set_phase(UI_PHASE_CONNECTING);
            ui_boot_step(UI_BOOT_CLOUD);
        }
        break;
    case EV_DEMO:
        if (!s_demo && demo_load(0, &s_state)) {
            s_demo = true;
            s_demo_idx = 0;
            s_demo_s = DEMO_ROTATE_S;
            s_have_state = true;
            ESP_LOGI(TAG, "demo mode");
            ui_set_demo(true);
            set_phase(UI_PHASE_LIVE);
            apply_state();
        }
        break;
    case EV_TICK:
        ship_logs();
        if (s_screen_unreported && s_hub_up) {
            report_properties(false);
        }
        if (s_screen_try && --s_screen_try_s <= 0) {
            s_screen_try = 0; // nobody moved the slider for a minute
            apply_screen_brightness();
        }
        if (s_demo) {
            if (--s_demo_s <= 0) {
                s_demo_s = DEMO_ROTATE_S;
                s_demo_idx = (s_demo_idx + 1) % demo_scenario_count();
                if (demo_load(s_demo_idx, &s_state)) {
                    apply_state();
                }
            }
            break; // no offline overlay in demo mode
        }
        if (paired_splash_s > 0 && --paired_splash_s == 0) {
            set_phase(UI_PHASE_LIVE);
            apply_state();
            paired_splash_s = -1;
        }
        if (s_phase == UI_PHASE_CONNECTING && !s_wifi_up && !s_have_state && ++s_join_s == JOIN_TIMEOUT_S) {
            // Wrong SSID or password: back to the setup page, keeping the identity.
            char note[96];
            snprintf(note, sizeof(note), "Couldn't join \"%s\". Check the network and password.",
                app_config_get()->wifi_ssid);
            ESP_LOGW(TAG, "%s", note);
            webpanel_stop(); // the setup page takes port 80
            wifi_stop();
            ap_name(s_ap_ssid, sizeof(s_ap_ssid));
            wifi_start_ap(s_ap_ssid);
            portal_set_note(note);
            portal_start();
            ui_set_setup_info(s_ap_ssid);
            set_phase(UI_PHASE_SETUP_WIFI);
            leds_all(CS_LED_AMBER, CS_PAT_BREATHE);
        }
        if (s_phase == UI_PHASE_LIVE) {
            if (!s_wifi_up || !s_hub_up) {
                if (++s_offline_s == OFFLINE_GRACE_S) {
                    ui_set_offline(true);
                    leds_all(CS_LED_OFF, CS_PAT_SOLID);
                    leds_fields_neutral();
                }
            } else if (s_offline_s) {
                s_offline_s = 0;
                ui_set_offline(false);
                apply_state();
            }
        }
        break;
    }
}

static void ap_name(char *out, size_t cap)
{
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(out, cap, "Bluebox-Cube-%02X%02X", mac[4], mac[5]);
}

void app_main(void)
{
    logbuf_init(); // first, so the web panel shows the whole boot
    ESP_LOGI(TAG, "Bluebox Cube %s", FIRMWARE_VERSION);
    s_queue = xQueueCreate(16, sizeof(ev_t));
    s_net_bits = xEventGroupCreate();
    s_state_lock = xSemaphoreCreateMutex();

    ESP_ERROR_CHECK(app_config_init());
    ota_boot_check(); // before anything that could crash a new image: counts its boots, may roll back
    ESP_ERROR_CHECK(bsp_i2c_init());
    // bsp_display_start() with one change: the LVGL task's 8 KB stack goes to PSRAM. Internal RAM is
    // short (the IoT Hub client's task needs an internal stack), and the LVGL task never touches flash.
    bsp_display_cfg_t disp_cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        .rotation = ESP_LV_ADAPTER_ROTATE_0,
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE,
        .touch_flags = {.swap_xy = 0, .mirror_x = 1, .mirror_y = 1},
    };
    disp_cfg.lv_adapter_cfg.stack_in_psram = true;
    lv_display_t *disp = bsp_display_start_with_config(&disp_cfg);
    ui_rotate_display(disp, app_config_get()->display_rotation);
    apply_screen_brightness();
    sound_init();
    if (sound_boot_wanted()) {
        sound_play_boot(app_config_get()->sound_level); // runs alongside the start-up greeting
    }

    const ui_handlers_t handlers = {
        .on_get_report = ui_get_report,
        .on_hold_start = ui_hold_start,
        .on_hold_complete = ui_hold_complete,
        .on_hold_cancel = ui_hold_cancel,
        .on_screen = ui_screen_changed,
        .on_demo = ui_demo,
        .on_cloud_code = ui_cloud_code,
        .on_sleep = ui_sleep_changed,
        .on_voice = voice_event,
    };
    ui_init(&handlers); // the start-up greeting, "Waking up"
    ui_set_owner_name(app_config_get()->owner_name);
    ui_liveness_start(disp); // restarts the cube if the UI ever stops; logs the previous freeze
    ota_start(); // health check of a new image, nightly update check, web panel routes
    leds_set_palette(app_config_get()->led_palette);
    leds_set_max_brightness(app_config_get()->led_max);
    leds_init();
    leds_all(CS_LED_BLUE, CS_PAT_SPIN);
    webpanel_set_screen_brightness_fn(panel_screen_brightness);
    motion_init(bsp_i2c_get_handle(), on_motion);
    xTaskCreate(reset_button_task, "reset", 2048, NULL, 2, NULL);

    ESP_ERROR_CHECK(wifi_init(on_wifi));
    ui_boot_done(UI_BOOT_WAKE); // no waiting for show: the checklist moves as fast as the cube does

    if (!app_config_has_wifi()) {
        ap_name(s_ap_ssid, sizeof(s_ap_ssid));
        wifi_start_ap(s_ap_ssid);
        portal_start();
        ui_set_setup_info(s_ap_ssid);
        set_phase(UI_PHASE_SETUP_WIFI);
        leds_all(CS_LED_WHITE, CS_PAT_BREATHE);
        // The portal restarts the device once the form is saved; "Try demo" works meanwhile.
    } else {
        const app_config_t *cfg = app_config_get();
        ui_set_identity(cfg->wifi_ssid, cfg->registration_id); // before the Wi-Fi row: it names the SSID
        set_phase(UI_PHASE_CONNECTING);
        ui_boot_step(UI_BOOT_WIFI);
        wifi_connect(cfg->wifi_ssid, cfg->wifi_pass);
        xTaskCreate(net_task, "net", 8192, NULL, 5, NULL);
    }
    xTaskCreate(tick_task, "tick", 2048, NULL, 1, NULL);

    ev_t ev;
    for (;;) {
        if (xQueueReceive(s_queue, &ev, portMAX_DELAY) == pdTRUE) {
            handle(&ev);
        }
    }
}
