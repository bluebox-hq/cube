#pragma once

#include <stdbool.h>

struct cJSON;

typedef struct {
    void (*on_connected)(bool connected);
    // `desired` holds the desired properties (`cube`, `pairing`, `$version`), from the full twin or a patch.
    // Valid only during the call.
    void (*on_desired)(const struct cJSON *desired);
    // Cloud-to-device message, parsed. Valid only during the call.
    void (*on_message)(const struct cJSON *msg);
} iothub_callbacks_t;

// Connects to IoT Hub over MQTT/TLS with a device SAS token derived from the
// enrollment key. Requires wall-clock time to be set.
bool iothub_start(const char *hub, const char *device_id, const char *key_b64, const iothub_callbacks_t *cb);
bool iothub_is_connected(void);

// Device-to-cloud message (`$defs.events`), JSON string.
bool iothub_send_event(const char *json);
// Reported properties patch `{"cube": {...}}`, JSON string of the `cube` value.
bool iothub_report(const char *cube_json);
