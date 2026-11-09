#include "net/ota.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bsp/esp32_s3_touch_amoled_1_75.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "mbedtls/sha256.h"
#include "nvs.h"
#include "sdkconfig.h"

#include "app_config.h"
#include "net/webpanel.h"
#include "net/wifi.h"
#include "ui/ui.h"

static const char *TAG = "ota";
static const char *NS = "ota";

#define VERSION_LEN 32 // esp_app_desc_t.version
#define NOTES_LEN 601 // contracts/firmware-update.schema.json: notes, 600 characters
#define CHUNK 4096
#define WORKER_STACK 8192
#define SCHED_STACK 4096
#define HTTP_TIMEOUT_MS 30000

#define MAX_PENDING_BOOTS 3 // the first boot of the new image plus two restarts
#define HEALTH_AFTER_WIFI_S 180 // the new image must prove itself this long after Wi-Fi is up...
#define HEALTH_MAX_S 600 // ...and never later than this after boot
#define TICK_MS 5000 // health check and night window, in the "ota_sched" task
#define NIGHT_EVERY_TICKS 12 // the night window is looked at once a minute
#define QUIET_S 600 // no touch and no motion for this long before an automatic update
#define RETRY_S 900 // a failed nightly check tries again after this

typedef enum {
    ST_IDLE,
    ST_CHECKING,
    ST_UP_TO_DATE,
    ST_AVAILABLE,
    ST_DOWNLOADING,
    ST_RESTARTING,
    ST_ERROR,
} ota_state_t;

static const char *const STATE_NAMES[] = {
    "idle", "checking", "up_to_date", "available", "downloading", "restarting", "error"};

typedef enum { JOB_CHECK, JOB_INSTALL, JOB_AUTO } job_t;

typedef struct {
    char version[VERSION_LEN];
    int size;
    char sha256[65];
    char notes[NOTES_LEN];
} offer_t;

// Everything the web panel reads, under s_lock. The worker task holds the lock only to copy.
static SemaphoreHandle_t s_lock;
static struct {
    bool busy;
    ota_state_t state;
    int progress;
    char error[96];
    bool have_offer;
    offer_t offer;
    bool auto_update;
    char channel[12];
} s_ota;

// Health check of a new image (see ota.h).
static bool s_pending;
static char s_pending_prev[17], s_pending_from[VERSION_LEN], s_pending_to[VERSION_LEN];
static volatile bool s_cloud_ok;
static volatile uint32_t s_ui_pulses;
static int64_t s_wifi_since_us = -1;
static bool s_ui_timer;

static volatile int64_t s_last_activity_us;
static int32_t s_night_done = -1; // night_id() of the last automatic attempt, kept in NVS
static int64_t s_night_retry_us;

// ------------------------------------------------------------------ small helpers

static int64_t now_us(void)
{
    return esp_timer_get_time();
}

static bool lock(void)
{
    return s_lock && xSemaphoreTake(s_lock, pdMS_TO_TICKS(200)) == pdTRUE;
}

static void unlock(void)
{
    xSemaphoreGive(s_lock);
}

static const char *running_version(void)
{
    return esp_app_get_description()->version;
}

static void set_state(ota_state_t state, int progress, const char *error)
{
    if (lock()) {
        s_ota.state = state;
        s_ota.progress = progress;
        strlcpy(s_ota.error, error ? error : "", sizeof(s_ota.error));
        unlock();
    }
}

static void get_str(nvs_handle_t h, const char *key, char *dst, size_t cap)
{
    size_t len = cap;
    if (nvs_get_str(h, key, dst, &len) != ESP_OK) {
        dst[0] = '\0';
    }
}

// The last update's outcome, shown in the web panel until the next one.
static void record_result(const char *from, const char *to, const char *result)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_str(h, "l_from", from);
    nvs_set_str(h, "l_to", to);
    nvs_set_str(h, "l_res", result);
    nvs_set_i64(h, "l_at", (int64_t)time(NULL));
    nvs_commit(h);
    nvs_close(h);
}

static void clear_pending(void)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_key(h, "pend");
        nvs_erase_key(h, "boots");
        nvs_commit(h);
        nvs_close(h);
    }
    s_pending = false;
}

// Selects the slot the cube ran before the update and restarts into it.
static void roll_back(const char *why)
{
    ESP_LOGE(TAG, "update %s -> %s failed its health check: %s; rolling back to %s", s_pending_from,
        s_pending_to, why, s_pending_prev);
    const esp_partition_t *prev =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, s_pending_prev);
    esp_err_t err = prev ? esp_ota_set_boot_partition(prev) : ESP_ERR_NOT_FOUND;
    char result[96];
    if (err != ESP_OK) {
        // Nothing to go back to: stay on the new image rather than restart forever.
        snprintf(result, sizeof(result), "rollback failed (%s): %s", esp_err_to_name(err), why);
        ESP_LOGE(TAG, "%s", result);
        record_result(s_pending_from, s_pending_to, result);
        clear_pending();
        return;
    }
    snprintf(result, sizeof(result), "rolled back: %s", why);
    record_result(s_pending_from, s_pending_to, result);
    // Never installed automatically again; the owner can still install it from the panel.
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "bad", s_pending_to);
        nvs_commit(h);
        nvs_close(h);
    }
    clear_pending();
    vTaskDelay(pdMS_TO_TICKS(300)); // let the log lines out
    esp_restart();
}

// ------------------------------------------------------------------ boot and health check

void ota_boot_check(void)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    uint8_t pend = 0, boots = 0;
    nvs_get_u8(h, "pend", &pend);
    if (!pend) {
        nvs_close(h);
        return;
    }
    nvs_get_u8(h, "boots", &boots);
    get_str(h, "prev", s_pending_prev, sizeof(s_pending_prev));
    get_str(h, "from", s_pending_from, sizeof(s_pending_from));
    get_str(h, "to", s_pending_to, sizeof(s_pending_to));
    boots++;
    esp_err_t counted = nvs_set_u8(h, "boots", boots);
    if (counted == ESP_OK) {
        counted = nvs_commit(h);
    }
    nvs_close(h);

    const esp_partition_t *running = esp_ota_get_running_partition();
    if (!strcmp(running->label, s_pending_prev)) {
        // The bootloader did not start the new image (it failed its check) or it was replaced by USB.
        ESP_LOGW(TAG, "update to %s pending, but %s is running again", s_pending_to, running->label);
        record_result(s_pending_from, s_pending_to, "failed: the new image did not start");
        clear_pending();
        return;
    }
    ESP_LOGI(TAG, "new image %s on %s, boot %u of %d before it must be healthy", running_version(),
        running->label, boots, MAX_PENDING_BOOTS);
    s_pending = true;
    if (counted != ESP_OK) {
        // A boot that cannot be counted could repeat forever without reaching the limit.
        roll_back("could not count the boots of the new image");
    } else if (boots > MAX_PENDING_BOOTS) {
        char why[48];
        snprintf(why, sizeof(why), "restarted %u times", (unsigned)(boots - 1));
        roll_back(why);
    }
}

static void ui_pulse(lv_timer_t *t)
{
    (void)t;
    s_ui_pulses++;
}

// One step of the health check of a new image; runs every TICK_MS while an update is pending.
static void health_step(void)
{
    static uint32_t pulses_seen;
    int64_t now = now_us();
    if (s_wifi_since_us < 0 && wifi_is_connected()) {
        s_wifi_since_us = now;
    }
    bool ui_alive = s_ui_timer && s_ui_pulses > pulses_seen + 2; // the LVGL task runs its timers
    pulses_seen = s_ui_pulses;
    if (s_cloud_ok && ui_alive) {
        ESP_LOGI(TAG, "update %s -> %s is healthy", s_pending_from, s_pending_to);
        record_result(s_pending_from, s_pending_to, "ok");
        clear_pending();
        ui_show_notice("Firmware updated", s_pending_to, 8);
        return;
    }
    bool late_after_wifi = s_wifi_since_us >= 0 && now - s_wifi_since_us > HEALTH_AFTER_WIFI_S * 1000000LL;
    if (late_after_wifi || now > HEALTH_MAX_S * 1000000LL) {
        roll_back(!s_cloud_ok ? "no twin from the cloud in time" : "the screen stopped");
    }
}

void ota_note_cloud(void)
{
    s_cloud_ok = true;
}

void ota_note_activity(void)
{
    s_last_activity_us = now_us();
}

// ------------------------------------------------------------------ cloud requests

// The Functions base URL: the cloud the cube registered with, or the origin of the pairing URL.
static bool cloud_base(char *out, size_t cap)
{
    const app_config_t *cfg = app_config_get();
    if (cfg->cloud_url[0]) {
        strlcpy(out, cfg->cloud_url, cap);
        return true;
    }
    const char *host = strstr(cfg->pairing_url, "://");
    const char *path = host ? strchr(host + 3, '/') : NULL;
    if (!path) {
        return false;
    }
    snprintf(out, cap, "%.*s", (int)(path - cfg->pairing_url), cfg->pairing_url);
    return true;
}

static void url_encode(const char *in, char *out, size_t cap)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (; *in && o + 4 < cap; in++) {
        unsigned char ch = (unsigned char)*in;
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' ||
            ch == '.' || ch == '_' || ch == '~') {
            out[o++] = (char)ch;
        } else {
            out[o++] = '%';
            out[o++] = hex[ch >> 4];
            out[o++] = hex[ch & 15];
        }
    }
    out[o] = '\0';
}

static esp_http_client_handle_t open_get(const char *url, int *status, int64_t *length)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = CHUNK,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) {
        return NULL;
    }
    // The cube's own key, as in devices/hello; the cloud compares its hash (contracts/firmware.md).
    esp_http_client_set_header(c, "X-Cube-Key", app_config_get()->device_key);
    *status = -1;
    *length = -1;
    if (esp_http_client_open(c, 0) == ESP_OK) {
        *length = esp_http_client_fetch_headers(c);
        *status = esp_http_client_get_status_code(c);
    }
    return c;
}

static void close_http(esp_http_client_handle_t c)
{
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
}

static void copy_str(const cJSON *o, const char *key, char *dst, size_t cap)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    strlcpy(dst, cJSON_IsString(v) && v->valuestring ? v->valuestring : "", cap);
}

// One sentence from an error body {"error": "..."}, or the status code.
static void http_error(int status, const char *body, char *out, size_t cap)
{
    cJSON *j = body ? cJSON_Parse(body) : NULL;
    const cJSON *e = cJSON_GetObjectItemCaseSensitive(j, "error");
    if (status < 0) {
        strlcpy(out, "the cloud did not answer", cap);
    } else if (cJSON_IsString(e)) {
        snprintf(out, cap, "cloud HTTP %d: %s", status, e->valuestring);
    } else {
        snprintf(out, cap, "cloud HTTP %d", status);
    }
    cJSON_Delete(j);
}

static bool hex64(const char *s)
{
    if (strlen(s) != 64) {
        return false;
    }
    for (; *s; s++) {
        if (!((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'f'))) {
            return false;
        }
    }
    return true;
}

// GET /api/devices/{id}/firmware: true and *found when the cloud offers a newer release.
static bool check(bool *found, offer_t *offer, char *err, size_t err_cap)
{
    *found = false;
    char base[APP_CFG_STR], current[3 * VERSION_LEN], channel[12];
    if (!cloud_base(base, sizeof(base))) {
        strlcpy(err, "the cube has no cloud address", err_cap);
        return false;
    }
    if (!lock()) {
        strlcpy(err, "busy", err_cap);
        return false;
    }
    strlcpy(channel, s_ota.channel, sizeof(channel));
    unlock();
    url_encode(running_version(), current, sizeof(current));
    char url[512]; // base, device id and version at their longest
    snprintf(url, sizeof(url), "%s/api/devices/%s/firmware?current=%s&channel=%s", base,
        app_config_get()->registration_id, current, channel);

    int status;
    int64_t length;
    esp_http_client_handle_t c = open_get(url, &status, &length);
    if (!c) {
        strlcpy(err, "http client", err_cap);
        return false;
    }
    const int cap = 4096; // notes may arrive \u-escaped
    char *body = malloc(cap);
    int n = body && status > 0 ? esp_http_client_read_response(c, body, cap - 1) : 0;
    if (body) {
        body[n > 0 ? n : 0] = '\0';
    }
    close_http(c);
    ESP_LOGI(TAG, "check %s (%s) -> %d", running_version(), channel, status);

    bool ok = false;
    if (status == 204) {
        ok = true;
    } else if (status == 200 && body) {
        cJSON *j = cJSON_Parse(body);
        const cJSON *size = cJSON_GetObjectItemCaseSensitive(j, "size");
        copy_str(j, "version", offer->version, sizeof(offer->version));
        copy_str(j, "sha256", offer->sha256, sizeof(offer->sha256));
        copy_str(j, "notes", offer->notes, sizeof(offer->notes));
        offer->size = cJSON_IsNumber(size) ? size->valueint : 0;
        cJSON_Delete(j);
        if (offer->version[0] != 'v' || offer->size <= 0 || !hex64(offer->sha256)) {
            strlcpy(err, "the cloud's answer is incomplete", err_cap);
        } else {
            *found = ok = true;
        }
    } else {
        http_error(status, body, err, err_cap);
    }
    free(body);
    return ok;
}

static void show_progress(const char *version, int pct)
{
    char line[48];
    snprintf(line, sizeof(line), "%s - %d%%", version, pct);
    ui_show_notice("Updating...", line, 120); // waits only a moment for the screen
}

static void to_hex(const unsigned char *in, size_t n, char *out)
{
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[i * 2] = hex[in[i] >> 4];
        out[i * 2 + 1] = hex[in[i] & 15];
    }
    out[n * 2] = '\0';
}

// SHA-256 of the first `size` bytes of the partition: what was really written to flash.
static bool partition_sha(const esp_partition_t *p, int size, unsigned char *buf, char out[65])
{
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    bool ok = mbedtls_sha256_starts(&ctx, 0) == 0;
    for (int off = 0; ok && off < size; off += CHUNK) {
        int n = size - off < CHUNK ? size - off : CHUNK;
        ok = esp_partition_read(p, off, buf, n) == ESP_OK && mbedtls_sha256_update(&ctx, buf, n) == 0;
    }
    unsigned char sum[32];
    ok = ok && mbedtls_sha256_finish(&ctx, sum) == 0;
    mbedtls_sha256_free(&ctx);
    if (ok) {
        to_hex(sum, sizeof(sum), out);
    }
    return ok;
}

// Downloads the offer into the next slot, verifies it, records the pending update and restarts.
// Returns only on failure.
static void install(const offer_t *offer, char *err, size_t err_cap)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    char base[APP_CFG_STR], version[3 * VERSION_LEN], url[512];
    if (!next || !cloud_base(base, sizeof(base))) {
        strlcpy(err, next ? "the cube has no cloud address" : "no OTA slot", err_cap);
        return;
    }
    if (offer->size > (int)next->size) {
        snprintf(err, err_cap, "the image (%d bytes) does not fit %s", offer->size, next->label);
        return;
    }
    url_encode(offer->version, version, sizeof(version));
    snprintf(url, sizeof(url), "%s/api/devices/%s/firmware/%s/image", base, app_config_get()->registration_id,
        version);
    ESP_LOGI(TAG, "installing %s (%d bytes) into %s", offer->version, offer->size, next->label);
    set_state(ST_DOWNLOADING, 0, NULL);
    show_progress(offer->version, 0);

    unsigned char *buf = malloc(CHUNK);
    int status;
    int64_t length;
    esp_http_client_handle_t c = buf ? open_get(url, &status, &length) : NULL;
    if (!c) {
        strlcpy(err, buf ? "http client" : "out of memory", err_cap);
        free(buf);
        return;
    }
    esp_ota_handle_t ota = 0;
    esp_err_t e = ESP_OK;
    int total = 0, shown = 0;
    if (status != 200) {
        http_error(status, NULL, err, err_cap);
    } else if (length > 0 && length != offer->size) {
        snprintf(err, err_cap, "the cloud sends %lld bytes, expected %d", (long long)length, offer->size);
    } else if ((e = esp_ota_begin(next, OTA_WITH_SEQUENTIAL_WRITES, &ota)) != ESP_OK) {
        snprintf(err, err_cap, "cannot write %s: %s", next->label, esp_err_to_name(e));
        ota = 0;
    } else {
        while (total < offer->size) {
            int n = esp_http_client_read(c, (char *)buf, CHUNK);
            if (n <= 0) {
                snprintf(err, err_cap, "download stopped at %d of %d bytes", total, offer->size);
                break;
            }
            if (total + n > offer->size) {
                strlcpy(err, "the cloud sent more than announced", err_cap);
                break;
            }
            if ((e = esp_ota_write(ota, buf, n)) != ESP_OK) {
                snprintf(err, err_cap, "flash write: %s", esp_err_to_name(e));
                break;
            }
            total += n;
            int pct = (int)((int64_t)total * 100 / offer->size);
            set_state(ST_DOWNLOADING, pct, NULL);
            if (pct >= shown + 10) {
                shown = pct - pct % 10;
                show_progress(offer->version, shown);
            }
        }
    }
    close_http(c);
    if (total != offer->size) {
        if (ota) {
            esp_ota_abort(ota);
        }
        free(buf);
        return;
    }
    if ((e = esp_ota_end(ota)) != ESP_OK) {
        snprintf(err, err_cap, "the image is not valid: %s", esp_err_to_name(e));
        free(buf);
        return;
    }
    char sha[65];
    bool hashed = partition_sha(next, offer->size, buf, sha);
    free(buf);
    if (!hashed || strcmp(sha, offer->sha256) != 0) {
        snprintf(err, err_cap, "SHA-256 mismatch - the image was not used");
        ESP_LOGE(
            TAG, "SHA-256 of %s is %s, the release says %s", next->label, hashed ? sha : "?", offer->sha256);
        return;
    }
    esp_app_desc_t desc;
    memset(&desc, 0, sizeof(desc));
    if (esp_ota_get_partition_description(next, &desc) != ESP_OK ||
        strcmp(desc.version, offer->version) != 0) {
        // It would report the wrong version and be offered the same update every night.
        snprintf(err, err_cap, "the image calls itself %.31s, not %s", desc.version, offer->version);
        return;
    }

    // Recorded before switching, so even a first boot that crashes at once is counted. `pend` is
    // written only after everything it refers to is stored; no slot is selected on any error.
    nvs_handle_t h;
    e = nvs_open(NS, NVS_READWRITE, &h);
    if (e == ESP_OK) {
        e = nvs_set_str(h, "prev", running->label);
        e = e == ESP_OK ? nvs_set_str(h, "from", running_version()) : e;
        e = e == ESP_OK ? nvs_set_str(h, "to", offer->version) : e;
        e = e == ESP_OK ? nvs_set_u8(h, "boots", 0) : e;
        e = e == ESP_OK ? nvs_commit(h) : e;
        e = e == ESP_OK ? nvs_set_u8(h, "pend", 1) : e;
        e = e == ESP_OK ? nvs_commit(h) : e;
        nvs_close(h);
    }
    if (e != ESP_OK) {
        clear_pending();
        snprintf(err, err_cap, "cannot save the rollback record: %s", esp_err_to_name(e));
        return;
    }
    if ((e = esp_ota_set_boot_partition(next)) != ESP_OK) {
        clear_pending();
        snprintf(err, err_cap, "cannot select %s: %s", next->label, esp_err_to_name(e));
        return;
    }
    ESP_LOGW(TAG, "%s written to %s and verified; restarting into it", offer->version, next->label);
    set_state(ST_RESTARTING, 100, NULL);
    ui_show_notice("Updating...", "restarting", 10);
    vTaskDelay(pdMS_TO_TICKS(1500)); // the panel's next poll sees "restarting"
    esp_restart();
}

// ------------------------------------------------------------------ worker

// The night of the last automatic attempt, as year * 1000 + day of the year.
static int night_id(void)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    return (tm.tm_year + 1900) * 1000 + tm.tm_yday;
}

static void mark_night_done(void)
{
    s_night_done = night_id();
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i32(h, "n_day", s_night_done);
        nvs_commit(h);
        nvs_close(h);
    }
}

static bool quiet_now(void)
{
    if (s_last_activity_us && now_us() - s_last_activity_us < QUIET_S * 1000000LL) {
        return false;
    }
    if (bsp_display_lock(100) != ESP_OK) {
        return false; // a busy screen is not a quiet one
    }
    uint32_t idle_ms = lv_display_get_inactive_time(NULL);
    bsp_display_unlock();
    return idle_ms >= QUIET_S * 1000U;
}

static void worker(void *arg)
{
    job_t job = (job_t)(intptr_t)arg;
    char err[96] = "";
    bool found = false;
    offer_t offer;
    memset(&offer, 0, sizeof(offer));

    if (job == JOB_INSTALL) {
        if (lock()) {
            found = s_ota.have_offer;
            offer = s_ota.offer;
            unlock();
        }
    } else {
        set_state(ST_CHECKING, 0, NULL);
        bool ok = check(&found, &offer, err, sizeof(err));
        if (lock()) {
            s_ota.have_offer = found;
            if (found) {
                s_ota.offer = offer;
            }
            s_ota.state = !ok ? ST_ERROR : found ? ST_AVAILABLE : ST_UP_TO_DATE;
            strlcpy(s_ota.error, err, sizeof(s_ota.error));
            unlock();
        }
        if (job == JOB_AUTO) {
            char bad[VERSION_LEN] = "";
            nvs_handle_t h;
            if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
                get_str(h, "bad", bad, sizeof(bad));
                nvs_close(h);
            }
            if (!ok) {
                s_night_retry_us = now_us() + RETRY_S * 1000000LL;
            } else if (found && !quiet_now()) {
                ESP_LOGI(TAG, "%s available; someone is at the cube, not installing now", offer.version);
                s_night_retry_us = now_us() + RETRY_S * 1000000LL;
                found = false;
            } else {
                mark_night_done(); // in NVS: once a night, whatever the install and a rollback do
                if (found && !strcmp(offer.version, bad)) {
                    ESP_LOGW(
                        TAG, "%s was rolled back before; not installing it automatically", offer.version);
                    found = false;
                }
            }
        }
    }

    if (found && job != JOB_CHECK) {
        install(&offer, err, sizeof(err)); // returns only on failure
        ESP_LOGE(TAG, "update to %s failed: %s", offer.version, err);
        record_result(running_version(), offer.version, err);
        set_state(ST_ERROR, 0, err);
        ui_show_notice("Update failed", err, 15);
    }
    if (lock()) {
        s_ota.busy = false;
        unlock();
    }
    vTaskDelete(NULL);
}

static bool start_job(job_t job)
{
    if (!lock()) {
        return false;
    }
    bool started = false;
    if (!s_ota.busy && !s_pending) {
        s_ota.busy = true;
        // Internal RAM on purpose: flash writes run with the cache off, when PSRAM is out of reach.
        started = xTaskCreate(worker, "ota", WORKER_STACK, (void *)(intptr_t)job, 4, NULL) == pdPASS;
        s_ota.busy = started;
    }
    unlock();
    return started;
}

// Once a minute: inside the night window, with auto-update on, check once.
static void night_step(void)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    bool on = false;
    if (lock()) {
        on = s_ota.auto_update && !s_ota.busy;
        unlock();
    }
    if (!on || s_pending || tm.tm_year < 125 || night_id() == s_night_done ||
        tm.tm_hour < CONFIG_CUBE_UPDATE_WINDOW_START || tm.tm_hour >= CONFIG_CUBE_UPDATE_WINDOW_END ||
        now_us() < s_night_retry_us || !wifi_is_connected()) {
        return;
    }
    if (s_last_activity_us && now_us() - s_last_activity_us < QUIET_S * 1000000LL) {
        return;
    }
    ESP_LOGI(TAG, "nightly update check");
    start_job(JOB_AUTO);
}

static void sched_task(void *arg)
{
    (void)arg;
    for (int tick = 1;; tick++) {
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
        if (s_pending) {
            health_step();
        } else if (tick % NIGHT_EVERY_TICKS == 0) {
            night_step();
        }
    }
}

// ------------------------------------------------------------------ settings

static void load_settings(void)
{
    s_ota.auto_update = true; // default on
    strlcpy(s_ota.channel, "prerelease", sizeof(s_ota.channel)); // every release is one while below 1.0
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    uint8_t a = 1;
    if (nvs_get_u8(h, "auto", &a) == ESP_OK) {
        s_ota.auto_update = a != 0;
    }
    char ch[12];
    get_str(h, "chan", ch, sizeof(ch));
    if (!strcmp(ch, "stable") || !strcmp(ch, "prerelease")) {
        strlcpy(s_ota.channel, ch, sizeof(s_ota.channel));
    }
    nvs_get_i32(h, "n_day", &s_night_done); // survives the restart of an update and a rollback
    nvs_close(h);
}

// Both values in one commit.
static esp_err_t save_settings(bool auto_update, const char *channel)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(h, "auto", auto_update ? 1 : 0);
    if (err == ESP_OK) {
        err = nvs_set_str(h, "chan", channel);
    }
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

// ------------------------------------------------------------------ web panel

static cJSON *last_update_json(void)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        return cJSON_CreateNull();
    }
    char from[VERSION_LEN], to[VERSION_LEN], res[96];
    int64_t at = 0;
    get_str(h, "l_from", from, sizeof(from));
    get_str(h, "l_to", to, sizeof(to));
    get_str(h, "l_res", res, sizeof(res));
    nvs_get_i64(h, "l_at", &at);
    nvs_close(h);
    if (!res[0]) {
        return cJSON_CreateNull();
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "from", from);
    cJSON_AddStringToObject(o, "to", to);
    cJSON_AddStringToObject(o, "result", res);
    char iso[24] = "";
    time_t t = (time_t)at;
    struct tm tm;
    if (at > 1700000000 && gmtime_r(&t, &tm)) { // a result written before the clock was set has no time
        strftime(iso, sizeof(iso), "%Y-%m-%dT%H:%M:%SZ", &tm);
    }
    cJSON_AddStringToObject(o, "at", iso);
    return o;
}

void ota_status_json(cJSON *status)
{
    cJSON_AddItemToObject(status, "lastUpdate", last_update_json());
}

static esp_err_t firmware_get(httpd_req_t *req)
{
    if (!webpanel_guard(req)) {
        return ESP_OK;
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "version", running_version());
    cJSON_AddStringToObject(o, "partition", esp_ota_get_running_partition()->label);
    cJSON_AddBoolToObject(o, "pending", s_pending);
    if (!lock()) {
        cJSON_Delete(o);
        return webpanel_send_error(req, "503 Service Unavailable", "busy - try again");
    }
    cJSON_AddBoolToObject(o, "autoUpdate", s_ota.auto_update);
    cJSON_AddStringToObject(o, "channel", s_ota.channel);
    cJSON_AddStringToObject(o, "state", STATE_NAMES[s_ota.state]);
    cJSON_AddNumberToObject(o, "progress", s_ota.progress);
    cJSON_AddStringToObject(o, "error", s_ota.error);
    if (s_ota.have_offer) {
        cJSON *a = cJSON_AddObjectToObject(o, "available");
        cJSON_AddStringToObject(a, "version", s_ota.offer.version);
        cJSON_AddNumberToObject(a, "size", s_ota.offer.size);
        cJSON_AddStringToObject(a, "notes", s_ota.offer.notes);
    } else {
        cJSON_AddNullToObject(o, "available");
    }
    unlock();
    cJSON_AddItemToObject(o, "lastUpdate", last_update_json());
    return webpanel_send_json(req, "200 OK", o);
}

static esp_err_t firmware_check_post(httpd_req_t *req)
{
    if (!webpanel_guard(req)) {
        return ESP_OK;
    }
    if (s_pending) {
        return webpanel_send_error(
            req, "409 Conflict", "the new firmware is still being checked - wait a few minutes");
    }
    if (!start_job(JOB_CHECK)) {
        return webpanel_send_error(req, "409 Conflict", "an update check or install is already running");
    }
    return webpanel_send_json(req, "202 Accepted", cJSON_CreateObject());
}

static esp_err_t firmware_install_post(httpd_req_t *req)
{
    if (!webpanel_guard(req)) {
        return ESP_OK;
    }
    cJSON *in = webpanel_read_json(req);
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(in, "version");
    bool matches = false;
    if (cJSON_IsString(v) && lock()) {
        matches = s_ota.have_offer && !s_ota.busy && !strcmp(v->valuestring, s_ota.offer.version);
        unlock();
    }
    cJSON_Delete(in);
    if (!matches) {
        return webpanel_send_error(req, "409 Conflict", "check for an update first");
    }
    if (!start_job(JOB_INSTALL)) {
        return webpanel_send_error(req, "409 Conflict", "an update check or install is already running");
    }
    return webpanel_send_json(req, "202 Accepted", cJSON_CreateObject());
}

static esp_err_t firmware_settings_post(httpd_req_t *req)
{
    if (!webpanel_guard(req)) {
        return ESP_OK;
    }
    cJSON *in = webpanel_read_json(req);
    if (!in) {
        return webpanel_send_error(req, "400 Bad Request", "expected JSON");
    }
    // Both fields are checked before anything is saved.
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(in, "autoUpdate");
    const cJSON *ch = cJSON_GetObjectItemCaseSensitive(in, "channel");
    if (a && !cJSON_IsBool(a)) {
        cJSON_Delete(in);
        return webpanel_send_error(req, "400 Bad Request", "autoUpdate must be true or false");
    }
    if (ch &&
        (!cJSON_IsString(ch) ||
            (strcmp(ch->valuestring, "stable") && strcmp(ch->valuestring, "prerelease")))) {
        cJSON_Delete(in);
        return webpanel_send_error(req, "400 Bad Request", "channel must be stable or prerelease");
    }
    if (!lock()) {
        cJSON_Delete(in);
        return webpanel_send_error(req, "503 Service Unavailable", "busy - try again");
    }
    if (s_ota.busy) {
        // A running job works with the settings it started with; its result must not outlive them.
        unlock();
        cJSON_Delete(in);
        return webpanel_send_error(
            req, "409 Conflict", "an update check or install is running - try again when it ends");
    }
    bool auto_update = a ? cJSON_IsTrue(a) : s_ota.auto_update;
    char channel[12];
    strlcpy(channel, ch ? ch->valuestring : s_ota.channel, sizeof(channel));
    cJSON_Delete(in);
    esp_err_t err = save_settings(auto_update, channel);
    if (err == ESP_OK) {
        if (strcmp(channel, s_ota.channel) != 0) {
            s_ota.have_offer = false; // the offer belonged to the other channel
            s_ota.state = ST_IDLE;
        }
        s_ota.auto_update = auto_update;
        strlcpy(s_ota.channel, channel, sizeof(s_ota.channel));
    }
    unlock();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "update settings not saved: %s", esp_err_to_name(err));
        return webpanel_send_error(req, "500 Internal Server Error", "could not save the settings");
    }
    ESP_LOGI(TAG, "auto-update %s, channel %s", auto_update ? "on" : "off", channel);
    return webpanel_send_json(req, "200 OK", cJSON_CreateObject());
}

// ------------------------------------------------------------------ start

void ota_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    load_settings();
    const esp_partition_t *running = esp_ota_get_running_partition();
    ESP_LOGI(TAG, "firmware %s on %s; auto-update %s, channel %s", running_version(), running->label,
        s_ota.auto_update ? "on" : "off", s_ota.channel);
    setenv("TZ", CONFIG_CUBE_UPDATE_TZ, 1); // the night window is local time
    tzset();

    static const httpd_uri_t routes[] = {
        {.uri = "/api/firmware", .method = HTTP_GET, .handler = firmware_get},
        {.uri = "/api/firmware/check", .method = HTTP_POST, .handler = firmware_check_post},
        {.uri = "/api/firmware/install", .method = HTTP_POST, .handler = firmware_install_post},
        {.uri = "/api/firmware/settings", .method = HTTP_POST, .handler = firmware_settings_post},
    };
    webpanel_add_routes(routes, sizeof(routes) / sizeof(routes[0]));

    if (s_pending) {
        // Proof that the LVGL task runs: a timer of our own, like ui/liveness.c. A screen that
        // cannot be locked for 5 s is stuck; the check then fails and rolls back.
        if (bsp_display_lock(5000) == ESP_OK) {
            lv_timer_create(ui_pulse, 500, NULL);
            bsp_display_unlock();
            s_ui_timer = true;
        }
    }
    // Static and in internal RAM, like the UI watchdog: the health check of a new image must not
    // depend on free heap, and it may roll back, which writes NVS and the OTA data partition.
    static StaticTask_t tcb;
    static StackType_t stack[SCHED_STACK];
    if (!xTaskCreateStatic(sched_task, "ota_sched", SCHED_STACK, NULL, 2, stack, &tcb) && s_pending) {
        roll_back("the health check could not start");
    }
}
