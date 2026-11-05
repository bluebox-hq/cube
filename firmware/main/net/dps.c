#include "net/dps.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "net/sas.h"

static const char *TAG = "dps";
static const char *HOST = "global.azure-devices-provisioning.net";
static const char *API = "api-version=2021-06-01";

// One HTTPS round trip. Returns the status code, body in `body` (NUL terminated), -1 on transport error.
static int request(esp_http_client_method_t method, const char *url, const char *auth, const char *payload,
    char *body, size_t body_cap)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .method = method,
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) {
        return -1;
    }
    esp_http_client_set_header(c, "Content-Type", "application/json; charset=utf-8");
    esp_http_client_set_header(c, "Authorization", auth);
    int payload_len = payload ? (int)strlen(payload) : 0;
    int status = -1;
    if (esp_http_client_open(c, payload_len) == ESP_OK) {
        if (payload_len == 0 || esp_http_client_write(c, payload, payload_len) == payload_len) {
            if (esp_http_client_fetch_headers(c) >= 0) {
                int n = esp_http_client_read_response(c, body, (int)body_cap - 1);
                body[n > 0 ? n : 0] = '\0';
                status = esp_http_client_get_status_code(c);
            }
        }
    }
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    return status;
}

static void copy_str(const cJSON *o, const char *key, char *dst, size_t cap)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (cJSON_IsString(v) && v->valuestring) {
        strlcpy(dst, v->valuestring, cap);
    }
}

bool dps_register(const char *id_scope, const char *registration_id, const char *key_b64, dps_result_t *out,
    char *error, size_t error_cap)
{
    memset(out, 0, sizeof(*out));
    error[0] = '\0';

    char resource[192];
    snprintf(resource, sizeof(resource), "%s/registrations/%s", id_scope, registration_id);
    char auth[512];
    if (!sas_token(resource, key_b64, time(NULL) + 3600, "registration", auth, sizeof(auth))) {
        strlcpy(error, "bad enrollment key", error_cap);
        return false;
    }

    char url[384];
    snprintf(
        url, sizeof(url), "https://%s/%s/registrations/%s/register?%s", HOST, id_scope, registration_id, API);
    char payload[200];
    snprintf(payload, sizeof(payload), "{\"registrationId\":\"%s\"}", registration_id);

    static char body[2048];
    int status = request(HTTP_METHOD_PUT, url, auth, payload, body, sizeof(body));
    ESP_LOGI(TAG, "register -> %d", status);
    if (status != 202 && status != 200) {
        snprintf(error, error_cap, "DPS register HTTP %d", status);
        return false;
    }

    char operation_id[96] = "";
    char op_status[32] = "";
    cJSON *j = cJSON_Parse(body);
    if (j) {
        copy_str(j, "operationId", operation_id, sizeof(operation_id));
        copy_str(j, "status", op_status, sizeof(op_status));
        cJSON_Delete(j);
    }

    for (int attempt = 0; attempt < 20 && strcmp(op_status, "assigned") != 0; attempt++) {
        if (!operation_id[0]) {
            strlcpy(error, "DPS gave no operation id", error_cap);
            return false;
        }
        if (!strcmp(op_status, "failed") || !strcmp(op_status, "disabled")) {
            snprintf(error, error_cap, "DPS enrollment %s", op_status);
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(3000));
        snprintf(url, sizeof(url), "https://%s/%s/registrations/%s/operations/%s?%s", HOST, id_scope,
            registration_id, operation_id, API);
        status = request(HTTP_METHOD_GET, url, auth, NULL, body, sizeof(body));
        ESP_LOGI(TAG, "operation -> %d", status);
        if (status != 200 && status != 202) {
            snprintf(error, error_cap, "DPS poll HTTP %d", status);
            return false;
        }
        j = cJSON_Parse(body);
        if (!j) {
            continue;
        }
        copy_str(j, "status", op_status, sizeof(op_status));
        const cJSON *st = cJSON_GetObjectItemCaseSensitive(j, "registrationState");
        if (cJSON_IsObject(st)) {
            copy_str(st, "assignedHub", out->assigned_hub, sizeof(out->assigned_hub));
            copy_str(st, "deviceId", out->device_id, sizeof(out->device_id));
            const cJSON *pl = cJSON_GetObjectItemCaseSensitive(st, "payload");
            if (cJSON_IsObject(pl)) {
                copy_str(pl, "pairingUrl", out->pairing_url, sizeof(out->pairing_url));
            }
        }
        cJSON_Delete(j);
    }

    if (strcmp(op_status, "assigned") != 0 || !out->assigned_hub[0]) {
        strlcpy(error, "DPS did not assign a hub", error_cap);
        return false;
    }
    if (!out->device_id[0]) {
        strlcpy(out->device_id, registration_id, sizeof(out->device_id));
    }
    ESP_LOGI(TAG, "assigned to %s as %s", out->assigned_hub, out->device_id);
    return true;
}
