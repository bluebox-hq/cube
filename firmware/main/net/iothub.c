#include "net/iothub.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "mqtt_client.h"

#include "net/sas.h"

static const char *TAG = "iothub";

#define RX_CAP 20480
#define SAS_TTL_S (24 * 3600)
#define SAS_RENEW_S (20 * 3600)

static esp_mqtt_client_handle_t s_client;
static iothub_callbacks_t s_cb;
static char s_hub[128];
static char s_device[128];
static char s_key[128];
static char s_username[320];
static char s_password[640];
static char s_uri[160];
static volatile bool s_connected;
static int s_rid = 1;

static char *s_rx;
static int s_rx_len;
static char s_rx_topic[256];

static esp_timer_handle_t s_renew_timer;

static bool make_password(void)
{
    char resource[300];
    snprintf(resource, sizeof(resource), "%s/devices/%s", s_hub, s_device);
    return sas_token(resource, s_key, time(NULL) + SAS_TTL_S, NULL, s_password, sizeof(s_password));
}

static void subscribe_all(void)
{
    char topic[200];
    esp_mqtt_client_subscribe(s_client, "$iothub/twin/res/#", 0);
    esp_mqtt_client_subscribe(s_client, "$iothub/twin/PATCH/properties/desired/#", 0);
    snprintf(topic, sizeof(topic), "devices/%s/messages/devicebound/#", s_device);
    esp_mqtt_client_subscribe(s_client, topic, 1);
    // Ask for the full twin once per connection.
    snprintf(topic, sizeof(topic), "$iothub/twin/GET/?$rid=%d", s_rid++);
    esp_mqtt_client_publish(s_client, topic, "", 0, 0, 0);
}

static void handle_payload(const char *topic, const char *data, int len)
{
    if (!strncmp(topic, "$iothub/twin/res/", 17)) {
        int status = atoi(topic + 17);
        if (status >= 300) {
            // The body names the reason (e.g. the hub's daily quota); it never holds a key.
            ESP_LOGW(TAG, "twin response %d %.*s", status, len > 160 ? 160 : len, data);
            return;
        }
        if (len <= 0) {
            return; // reported-properties acknowledgement
        }
        cJSON *j = cJSON_ParseWithLength(data, len);
        const cJSON *desired = cJSON_GetObjectItemCaseSensitive(j, "desired");
        if (cJSON_IsObject(desired) && s_cb.on_desired) {
            s_cb.on_desired(desired);
        }
        cJSON_Delete(j);
    } else if (!strncmp(topic, "$iothub/twin/PATCH/properties/desired/", 38)) {
        cJSON *j = cJSON_ParseWithLength(data, len);
        if (cJSON_IsObject(j) && s_cb.on_desired) {
            s_cb.on_desired(j);
        }
        cJSON_Delete(j);
    } else if (strstr(topic, "/messages/devicebound/")) {
        cJSON *j = cJSON_ParseWithLength(data, len);
        if (cJSON_IsObject(j) && s_cb.on_message) {
            s_cb.on_message(j);
        }
        cJSON_Delete(j);
    }
}

static void on_mqtt(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    esp_mqtt_event_handle_t ev = data;
    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "connected to %s", s_hub);
        s_connected = true;
        subscribe_all();
        if (s_cb.on_connected) {
            s_cb.on_connected(true);
        }
        break;
    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "disconnected");
        s_connected = false;
        if (s_cb.on_connected) {
            s_cb.on_connected(false);
        }
        break;
    case MQTT_EVENT_DATA:
        if (ev->current_data_offset == 0) {
            int tl =
                ev->topic_len < (int)sizeof(s_rx_topic) - 1 ? ev->topic_len : (int)sizeof(s_rx_topic) - 1;
            memcpy(s_rx_topic, ev->topic, tl);
            s_rx_topic[tl] = '\0';
            s_rx_len = 0;
        }
        if (ev->current_data_offset + ev->data_len <= RX_CAP - 1) {
            memcpy(s_rx + ev->current_data_offset, ev->data, ev->data_len);
            s_rx_len = ev->current_data_offset + ev->data_len;
        } else {
            ESP_LOGW(TAG, "message too large (%d)", ev->total_data_len);
            s_rx_len = -1;
        }
        if (s_rx_len >= 0 && s_rx_len == ev->total_data_len) {
            s_rx[s_rx_len] = '\0';
            handle_payload(s_rx_topic, s_rx, s_rx_len);
        }
        break;
    case MQTT_EVENT_ERROR:
        if (ev->error_handle && ev->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
            ESP_LOGE(TAG, "connection refused (%d) - check device key and hub",
                ev->error_handle->connect_return_code);
        }
        break;
    default:
        break;
    }
}

static void renew_sas(void *arg)
{
    (void)arg;
    if (!make_password()) {
        return;
    }
    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = s_uri,
        .broker.verification.crt_bundle_attach = esp_crt_bundle_attach,
        .credentials.username = s_username,
        .credentials.client_id = s_device,
        .credentials.authentication.password = s_password,
        .session.protocol_ver = MQTT_PROTOCOL_V_3_1_1,
        .session.keepalive = 120,
        .buffer.size = RX_CAP,
        .buffer.out_size = 4096,
    };
    ESP_LOGI(TAG, "renewing SAS token");
    esp_mqtt_set_config(s_client, &cfg);
    esp_mqtt_client_disconnect(s_client);
    esp_mqtt_client_reconnect(s_client);
}

bool iothub_start(const char *hub, const char *device_id, const char *key_b64, const iothub_callbacks_t *cb)
{
    if (s_client) {
        return true;
    }
    s_cb = *cb;
    strlcpy(s_hub, hub, sizeof(s_hub));
    strlcpy(s_device, device_id, sizeof(s_device));
    strlcpy(s_key, key_b64, sizeof(s_key));
    snprintf(s_username, sizeof(s_username), "%s/%s/?api-version=2021-04-12", s_hub, s_device);
    snprintf(s_uri, sizeof(s_uri), "mqtts://%s:8883", s_hub);
    if (!make_password()) {
        ESP_LOGE(TAG, "cannot build SAS token");
        return false;
    }
    if (!s_rx) {
        s_rx = heap_caps_malloc(RX_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!s_rx) {
        return false;
    }

    // esp-mqtt creates its task with xTaskCreate, so the stack must come from internal RAM, which is
    // scarce and fragmented. Prefer 8 KB (twin parsing runs in this task); if no such block is free,
    // take esp-mqtt's default 6 KB rather than staying offline.
    static const uint32_t STACKS[] = {8192, 6144};
    for (size_t i = 0; i < sizeof(STACKS) / sizeof(STACKS[0]) && !s_client; i++) {
        esp_mqtt_client_config_t cfg = {
            .broker.address.uri = s_uri,
            .broker.verification.crt_bundle_attach = esp_crt_bundle_attach,
            .credentials.username = s_username,
            .credentials.client_id = s_device,
            .credentials.authentication.password = s_password,
            .session.protocol_ver = MQTT_PROTOCOL_V_3_1_1,
            .session.keepalive = 120,
            .buffer.size = RX_CAP,
            .buffer.out_size = 4096,
            .task.stack_size = STACKS[i],
        };
        s_client = esp_mqtt_client_init(&cfg);
        if (!s_client) {
            return false;
        }
        esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, on_mqtt, NULL);
        if (esp_mqtt_client_start(s_client) != ESP_OK) {
            ESP_LOGW(TAG, "no %u-byte internal block for the client task (largest %u)", (unsigned)STACKS[i],
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
            esp_mqtt_client_destroy(s_client); // undo, so the next size or the caller can retry
            s_client = NULL;
        } else {
            ESP_LOGI(TAG, "client task started with a %u-byte stack", (unsigned)STACKS[i]);
        }
    }
    if (!s_client) {
        return false;
    }

    const esp_timer_create_args_t targs = {.callback = renew_sas, .name = "sas"};
    esp_timer_create(&targs, &s_renew_timer);
    esp_timer_start_periodic(s_renew_timer, (uint64_t)SAS_RENEW_S * 1000000ULL);
    return true;
}

bool iothub_is_connected(void)
{
    return s_connected;
}

bool iothub_send_event(const char *json)
{
    if (!s_client || !s_connected) {
        return false;
    }
    char topic[256];
    snprintf(topic, sizeof(topic), "devices/%s/messages/events/%%24.ct=application%%2Fjson&%%24.ce=utf-8",
        s_device);
    return esp_mqtt_client_enqueue(s_client, topic, json, 0, 1, 0, true) >= 0;
}

bool iothub_report(const char *cube_json)
{
    if (!s_client || !s_connected) {
        return false;
    }
    char topic[96];
    snprintf(topic, sizeof(topic), "$iothub/twin/PATCH/properties/reported/?$rid=%d", s_rid++);
    size_t n = strlen(cube_json) + 16;
    char *body = malloc(n);
    if (!body) {
        return false;
    }
    snprintf(body, n, "{\"cube\":%s}", cube_json);
    int r = esp_mqtt_client_enqueue(s_client, topic, body, 0, 0, 0, true);
    free(body);
    return r >= 0;
}
