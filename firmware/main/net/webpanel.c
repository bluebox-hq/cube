#include "net/webpanel.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"
#include "mbedtls/pkcs5.h"

#include "app_config.h"
#include "hw/leds.h"
#include "hw/motion.h"
#include "hw/sound.h"
#include "ui/rotate.h"
#include "net/cloud.h"
#include "net/logbuf.h"
#include "net/wifi.h"
#include "ui/ui.h"

static const char *TAG = "panel";

// net/webpanel.html, embedded by main/CMakeLists.txt (EMBED_TXTFILES, NUL terminated).
extern const char PAGE[] asm("_binary_webpanel_html_start");

#define PBKDF2_ITERATIONS 10000
#define MIN_PASSWORD 8
#define SESSIONS 4
#define SESSION_S (12 * 3600)
#define SETUP_CODE_S 300
#define MAX_FAILURES 5
#define LOCKOUT_S 60
#define LOG_CHUNK 8192

static httpd_handle_t s_httpd;
static webpanel_status_fn s_status_fn;
static webpanel_brightness_fn s_screen_fn;

static struct {
    char token[33];
    int64_t expires_s;
} s_sessions[SESSIONS];

static char s_setup_code[7];
static int64_t s_setup_expires_s;
static int s_failures;
static int64_t s_locked_until_s;

static int64_t now_s(void)
{
    return esp_timer_get_time() / 1000000;
}

static bool same(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b;
    unsigned char d = 0;
    for (size_t i = 0; i < n; i++) {
        d |= x[i] ^ y[i];
    }
    return d == 0;
}

// ------------------------------------------------------------------ password record

static bool derive(
    const char *password, const unsigned char *salt, size_t salt_len, int iterations, unsigned char out[32])
{
    return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, (const unsigned char *)password, strlen(password),
               salt, salt_len, (unsigned int)iterations, 32, out) == 0;
}

static bool make_record(const char *password, char *out, size_t cap)
{
    unsigned char salt[16], hash[32];
    esp_fill_random(salt, sizeof(salt));
    if (!derive(password, salt, sizeof(salt), PBKDF2_ITERATIONS, hash)) {
        return false;
    }
    char salt64[32], hash64[48];
    size_t n1 = 0, n2 = 0;
    if (mbedtls_base64_encode((unsigned char *)salt64, sizeof(salt64), &n1, salt, sizeof(salt)) ||
        mbedtls_base64_encode((unsigned char *)hash64, sizeof(hash64), &n2, hash, sizeof(hash))) {
        return false;
    }
    salt64[n1] = hash64[n2] = '\0';
    snprintf(out, cap, "pbkdf2$%d$%s$%s", PBKDF2_ITERATIONS, salt64, hash64);
    return true;
}

static bool check_password(const char *password)
{
    char rec[sizeof(app_config_get()->panel_pw)];
    strlcpy(rec, app_config_get()->panel_pw, sizeof(rec));
    char *iter = strchr(rec, '$');
    char *salt64 = iter ? strchr(iter + 1, '$') : NULL;
    char *hash64 = salt64 ? strchr(salt64 + 1, '$') : NULL;
    if (strncmp(rec, "pbkdf2$", 7) != 0 || !hash64) {
        return false;
    }
    *salt64++ = '\0';
    *hash64++ = '\0';
    unsigned char salt[24], want[40], got[32];
    size_t salt_len = 0, want_len = 0;
    if (mbedtls_base64_decode(salt, sizeof(salt), &salt_len, (unsigned char *)salt64, strlen(salt64)) ||
        mbedtls_base64_decode(want, sizeof(want), &want_len, (unsigned char *)hash64, strlen(hash64)) ||
        want_len != sizeof(got)) {
        return false;
    }
    int iterations = atoi(iter + 1);
    return iterations > 0 && derive(password, salt, salt_len, iterations, got) &&
        same(got, want, sizeof(got));
}

static bool password_set(void)
{
    return app_config_get()->panel_pw[0] != '\0';
}

// ------------------------------------------------------------------ sessions

static const char *new_session(void)
{
    int slot = 0;
    for (int i = 1; i < SESSIONS; i++) {
        if (s_sessions[i].expires_s < s_sessions[slot].expires_s) {
            slot = i; // free or oldest
        }
    }
    uint8_t raw[16];
    esp_fill_random(raw, sizeof(raw));
    for (int i = 0; i < 16; i++) {
        snprintf(&s_sessions[slot].token[i * 2], 3, "%02x", raw[i]);
    }
    s_sessions[slot].expires_s = now_s() + SESSION_S;
    return s_sessions[slot].token;
}

static void end_sessions(void)
{
    memset(s_sessions, 0, sizeof(s_sessions));
}

static int find_session(httpd_req_t *req)
{
    char token[40];
    size_t len = sizeof(token);
    if (httpd_req_get_cookie_val(req, "bbs", token, &len) != ESP_OK || strlen(token) != 32) {
        return -1;
    }
    for (int i = 0; i < SESSIONS; i++) {
        if (s_sessions[i].expires_s > now_s() && same(s_sessions[i].token, token, 32)) {
            return i;
        }
    }
    return -1;
}

// ------------------------------------------------------------------ HTTP helpers

static esp_err_t send_json(httpd_req_t *req, const char *status, cJSON *o)
{
    char *json = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_send(req, json ? json : "{}", HTTPD_RESP_USE_STRLEN);
    cJSON_free(json);
    return err;
}

static esp_err_t send_error(httpd_req_t *req, const char *status, const char *message)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "error", message);
    return send_json(req, status, o);
}

static esp_err_t send_session_cookie(httpd_req_t *req, const char *token)
{
    static char cookie[96]; // must outlive the call: httpd keeps a pointer until the response is sent
    snprintf(
        cookie, sizeof(cookie), "bbs=%s; Path=/; HttpOnly; SameSite=Strict; Max-Age=%d", token, SESSION_S);
    return httpd_resp_set_hdr(req, "Set-Cookie", cookie);
}

// Every API call must carry X-Cube: 1. A page on another site cannot add that
// header without a CORS preflight, which this server never answers.
static bool from_panel(httpd_req_t *req)
{
    char v[4];
    return httpd_req_get_hdr_value_str(req, "X-Cube", v, sizeof(v)) == ESP_OK && !strcmp(v, "1");
}

static cJSON *read_json(httpd_req_t *req)
{
    char body[512];
    if (req->content_len <= 0 || req->content_len >= (int)sizeof(body)) {
        return NULL;
    }
    int total = 0;
    while (total < req->content_len) {
        int n = httpd_req_recv(req, body + total, req->content_len - total);
        if (n <= 0) {
            return NULL;
        }
        total += n;
    }
    body[total] = '\0';
    return cJSON_Parse(body);
}

static const char *str(const cJSON *o, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

// Rejects the request unless it comes from the panel and, if `auth`, from a signed-in session.
static bool guard(httpd_req_t *req, bool auth)
{
    if (!from_panel(req)) {
        send_error(req, "403 Forbidden", "missing X-Cube header");
        return false;
    }
    if (auth && find_session(req) < 0) {
        send_error(req, "401 Unauthorized", "sign in first");
        return false;
    }
    return true;
}

static void restart_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
}

static void restart_soon(void)
{
    ESP_LOGW(TAG, "restart requested from the web panel");
    xTaskCreate(restart_task, "restart", 2048, NULL, 5, NULL);
}

// ------------------------------------------------------------------ handlers

static esp_err_t page_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
    httpd_resp_set_hdr(req, "Content-Security-Policy",
        "default-src 'self'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; frame-ancestors 'none'");
    return httpd_resp_send(req, PAGE, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t session_get(httpd_req_t *req)
{
    if (!guard(req, false)) {
        return ESP_OK;
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "passwordSet", password_set());
    cJSON_AddBoolToObject(o, "signedIn", find_session(req) >= 0);
    return send_json(req, "200 OK", o);
}

static esp_err_t setup_code_post(httpd_req_t *req)
{
    if (!guard(req, false)) {
        return ESP_OK;
    }
    if (password_set()) {
        return send_error(req, "409 Conflict", "a password is already set");
    }
    snprintf(s_setup_code, sizeof(s_setup_code), "%06lu", (unsigned long)(esp_random() % 1000000));
    s_setup_expires_s = now_s() + SETUP_CODE_S;
    char shown[8];
    snprintf(shown, sizeof(shown), "%.3s %.3s", s_setup_code, s_setup_code + 3);
    if (!ui_show_notice("Web panel code", shown, SETUP_CODE_S)) {
        // The screen did not take the lock in time: it is frozen. Answer instead of hanging the
        // HTTP task (which serves every other request too).
        s_setup_code[0] = '\0';
        return send_error(req, "503 Service Unavailable", "screen busy - the cube's display is stuck");
    }
    ESP_LOGI(TAG, "setup code shown on the screen");
    return send_json(req, "200 OK", cJSON_CreateObject());
}

static esp_err_t setup_post(httpd_req_t *req)
{
    if (!guard(req, false)) {
        return ESP_OK;
    }
    cJSON *in = read_json(req);
    const char *code = str(in, "code");
    const char *pw = str(in, "password");
    esp_err_t err;
    if (password_set()) {
        err = send_error(req, "409 Conflict", "a password is already set");
    } else if (!s_setup_code[0] || now_s() > s_setup_expires_s) {
        err = send_error(req, "400 Bad Request", "ask for a new code");
    } else if (!code || strlen(code) != 6 || !same(code, s_setup_code, 6)) {
        s_setup_code[0] = '\0'; // one guess per code
        ui_show_notice("Web panel code", "wrong code", 3);
        err = send_error(req, "400 Bad Request", "wrong code - ask for a new one");
    } else if (!pw || strlen(pw) < MIN_PASSWORD || strlen(pw) > 64) {
        err = send_error(req, "400 Bad Request", "the password needs 8 to 64 characters");
    } else {
        char rec[sizeof(app_config_get()->panel_pw)];
        if (!make_record(pw, rec, sizeof(rec)) || app_config_set_panel_password(rec) != ESP_OK) {
            err = send_error(req, "500 Internal Server Error", "could not save the password");
        } else {
            s_setup_code[0] = '\0';
            ui_show_notice("Web panel", "password set", 3);
            ESP_LOGI(TAG, "password set");
            send_session_cookie(req, new_session());
            err = send_json(req, "200 OK", cJSON_CreateObject());
        }
    }
    cJSON_Delete(in);
    return err;
}

static esp_err_t login_post(httpd_req_t *req)
{
    if (!guard(req, false)) {
        return ESP_OK;
    }
    if (now_s() < s_locked_until_s) {
        return send_error(req, "429 Too Many Requests", "too many attempts - wait a minute");
    }
    cJSON *in = read_json(req);
    const char *pw = str(in, "password");
    esp_err_t err;
    if (pw && password_set() && check_password(pw)) {
        s_failures = 0;
        ESP_LOGI(TAG, "signed in");
        send_session_cookie(req, new_session());
        err = send_json(req, "200 OK", cJSON_CreateObject());
    } else {
        if (++s_failures >= MAX_FAILURES) {
            s_failures = 0;
            s_locked_until_s = now_s() + LOCKOUT_S;
        }
        ESP_LOGW(TAG, "wrong password");
        err = send_error(req, "401 Unauthorized", "wrong password");
    }
    cJSON_Delete(in);
    return err;
}

static esp_err_t logout_post(httpd_req_t *req)
{
    if (!guard(req, false)) {
        return ESP_OK;
    }
    int i = find_session(req);
    if (i >= 0) {
        memset(&s_sessions[i], 0, sizeof(s_sessions[i]));
    }
    httpd_resp_set_hdr(req, "Set-Cookie", "bbs=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
    return send_json(req, "200 OK", cJSON_CreateObject());
}

static esp_err_t status_get(httpd_req_t *req)
{
    if (!guard(req, true)) {
        return ESP_OK;
    }
    const app_config_t *cfg = app_config_get();
    char ip[16];
    wifi_ip(ip, sizeof(ip));
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "uptimeS", (double)now_s());
    cJSON_AddNumberToObject(o, "heapFree", (double)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    cJSON_AddNumberToObject(o, "psramFree", (double)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    cJSON_AddStringToObject(o, "ip", ip);
    cJSON_AddNumberToObject(o, "rssi", wifi_rssi());
    cJSON_AddStringToObject(o, "ssid", cfg->wifi_ssid);
    cJSON_AddStringToObject(o, "deviceId", cfg->registration_id);
    cJSON_AddStringToObject(o, "hub", cfg->assigned_hub);
    cJSON_AddStringToObject(o, "cloud", cfg->cloud_url);
    char base[160];
    if (cloud_base_url(base, sizeof(base)) && strlen(base) + sizeof("/api/pair") <= sizeof(base)) {
        // The cloud's pairing page (behind the owner's sign-in): Claude Code token, pairing, Bluebox setup.
        strcat(base, "/api/pair");
        cJSON_AddStringToObject(o, "pairingPage", base);
    }
    cJSON_AddNumberToObject(o, "rotation", cfg->display_rotation);
    cJSON_AddNumberToObject(o, "autoRotate", cfg->auto_rotate);
    cJSON_AddBoolToObject(o, "uprightLearned", cfg->rotation_ref >= 0);
    cJSON_AddNumberToObject(o, "sound", cfg->sound_level);
    cJSON *set = cJSON_AddObjectToObject(o, "settings");
    if (set) {
        cJSON_AddBoolToObject(set, "carousel", cfg->carousel != 0);
        cJSON_AddNumberToObject(set, "carouselSeconds", cfg->carousel_s);
        cJSON_AddNumberToObject(set, "sleepMinutes", cfg->sleep_min); // 0 = never
        cJSON_AddBoolToObject(set, "wakeOnEvent", cfg->wake_on_event != 0);
        cJSON_AddBoolToObject(set, "talkOnPickup", cfg->talk_on_pickup != 0);
        cJSON_AddNumberToObject(set, "ledBrightness", cfg->led_max);
        cJSON_AddNumberToObject(set, "screenBrightness", cfg->screen_brightness);
        cJSON_AddStringToObject(set, "ownerName", cfg->owner_name);
    }
    if (s_status_fn) {
        s_status_fn(o);
    }
    return send_json(req, "200 OK", o);
}

static esp_err_t logs_get(httpd_req_t *req)
{
    if (!guard(req, true)) {
        return ESP_OK;
    }
    uint32_t since = 0;
    char q[32], v[16];
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK &&
        httpd_query_key_value(q, "since", v, sizeof(v)) == ESP_OK) {
        since = (uint32_t)strtoul(v, NULL, 10);
    }
    char *text = heap_caps_malloc(LOG_CHUNK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!text) {
        return send_error(req, "500 Internal Server Error", "out of memory");
    }
    uint32_t next = logbuf_read(since, text, LOG_CHUNK);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "next", next);
    cJSON_AddStringToObject(o, "text", text);
    free(text);
    return send_json(req, "200 OK", o);
}

static esp_err_t settings_post(httpd_req_t *req)
{
    if (!guard(req, true)) {
        return ESP_OK;
    }
    cJSON *in = read_json(req);
    if (!in) {
        return send_error(req, "400 Bad Request", "expected JSON");
    }
    const app_config_t *cfg = app_config_get();
    bool changed = false;
    esp_err_t saved = ESP_OK;
    const cJSON *rot = cJSON_GetObjectItemCaseSensitive(in, "rotation");
    if (rot &&
        (!cJSON_IsNumber(rot) || rot->valuedouble != (double)rot->valueint || rot->valueint < 0 ||
            rot->valueint > 3)) {
        cJSON_Delete(in);
        return send_error(req, "400 Bad Request", "rotation must be 0, 1, 2 or 3");
    }
    // Every value is checked before anything is saved, so a bad field never leaves part of a request stored.
    // The boot sound level applies at once, without a restart.
    const cJSON *snd = cJSON_GetObjectItemCaseSensitive(in, "sound");
    if (snd &&
        (!cJSON_IsNumber(snd) || snd->valuedouble != (double)snd->valueint || snd->valueint < 0 ||
            snd->valueint > 2)) {
        cJSON_Delete(in);
        return send_error(req, "400 Bad Request", "sound must be 0 (off), 1 (low) or 2 (medium)");
    }
    const cJSON *ar = cJSON_GetObjectItemCaseSensitive(in, "autoRotate");
    if (ar &&
        (!cJSON_IsNumber(ar) || ar->valuedouble != (double)ar->valueint || ar->valueint < 0 ||
            ar->valueint > 2)) {
        cJSON_Delete(in);
        return send_error(
            req, "400 Bad Request", "autoRotate must be 0 (fixed), 1 (gravity) or 2 (mirrored)");
    }
    // Screen behaviour. The UI reads these from the config on its own timer, so saving is all it takes:
    // nothing here waits for the display.
    const cJSON *car = cJSON_GetObjectItemCaseSensitive(in, "carousel");
    if (car && !cJSON_IsBool(car)) {
        cJSON_Delete(in);
        return send_error(req, "400 Bad Request", "carousel must be true or false");
    }
    const cJSON *car_s = cJSON_GetObjectItemCaseSensitive(in, "carouselSeconds");
    if (car_s &&
        (!cJSON_IsNumber(car_s) || car_s->valuedouble != (double)car_s->valueint ||
            !app_config_valid_carousel_s(car_s->valueint))) {
        cJSON_Delete(in);
        return send_error(req, "400 Bad Request", "carouselSeconds must be 6, 8 or 12");
    }
    const cJSON *slp = cJSON_GetObjectItemCaseSensitive(in, "sleepMinutes");
    if (slp &&
        (!cJSON_IsNumber(slp) || slp->valuedouble != (double)slp->valueint ||
            !app_config_valid_sleep_min(slp->valueint))) {
        cJSON_Delete(in);
        return send_error(req, "400 Bad Request", "sleepMinutes must be 5, 15, 30 or 0 (never)");
    }
    const cJSON *wake = cJSON_GetObjectItemCaseSensitive(in, "wakeOnEvent");
    if (wake && !cJSON_IsBool(wake)) {
        cJSON_Delete(in);
        return send_error(req, "400 Bad Request", "wakeOnEvent must be true or false");
    }
    const cJSON *talk = cJSON_GetObjectItemCaseSensitive(in, "talkOnPickup");
    if (talk && !cJSON_IsBool(talk)) {
        cJSON_Delete(in);
        return send_error(req, "400 Bad Request", "talkOnPickup must be true or false");
    }
    const cJSON *led = cJSON_GetObjectItemCaseSensitive(in, "ledBrightness");
    if (led &&
        (!cJSON_IsNumber(led) || led->valuedouble != (double)led->valueint ||
            led->valueint < APP_CFG_LED_MAX_MIN || led->valueint > APP_CFG_LED_MAX_MAX)) {
        cJSON_Delete(in);
        return send_error(req, "400 Bad Request", "ledBrightness must be 5 to 60");
    }
    const cJSON *scr = cJSON_GetObjectItemCaseSensitive(in, "screenBrightness");
    if (scr &&
        (!cJSON_IsNumber(scr) || scr->valuedouble != (double)scr->valueint ||
            scr->valueint < APP_CFG_SCREEN_MIN || scr->valueint > APP_CFG_SCREEN_MAX)) {
        cJSON_Delete(in);
        return send_error(req, "400 Bad Request", "screenBrightness must be 10 to 100");
    }
    // The owner's name greets at the next start-up ("Hi, <name>!"); "" = "Hi there!".
    const cJSON *owner = cJSON_GetObjectItemCaseSensitive(in, "ownerName");
    char owner_name[APP_CFG_NAME];
    if (owner && (!cJSON_IsString(owner) || !app_config_clean_owner_name(owner->valuestring, owner_name))) {
        cJSON_Delete(in);
        return send_error(req, "400 Bad Request",
            "ownerName: up to 16 letters (Polish ones too), digits, spaces or punctuation");
    }
    // Rotation applies at once, without a restart. Setting it also marks the cube's current pose as
    // upright for auto-rotation (if the screen is standing), so set it while the cube stands.
    // Everything is saved first and the screen asked to turn last: ui_set_rotation() only leaves a
    // request for the LVGL task, so this handler never waits for the screen (a stuck screen must not
    // keep "Fixed" from being saved).
    bool rotation_changed = false;
    bool turn = false;
    if (rot) {
        if (rot->valueint != cfg->display_rotation) {
            saved = app_config_set_display_rotation(rot->valueint);
            rotation_changed = saved == ESP_OK;
        }
        int quarter = motion_gravity_quarter();
        if (saved == ESP_OK && quarter >= 0 && quarter != cfg->rotation_ref) {
            saved = app_config_set_rotation_ref(quarter);
            rotation_changed = rotation_changed || saved == ESP_OK;
        }
        turn = saved == ESP_OK;
    }
    if (saved == ESP_OK && ar && ar->valueint != cfg->auto_rotate) {
        saved = app_config_set_auto_rotate(ar->valueint);
        rotation_changed = rotation_changed || saved == ESP_OK;
        turn = turn || (saved == ESP_OK && ar->valueint == 0); // back to the fixed rotation
    }
    if (turn) {
        ui_set_rotation(cfg->display_rotation);
    }
    bool sound_changed = false;
    if (saved == ESP_OK && snd && snd->valueint != cfg->sound_level) {
        saved = app_config_set_sound_level(snd->valueint);
        sound_changed = saved == ESP_OK;
    }
    bool pickup_changed = false;
    bool screen_changed = false;
    if (saved == ESP_OK && car && cJSON_IsTrue(car) != (cfg->carousel != 0)) {
        saved = app_config_set_carousel(cJSON_IsTrue(car) ? 1 : 0);
        screen_changed = saved == ESP_OK;
    }
    if (saved == ESP_OK && car_s && car_s->valueint != cfg->carousel_s) {
        saved = app_config_set_carousel_s(car_s->valueint);
        screen_changed = screen_changed || saved == ESP_OK;
    }
    if (saved == ESP_OK && slp && slp->valueint != cfg->sleep_min) {
        saved = app_config_set_sleep_min(slp->valueint);
        screen_changed = screen_changed || saved == ESP_OK;
    }
    if (saved == ESP_OK && wake && cJSON_IsTrue(wake) != (cfg->wake_on_event != 0)) {
        saved = app_config_set_wake_on_event(cJSON_IsTrue(wake) ? 1 : 0);
        screen_changed = screen_changed || saved == ESP_OK;
    }
    if (saved == ESP_OK && talk && cJSON_IsTrue(talk) != (cfg->talk_on_pickup != 0)) {
        saved = app_config_set_talk_on_pickup(cJSON_IsTrue(talk) ? 1 : 0); // read at the next pick-up
        pickup_changed = saved == ESP_OK;
    }
    bool name_changed = false;
    if (saved == ESP_OK && owner && strcmp(owner_name, cfg->owner_name) != 0) {
        saved = app_config_set_owner_name(owner_name); // this HTTP task, never the LVGL task (flash)
        name_changed = saved == ESP_OK;
    }
    // Brightness applies at once; saving also ends a value being tried with the preview.
    bool light_changed = false;
    if (saved == ESP_OK && led) {
        if (led->valueint != cfg->led_max) {
            saved = app_config_set_led_max(led->valueint);
            light_changed = saved == ESP_OK;
        }
        if (saved == ESP_OK) {
            leds_set_max_brightness(cfg->led_max);
            leds_preview_max(0);
        }
    }
    if (saved == ESP_OK && scr) {
        if (scr->valueint != cfg->screen_brightness) {
            saved = app_config_set_screen_brightness(scr->valueint);
            light_changed = light_changed || saved == ESP_OK;
        }
        if (saved == ESP_OK && s_screen_fn) {
            s_screen_fn(0); // main applies the saved value
        }
    }
    const char *cloud = str(in, "cloud");
    if (saved == ESP_OK && cloud && cloud[0]) {
        saved = app_config_set_cloud_url(cloud);
        changed = true;
    }
    // Wi-Fi: a new network name, or a password sent explicitly ("" = open network).
    // Without `pass` the saved password is kept. The SSID is used exactly as typed.
    const char *ssid = str(in, "ssid");
    const char *pass = str(in, "pass");
    if (saved == ESP_OK && ssid && ssid[0] &&
        (strcmp(ssid, cfg->wifi_ssid) != 0 || (pass && strcmp(pass, cfg->wifi_pass) != 0))) {
        char keep[sizeof(cfg->wifi_pass)];
        strlcpy(keep, cfg->wifi_pass, sizeof(keep));
        saved = app_config_set_wifi(ssid, pass ? pass : keep);
        changed = true;
    }
    if (saved != ESP_OK) {
        // Earlier settings in this request may be stored; nothing restarts, so the cube keeps running as it
        // is.
        ESP_LOGE(TAG, "settings not saved: %s", esp_err_to_name(saved));
        cJSON_Delete(in);
        return send_error(
            req, "500 Internal Server Error", "could not save the settings - nothing restarted");
    }
    cJSON_Delete(in);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "restart", changed);
    cJSON_AddBoolToObject(o, "saved",
        changed || sound_changed || rotation_changed || screen_changed || pickup_changed || light_changed ||
            name_changed);
    esp_err_t err = send_json(req, "200 OK", o);
    if (changed) {
        ESP_LOGI(TAG, "settings saved");
        restart_soon();
    }
    return err;
}

static esp_err_t password_post(httpd_req_t *req)
{
    if (!guard(req, true)) {
        return ESP_OK;
    }
    cJSON *in = read_json(req);
    const char *cur = str(in, "current");
    const char *next = str(in, "next");
    esp_err_t err;
    if (!cur || !check_password(cur)) {
        err = send_error(req, "401 Unauthorized", "the current password is wrong");
    } else if (!next || strlen(next) < MIN_PASSWORD || strlen(next) > 64) {
        err = send_error(req, "400 Bad Request", "the password needs 8 to 64 characters");
    } else {
        char rec[sizeof(app_config_get()->panel_pw)];
        if (!make_record(next, rec, sizeof(rec)) || app_config_set_panel_password(rec) != ESP_OK) {
            err = send_error(req, "500 Internal Server Error", "could not save the password");
        } else {
            end_sessions(); // every browser signs in again with the new password
            ESP_LOGI(TAG, "password changed");
            send_session_cookie(req, new_session());
            err = send_json(req, "200 OK", cJSON_CreateObject());
        }
    }
    cJSON_Delete(in);
    return err;
}

static esp_err_t sound_test_post(httpd_req_t *req)
{
    if (!guard(req, true)) {
        return ESP_OK;
    }
    sound_play_boot(app_config_get()->sound_level ? app_config_get()->sound_level : SOUND_LOW);
    return send_json(req, "200 OK", cJSON_CreateObject());
}

// ------------------------------------------------------------------ LED colours (hw/leds.c)

// Order of leds_pal_t.
static const char *const PALETTE_NAMES[LEDS_PALETTE_COUNT] = {
    "blue", "white", "green", "amber", "red", "grey", "neutral"};

static bool parse_rgb(const char *s, uint8_t out[3])
{
    if (!s || s[0] != '#' || strlen(s) != 7) {
        return false;
    }
    for (int i = 1; i < 7; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
            return false;
        }
    }
    unsigned long v = strtoul(s + 1, NULL, 16);
    out[0] = (uint8_t)(v >> 16);
    out[1] = (uint8_t)(v >> 8);
    out[2] = (uint8_t)v;
    return true;
}

static void add_palette(cJSON *o, const char *key, const uint8_t pal[LEDS_PALETTE_COUNT][3])
{
    cJSON *p = cJSON_AddObjectToObject(o, key);
    for (int i = 0; p && i < LEDS_PALETTE_COUNT; i++) {
        char hex[8];
        snprintf(hex, sizeof(hex), "#%02x%02x%02x", pal[i][0], pal[i][1], pal[i][2]);
        cJSON_AddStringToObject(p, PALETTE_NAMES[i], hex);
    }
}

static esp_err_t send_palette(httpd_req_t *req)
{
    cJSON *o = cJSON_CreateObject();
    add_palette(o, "palette", app_config_get()->led_palette);
    add_palette(o, "defaults", app_config_led_palette_default);
    return send_json(req, "200 OK", o);
}

static esp_err_t palette_get(httpd_req_t *req)
{
    if (!guard(req, true)) {
        return ESP_OK;
    }
    return send_palette(req);
}

// {"palette": {"red": "#ff0000", ...}} stores the colours given (others stay); {"reset": true} goes back to
// the defaults. Either ends a preview, so the rings show the state in the new colours.
static esp_err_t palette_put(httpd_req_t *req)
{
    if (!guard(req, true)) {
        return ESP_OK;
    }
    cJSON *in = read_json(req);
    if (!in) {
        return send_error(req, "400 Bad Request", "expected JSON");
    }
    esp_err_t saved;
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in, "reset"))) {
        saved = app_config_reset_led_palette();
    } else {
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(in, "palette");
        if (!cJSON_IsObject(p)) {
            cJSON_Delete(in);
            return send_error(req, "400 Bad Request", "expected palette or reset");
        }
        uint8_t pal[LEDS_PALETTE_COUNT][3];
        memcpy(pal, app_config_get()->led_palette, sizeof(pal));
        for (int i = 0; i < LEDS_PALETTE_COUNT; i++) {
            const cJSON *v = cJSON_GetObjectItemCaseSensitive(p, PALETTE_NAMES[i]);
            if (v && !parse_rgb(cJSON_IsString(v) ? v->valuestring : NULL, pal[i])) {
                cJSON_Delete(in);
                return send_error(req, "400 Bad Request", "colours are #rrggbb");
            }
        }
        saved = app_config_set_led_palette(pal);
    }
    cJSON_Delete(in);
    if (saved != ESP_OK) {
        ESP_LOGE(TAG, "palette not saved: %s", esp_err_to_name(saved));
        return send_error(req, "500 Internal Server Error", "could not save the colours");
    }
    leds_set_palette(app_config_get()->led_palette);
    leds_preview_stop();
    ESP_LOGI(TAG, "LED colours saved");
    return send_palette(req);
}

static unsigned parse_target(const char *t)
{
    static const struct {
        const char *name;
        unsigned bits;
    } TARGETS[] = {{"all", LEDS_T_ALL}, {"rings", LEDS_T_LEFT | LEDS_T_RIGHT | LEDS_T_TOP},
        {"fields", LEDS_T_OBSERVE | LEDS_T_REPO | LEDS_T_CODING}, {"left", LEDS_T_LEFT},
        {"right", LEDS_T_RIGHT}, {"top", LEDS_T_TOP}, {"observe", LEDS_T_OBSERVE}, {"repo", LEDS_T_REPO},
        {"coding", LEDS_T_CODING}};
    for (size_t i = 0; t && i < sizeof(TARGETS) / sizeof(TARGETS[0]); i++) {
        if (!strcmp(t, TARGETS[i].name)) {
            return TARGETS[i].bits;
        }
    }
    return t ? 0 : LEDS_T_ALL;
}

static bool int_in(const cJSON *v, int lo, int hi)
{
    return cJSON_IsNumber(v) && v->valuedouble == (double)v->valueint && v->valueint >= lo &&
        v->valueint <= hi;
}

// Tries without saving, each part optional: {"rgb": "#ff0000", "level": 100, "target": "all",
// "pattern": "solid"} shows a colour, {"ledMax": 40} a brightness cap, {"screen": 60} a screen brightness.
// Ends on /api/leds/preview/stop or LEDS_PREVIEW_S after the last call.
static esp_err_t preview_post(httpd_req_t *req)
{
    if (!guard(req, true)) {
        return ESP_OK;
    }
    cJSON *in = read_json(req);
    if (!in) {
        return send_error(req, "400 Bad Request", "expected JSON");
    }
    const char *rgb = str(in, "rgb");
    const cJSON *level = cJSON_GetObjectItemCaseSensitive(in, "level");
    const cJSON *max = cJSON_GetObjectItemCaseSensitive(in, "ledMax");
    const cJSON *scr = cJSON_GetObjectItemCaseSensitive(in, "screen");
    const char *pattern = str(in, "pattern");
    unsigned targets = parse_target(str(in, "target"));
    uint8_t c[3] = {0};
    int pat = !pattern || !strcmp(pattern, "solid") ? CS_PAT_SOLID
        : !strcmp(pattern, "breathe")               ? CS_PAT_BREATHE
        : !strcmp(pattern, "pulse")                 ? CS_PAT_PULSE
        : !strcmp(pattern, "spin")                  ? CS_PAT_SPIN
                                                    : -1;
    const char *bad = NULL;
    if (rgb && !parse_rgb(rgb, c)) {
        bad = "rgb is #rrggbb";
    } else if (level && !int_in(level, 0, 100)) {
        bad = "level must be 0 to 100";
    } else if (!targets) {
        bad = "target must be all, rings, fields, left, right, top, observe, repo or coding";
    } else if (pat < 0) {
        bad = "pattern must be solid, breathe, pulse or spin";
    } else if (max && !int_in(max, APP_CFG_LED_MAX_MIN, APP_CFG_LED_MAX_MAX)) {
        bad = "ledMax must be 5 to 60";
    } else if (scr && !int_in(scr, APP_CFG_SCREEN_MIN, APP_CFG_SCREEN_MAX)) {
        bad = "screen must be 10 to 100";
    }
    if (!bad) {
        if (rgb) {
            leds_preview(c[0], c[1], c[2], level ? level->valueint : 100, targets, (cs_led_pattern_t)pat);
        }
        if (max) {
            leds_preview_max(max->valueint);
        }
        if (scr && s_screen_fn) {
            s_screen_fn(scr->valueint);
        }
    }
    cJSON_Delete(in);
    return bad ? send_error(req, "400 Bad Request", bad) : send_json(req, "200 OK", cJSON_CreateObject());
}

static esp_err_t preview_stop_post(httpd_req_t *req)
{
    if (!guard(req, true)) {
        return ESP_OK;
    }
    leds_preview_stop();
    if (s_screen_fn) {
        s_screen_fn(0);
    }
    return send_json(req, "200 OK", cJSON_CreateObject());
}

static esp_err_t restart_post(httpd_req_t *req)
{
    if (!guard(req, true)) {
        return ESP_OK;
    }
    esp_err_t err = send_json(req, "200 OK", cJSON_CreateObject());
    restart_soon();
    return err;
}

static const httpd_uri_t *s_extra[WEBPANEL_EXTRA_ROUTES];
static size_t s_extra_count;

void webpanel_add_routes(const httpd_uri_t *uris, size_t count)
{
    for (size_t i = 0; i < count && s_extra_count < WEBPANEL_EXTRA_ROUTES; i++) {
        s_extra[s_extra_count++] = &uris[i];
        if (s_httpd) {
            httpd_register_uri_handler(s_httpd, &uris[i]);
        }
    }
}

bool webpanel_guard(httpd_req_t *req)
{
    return guard(req, true);
}

esp_err_t webpanel_send_json(httpd_req_t *req, const char *status, cJSON *o)
{
    return send_json(req, status, o);
}

esp_err_t webpanel_send_error(httpd_req_t *req, const char *status, const char *message)
{
    return send_error(req, status, message);
}

cJSON *webpanel_read_json(httpd_req_t *req)
{
    return read_json(req);
}

void webpanel_set_screen_brightness_fn(webpanel_brightness_fn fn)
{
    s_screen_fn = fn;
}

esp_err_t webpanel_start(webpanel_status_fn status_fn)
{
    s_status_fn = status_fn;
    if (s_httpd) {
        return ESP_OK;
    }
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 8192; // PBKDF2 and cJSON
    cfg.max_uri_handlers = 18 + WEBPANEL_EXTRA_ROUTES;
    cfg.lru_purge_enable = true;
    // A browser keeps up to 6 connections alive. Cap the panel below that so it can never take the
    // sockets the cloud calls need (CONFIG_LWIP_MAX_SOCKETS); the oldest connection is purged instead.
    cfg.max_open_sockets = 5;
    esp_err_t err = httpd_start(&s_httpd, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "server not started: %s", esp_err_to_name(err));
        return err;
    }
    const httpd_uri_t uris[] = {
        {.uri = "/", .method = HTTP_GET, .handler = page_get},
        {.uri = "/api/session", .method = HTTP_GET, .handler = session_get},
        {.uri = "/api/setup/code", .method = HTTP_POST, .handler = setup_code_post},
        {.uri = "/api/setup", .method = HTTP_POST, .handler = setup_post},
        {.uri = "/api/login", .method = HTTP_POST, .handler = login_post},
        {.uri = "/api/logout", .method = HTTP_POST, .handler = logout_post},
        {.uri = "/api/status", .method = HTTP_GET, .handler = status_get},
        {.uri = "/api/logs", .method = HTTP_GET, .handler = logs_get},
        {.uri = "/api/settings", .method = HTTP_POST, .handler = settings_post},
        {.uri = "/api/password", .method = HTTP_POST, .handler = password_post},
        {.uri = "/api/restart", .method = HTTP_POST, .handler = restart_post},
        {.uri = "/api/sound/test", .method = HTTP_POST, .handler = sound_test_post},
        {.uri = "/api/leds/preview", .method = HTTP_POST, .handler = preview_post},
        {.uri = "/api/leds/preview/stop", .method = HTTP_POST, .handler = preview_stop_post},
        {.uri = "/api/leds/palette", .method = HTTP_GET, .handler = palette_get},
        {.uri = "/api/leds/palette", .method = HTTP_PUT, .handler = palette_put},
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_register_uri_handler(s_httpd, &uris[i]);
    }
    for (size_t i = 0; i < s_extra_count; i++) {
        httpd_register_uri_handler(s_httpd, s_extra[i]);
    }
    char ip[16];
    wifi_ip(ip, sizeof(ip));
    ESP_LOGI(TAG, "web panel at http://%s/", ip);
    return ESP_OK;
}

void webpanel_stop(void)
{
    if (s_httpd) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
}
