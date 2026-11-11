#include "app_config.h"

#include <stdio.h>
#include <string.h>

#include "esp_mac.h"
#include "esp_random.h"
#include "mbedtls/base64.h"
#include "sdkconfig.h"

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "cfg";
static const char *NS = "cube";

static app_config_t s_cfg;

static void normalize_cloud(char *dst, size_t cap, const char *in);

// Saturated, so a state reads as its colour on WS2812B (the earlier mixed values made red look pink).
// White and neutral hold back green and blue: per mA those dies are far brighter than red, so equal values
// look cold blue-white on these LEDs, most of all at the low duty cycles used here (cap 30 %, floor 12 %).
// Starting points; the web panel's picker is there to tune them on the device.
const uint8_t app_config_led_palette_default[APP_CFG_LED_COLORS][3] = {
    {0, 40, 255}, // blue
    {255, 220, 180}, // white
    {0, 255, 30}, // green
    {255, 90, 0}, // amber
    {255, 0, 0}, // red
    {255, 200, 150}, // grey (fields)
    {255, 200, 150}, // neutral (side-ring floor)
};

static void screen_defaults(void)
{
    memcpy(s_cfg.led_palette, app_config_led_palette_default, sizeof(s_cfg.led_palette));
    s_cfg.led_max = APP_CFG_LED_MAX_DEFAULT;
    s_cfg.screen_brightness = APP_CFG_SCREEN_DEFAULT;
    s_cfg.carousel = APP_CFG_CAROUSEL_DEFAULT;
    s_cfg.carousel_s = APP_CFG_CAROUSEL_S_DEFAULT;
    s_cfg.sleep_min = APP_CFG_SLEEP_MIN_DEFAULT;
    s_cfg.wake_on_event = APP_CFG_WAKE_ON_EVENT_DEFAULT;
    s_cfg.talk_on_pickup = APP_CFG_TALK_ON_PICKUP_DEFAULT;
}

bool app_config_valid_carousel_s(int seconds)
{
    return seconds == 6 || seconds == 8 || seconds == 12;
}

bool app_config_valid_sleep_min(int minutes)
{
    return minutes == 0 || minutes == 5 || minutes == 15 || minutes == 30;
}

// The Polish letters the greeting font adds to the built-in Montserrat (ui/font_greet_48.c), as UTF-8.
static const char *const NAME_EXTRA[] = {"\xC4\x84", "\xC4\x85", "\xC4\x86", "\xC4\x87", "\xC4\x98",
    "\xC4\x99", "\xC5\x81", "\xC5\x82", "\xC5\x83", "\xC5\x84", "\xC3\x93", "\xC3\xB3", "\xC5\x9A",
    "\xC5\x9B", "\xC5\xB9", "\xC5\xBA", "\xC5\xBB", "\xC5\xBC"};

bool app_config_clean_owner_name(const char *name, char out[APP_CFG_NAME])
{
    out[0] = '\0';
    if (!name) {
        return true;
    }
    while (*name == ' ') {
        name++;
    }
    size_t len = strlen(name);
    while (len && name[len - 1] == ' ') {
        len--;
    }
    if (len >= APP_CFG_NAME) {
        return false;
    }
    int chars = 0;
    for (size_t i = 0; i < len; chars++) {
        unsigned char c = (unsigned char)name[i];
        if (c >= 0x20 && c < 0x7F) {
            i++;
            continue;
        }
        bool known = false;
        for (size_t k = 0; k < sizeof(NAME_EXTRA) / sizeof(NAME_EXTRA[0]) && !known; k++) {
            known = i + 1 < len && !strncmp(name + i, NAME_EXTRA[k], 2);
        }
        if (!known) {
            return false;
        }
        i += 2;
    }
    if (chars > APP_CFG_NAME_CHARS) {
        return false;
    }
    memcpy(out, name, len);
    out[len] = '\0';
    return true;
}

static void load_str(nvs_handle_t h, const char *key, char *dst, size_t cap)
{
    size_t len = cap;
    if (nvs_get_str(h, key, dst, &len) != ESP_OK) {
        dst[0] = '\0';
    }
}

static esp_err_t save_str(const char *key, const char *value)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_str(h, key, value);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

static esp_err_t save_u8(const char *key, uint8_t value)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(h, key, value);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

// Both keys in one commit, so a failure never leaves only one of them saved.
static esp_err_t save_str2(const char *k1, const char *v1, const char *k2, const char *v2)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_str(h, k1, v1);
    if (err == ESP_OK) {
        err = nvs_set_str(h, k2, v2);
    }
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

static void copy(char *dst, size_t cap, const char *src)
{
    strlcpy(dst, src ? src : "", cap);
}

esp_err_t app_config_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        return err;
    }
    nvs_handle_t h;
    s_cfg.display_rotation = CONFIG_CUBE_DISPLAY_ROTATION;
    s_cfg.sound_level = 1;
    s_cfg.auto_rotate = 1;
    s_cfg.rotation_ref = -1;
    screen_defaults();
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        memset(&s_cfg, 0, sizeof(s_cfg));
        s_cfg.display_rotation = CONFIG_CUBE_DISPLAY_ROTATION;
        s_cfg.sound_level = 1;
        s_cfg.auto_rotate = 1;
        s_cfg.rotation_ref = -1;
        screen_defaults();
        normalize_cloud(s_cfg.cloud_url, sizeof(s_cfg.cloud_url), CONFIG_CUBE_CLOUD_URL);
        return ESP_OK;
    }
    load_str(h, "ssid", s_cfg.wifi_ssid, sizeof(s_cfg.wifi_ssid));
    load_str(h, "pass", s_cfg.wifi_pass, sizeof(s_cfg.wifi_pass));
    load_str(h, "scope", s_cfg.dps_id_scope, sizeof(s_cfg.dps_id_scope));
    load_str(h, "regid", s_cfg.registration_id, sizeof(s_cfg.registration_id));
    load_str(h, "key", s_cfg.device_key, sizeof(s_cfg.device_key));
    load_str(h, "hub", s_cfg.assigned_hub, sizeof(s_cfg.assigned_hub));
    load_str(h, "pair", s_cfg.pairing_url, sizeof(s_cfg.pairing_url));
    load_str(h, "cloud", s_cfg.cloud_url, sizeof(s_cfg.cloud_url));
    load_str(h, "panelpw", s_cfg.panel_pw, sizeof(s_cfg.panel_pw));
    load_str(h, "ownername", s_cfg.owner_name, sizeof(s_cfg.owner_name));
    uint8_t rot;
    if (nvs_get_u8(h, "rot", &rot) == ESP_OK && rot <= 3) {
        s_cfg.display_rotation = rot;
    }
    uint8_t snd;
    if (nvs_get_u8(h, "snd", &snd) == ESP_OK && snd <= 2) {
        s_cfg.sound_level = snd;
    }
    uint8_t ar;
    if (nvs_get_u8(h, "arot", &ar) == ESP_OK && ar <= 2) {
        s_cfg.auto_rotate = ar;
    }
    uint8_t ref;
    if (nvs_get_u8(h, "rotref", &ref) == ESP_OK && ref <= 3) {
        s_cfg.rotation_ref = ref;
    }
    uint8_t u;
    if (nvs_get_u8(h, "carou", &u) == ESP_OK && u <= 1) {
        s_cfg.carousel = u;
    }
    if (nvs_get_u8(h, "carous", &u) == ESP_OK && app_config_valid_carousel_s(u)) {
        s_cfg.carousel_s = u;
    }
    if (nvs_get_u8(h, "sleepm", &u) == ESP_OK && app_config_valid_sleep_min(u)) {
        s_cfg.sleep_min = u;
    }
    if (nvs_get_u8(h, "wakeev", &u) == ESP_OK && u <= 1) {
        s_cfg.wake_on_event = u;
    }
    if (nvs_get_u8(h, "talkpu", &u) == ESP_OK && u <= 1) {
        s_cfg.talk_on_pickup = u;
    }
    if (nvs_get_u8(h, "ledmax", &u) == ESP_OK && u >= APP_CFG_LED_MAX_MIN && u <= APP_CFG_LED_MAX_MAX) {
        s_cfg.led_max = u;
    }
    if (nvs_get_u8(h, "scrbri", &u) == ESP_OK && u >= APP_CFG_SCREEN_MIN && u <= APP_CFG_SCREEN_MAX) {
        s_cfg.screen_brightness = u;
    }
    uint8_t pal[APP_CFG_LED_COLORS][3];
    size_t pal_len = sizeof(pal);
    if (nvs_get_blob(h, "ledpal", pal, &pal_len) == ESP_OK && pal_len == sizeof(pal)) {
        memcpy(s_cfg.led_palette, pal, sizeof(pal));
    }
    nvs_close(h);
    if (!s_cfg.cloud_url[0]) {
        normalize_cloud(s_cfg.cloud_url, sizeof(s_cfg.cloud_url), CONFIG_CUBE_CLOUD_URL);
    }
    ESP_LOGI(TAG, "wifi=%s identity=%s hub=%s", app_config_has_wifi() ? "yes" : "no",
        app_config_has_identity() ? "yes" : "no", s_cfg.assigned_hub[0] ? s_cfg.assigned_hub : "-");
    return ESP_OK;
}

const app_config_t *app_config_get(void)
{
    return &s_cfg;
}

bool app_config_has_wifi(void)
{
    return s_cfg.wifi_ssid[0] != '\0';
}

bool app_config_has_identity(void)
{
    return s_cfg.dps_id_scope[0] && s_cfg.registration_id[0] && s_cfg.device_key[0];
}

esp_err_t app_config_set_wifi(const char *ssid, const char *pass)
{
    char new_ssid[sizeof(s_cfg.wifi_ssid)], new_pass[sizeof(s_cfg.wifi_pass)];
    copy(new_ssid, sizeof(new_ssid), ssid);
    copy(new_pass, sizeof(new_pass), pass);
    esp_err_t err = save_str2("ssid", new_ssid, "pass", new_pass);
    if (err == ESP_OK) { // memory follows storage only after the save worked
        memcpy(s_cfg.wifi_ssid, new_ssid, sizeof(new_ssid));
        memcpy(s_cfg.wifi_pass, new_pass, sizeof(new_pass));
    }
    return err;
}

esp_err_t app_config_set_identity(const char *id_scope, const char *registration_id, const char *device_key)
{
    copy(s_cfg.dps_id_scope, sizeof(s_cfg.dps_id_scope), id_scope);
    copy(s_cfg.registration_id, sizeof(s_cfg.registration_id), registration_id);
    copy(s_cfg.device_key, sizeof(s_cfg.device_key), device_key);
    s_cfg.assigned_hub[0] = '\0';
    esp_err_t err = save_str("scope", s_cfg.dps_id_scope);
    if (err == ESP_OK) {
        err = save_str("regid", s_cfg.registration_id);
    }
    if (err == ESP_OK) {
        err = save_str("key", s_cfg.device_key);
    }
    if (err == ESP_OK) {
        err = save_str("hub", "");
    }
    return err;
}

bool app_config_has_device_key(void)
{
    return s_cfg.registration_id[0] && s_cfg.device_key[0];
}

esp_err_t app_config_ensure_self_identity(void)
{
    if (app_config_has_device_key()) {
        return ESP_OK;
    }
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(s_cfg.registration_id, sizeof(s_cfg.registration_id), "cube-%02x%02x%02x%02x%02x%02x", mac[0],
        mac[1], mac[2], mac[3], mac[4], mac[5]);
    uint8_t key[32];
    esp_fill_random(key, sizeof(key));
    size_t n = 0;
    if (mbedtls_base64_encode(
            (unsigned char *)s_cfg.device_key, sizeof(s_cfg.device_key), &n, key, sizeof(key)) != 0) {
        return ESP_FAIL;
    }
    s_cfg.device_key[n] = '\0';
    memset(key, 0, sizeof(key));
    esp_err_t err = save_str("regid", s_cfg.registration_id);
    return err == ESP_OK ? save_str("key", s_cfg.device_key) : err;
}

// "k7p" (cloud code from scripts/deploy.sh), "name", "name.azurewebsites.net" or a full URL.
static void normalize_cloud(char *dst, size_t cap, const char *in)
{
    char v[APP_CFG_STR];
    size_t j = 0;
    for (size_t i = 0; in[i] && j + 1 < sizeof(v); i++) {
        if (in[i] != ' ') {
            v[j++] = (in[i] >= 'A' && in[i] <= 'Z' && !strstr(in, "://")) ? (char)(in[i] + 32) : in[i];
        }
    }
    v[j] = '\0';
    bool code = j == 3;
    for (size_t i = 0; code && i < j; i++) {
        code = (v[i] >= 'a' && v[i] <= 'z') || (v[i] >= '0' && v[i] <= '9');
    }
    if (code) {
        snprintf(dst, cap, "https://bbcube-%s.azurewebsites.net", v);
        return;
    }
    const char *scheme = strstr(v, "://") ? "" : "https://";
    const char *host = strstr(v, "://") ? strstr(v, "://") + 3 : v;
    const char *suffix = (!host[0] || strchr(host, '.')) ? "" : ".azurewebsites.net";
    snprintf(dst, cap, "%s%s%s", v[0] ? scheme : "", v, v[0] ? suffix : "");
    size_t n = strlen(dst);
    while (n > 0 && dst[n - 1] == '/') {
        dst[--n] = '\0';
    }
}

esp_err_t app_config_set_cloud_url(const char *url)
{
    if (!url || !url[0]) {
        return ESP_OK; // keep the build default
    }
    char v[sizeof(s_cfg.cloud_url)];
    normalize_cloud(v, sizeof(v), url);
    esp_err_t err = save_str("cloud", v);
    if (err == ESP_OK) {
        memcpy(s_cfg.cloud_url, v, sizeof(v));
    }
    return err;
}

esp_err_t app_config_clear_cloud_url(void)
{
    s_cfg.cloud_url[0] = '\0';
    return save_str("cloud", "");
}

esp_err_t app_config_set_assigned_hub(const char *hub)
{
    copy(s_cfg.assigned_hub, sizeof(s_cfg.assigned_hub), hub);
    return save_str("hub", s_cfg.assigned_hub);
}

esp_err_t app_config_set_pairing_url(const char *url)
{
    copy(s_cfg.pairing_url, sizeof(s_cfg.pairing_url), url);
    return save_str("pair", s_cfg.pairing_url);
}

esp_err_t app_config_set_display_rotation(int quarter_turns)
{
    if (quarter_turns < 0 || quarter_turns > 3) {
        return ESP_ERR_INVALID_ARG;
    }
    s_cfg.display_rotation = quarter_turns;
    return save_u8("rot", (uint8_t)quarter_turns);
}

esp_err_t app_config_set_auto_rotate(int mode)
{
    if (mode < 0 || mode > 2) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = save_u8("arot", (uint8_t)mode);
    if (err == ESP_OK) {
        s_cfg.auto_rotate = mode;
    }
    return err;
}

esp_err_t app_config_set_rotation_ref(int quarter)
{
    if (quarter < -1 || quarter > 3) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err;
    if (quarter < 0) {
        nvs_handle_t h;
        err = nvs_open(NS, NVS_READWRITE, &h);
        if (err == ESP_OK) {
            err = nvs_erase_key(h, "rotref");
            if (err == ESP_ERR_NVS_NOT_FOUND) {
                err = ESP_OK;
            }
            if (err == ESP_OK) {
                err = nvs_commit(h);
            }
            nvs_close(h);
        }
    } else {
        err = save_u8("rotref", (uint8_t)quarter);
    }
    if (err == ESP_OK) {
        s_cfg.rotation_ref = quarter;
    }
    return err;
}

esp_err_t app_config_set_sound_level(int level)
{
    if (level < 0 || level > 2) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = save_u8("snd", (uint8_t)level);
    if (err == ESP_OK) { // memory follows storage, so a failed save can be retried
        s_cfg.sound_level = level;
    }
    return err;
}

// Memory follows storage, so a failed save can be retried.
static esp_err_t set_u8_field(const char *key, int value, int *field)
{
    esp_err_t err = save_u8(key, (uint8_t)value);
    if (err == ESP_OK) {
        *field = value;
    }
    return err;
}

esp_err_t app_config_set_carousel(int on)
{
    return on == 0 || on == 1 ? set_u8_field("carou", on, &s_cfg.carousel) : ESP_ERR_INVALID_ARG;
}

esp_err_t app_config_set_carousel_s(int seconds)
{
    return app_config_valid_carousel_s(seconds) ? set_u8_field("carous", seconds, &s_cfg.carousel_s)
                                                : ESP_ERR_INVALID_ARG;
}

esp_err_t app_config_set_sleep_min(int minutes)
{
    return app_config_valid_sleep_min(minutes) ? set_u8_field("sleepm", minutes, &s_cfg.sleep_min)
                                               : ESP_ERR_INVALID_ARG;
}

esp_err_t app_config_set_talk_on_pickup(int on)
{
    return on == 0 || on == 1 ? set_u8_field("talkpu", on, &s_cfg.talk_on_pickup) : ESP_ERR_INVALID_ARG;
}

esp_err_t app_config_set_wake_on_event(int on)
{
    return on == 0 || on == 1 ? set_u8_field("wakeev", on, &s_cfg.wake_on_event) : ESP_ERR_INVALID_ARG;
}

esp_err_t app_config_set_led_palette(const uint8_t palette[APP_CFG_LED_COLORS][3])
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(h, "ledpal", palette, sizeof(s_cfg.led_palette)); // all colours in one write
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    if (err == ESP_OK) {
        memcpy(s_cfg.led_palette, palette, sizeof(s_cfg.led_palette));
    }
    return err;
}

esp_err_t app_config_reset_led_palette(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_erase_key(h, "ledpal");
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        err = ESP_OK;
    }
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    if (err == ESP_OK) {
        memcpy(s_cfg.led_palette, app_config_led_palette_default, sizeof(s_cfg.led_palette));
    }
    return err;
}

esp_err_t app_config_set_led_max(int percent)
{
    return percent >= APP_CFG_LED_MAX_MIN && percent <= APP_CFG_LED_MAX_MAX
        ? set_u8_field("ledmax", percent, &s_cfg.led_max)
        : ESP_ERR_INVALID_ARG;
}

esp_err_t app_config_set_screen_brightness(int percent)
{
    return percent >= APP_CFG_SCREEN_MIN && percent <= APP_CFG_SCREEN_MAX
        ? set_u8_field("scrbri", percent, &s_cfg.screen_brightness)
        : ESP_ERR_INVALID_ARG;
}

esp_err_t app_config_set_panel_password(const char *record)
{
    char v[sizeof(s_cfg.panel_pw)];
    copy(v, sizeof(v), record);
    esp_err_t err = save_str("panelpw", v);
    if (err == ESP_OK) { // the live password changes only once it is stored
        memcpy(s_cfg.panel_pw, v, sizeof(v));
    }
    return err;
}

esp_err_t app_config_erase(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_erase_all(h);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    memset(&s_cfg, 0, sizeof(s_cfg));
    s_cfg.display_rotation = CONFIG_CUBE_DISPLAY_ROTATION;
    s_cfg.sound_level = 1;
    s_cfg.auto_rotate = 1;
    s_cfg.rotation_ref = -1;
    screen_defaults();
    return err;
}

esp_err_t app_config_set_owner_name(const char *name)
{
    char clean[APP_CFG_NAME];
    if (!app_config_clean_owner_name(name, clean)) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = save_str("ownername", clean);
    if (err == ESP_OK) {
        memcpy(s_cfg.owner_name, clean, sizeof(clean));
    }
    return err;
}
