#include "net/cloud.h"

#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"

#include "app_config.h"
#include "cube_state.h"

static const char *TAG = "cloud";

static void copy(const cJSON *o, const char *key, char *dst, size_t cap)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (cJSON_IsString(v) && v->valuestring) {
        strlcpy(dst, v->valuestring, cap);
    }
}

bool cloud_hello(const char *base_url, const char *device_id, const char *key, cloud_hello_t *out)
{
    memset(out, 0, sizeof(*out));
    out->status = CLOUD_ERROR;
    out->http_status = -1;
    if (!base_url || !base_url[0]) {
        strlcpy(out->error, "no cloud address", sizeof(out->error));
        return false;
    }
    char url[200];
    snprintf(url, sizeof(url), "%s/api/devices/hello", base_url);
    char payload[256];
    snprintf(payload, sizeof(payload), "{\"deviceId\":\"%s\",\"key\":\"%s\"}", device_id, key);

    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) {
        strlcpy(out->error, "http client", sizeof(out->error));
        return false;
    }
    esp_http_client_set_header(c, "Content-Type", "application/json");
    static char body[1024];
    int status = -1, n = 0;
    int len = (int)strlen(payload);
    if (esp_http_client_open(c, len) == ESP_OK && esp_http_client_write(c, payload, len) == len &&
        esp_http_client_fetch_headers(c) >= 0) {
        n = esp_http_client_read_response(c, body, sizeof(body) - 1);
        status = esp_http_client_get_status_code(c);
    }
    body[n > 0 ? n : 0] = '\0';
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    ESP_LOGI(TAG, "hello -> %d", status);
    out->http_status = status;

    if (status < 0) {
        strlcpy(out->error, "cloud did not answer", sizeof(out->error));
        return false;
    }
    if (status == 409) {
        out->status = CLOUD_CONFLICT;
        strlcpy(out->error, "id registered with another key", sizeof(out->error));
        return false;
    }
    if (status != 200) {
        snprintf(out->error, sizeof(out->error), "cloud HTTP %d", status);
        return false;
    }
    cJSON *j = cJSON_Parse(body);
    if (!cJSON_IsObject(j)) {
        cJSON_Delete(j);
        strlcpy(out->error, "unreadable answer", sizeof(out->error));
        return false;
    }
    char st[16] = "";
    copy(j, "status", st, sizeof(st));
    copy(j, "code", out->code, sizeof(out->code));
    copy(j, "pairUrl", out->pair_url, sizeof(out->pair_url));
    copy(j, "hub", out->hub, sizeof(out->hub));
    char exp[40] = "";
    copy(j, "expiresAt", exp, sizeof(exp));
    out->expires_at = cube_state_parse_time(exp);
    cJSON_Delete(j);
    if (!strcmp(st, "approved") && out->hub[0]) {
        out->status = CLOUD_APPROVED;
        return true;
    }
    if (!strcmp(st, "pending")) {
        out->status = CLOUD_PENDING;
        return true;
    }
    strlcpy(out->error, "unexpected answer", sizeof(out->error));
    return false;
}

bool cloud_base_url(char *out, size_t cap)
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
