#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

typedef enum { CLOUD_PENDING, CLOUD_APPROVED, CLOUD_CONFLICT, CLOUD_ERROR } cloud_status_t;

typedef struct {
    cloud_status_t status;
    int http_status; // -1: the cloud did not answer at all (no connection, TLS, timeout)
    char code[16]; // pending: shown on the screen
    time_t expires_at; // pending
    char pair_url[160]; // pending: the phone page, without the code
    char hub[128]; // approved: IoT Hub host name
    char error[96]; // error / conflict
} cloud_hello_t;

// POST <base>/api/devices/hello {deviceId, key}. The key is the cube's own; the cloud
// keeps it for the owner's approval and answers with a code or, once approved, the hub.
bool cloud_hello(const char *base_url, const char *device_id, const char *key, cloud_hello_t *out);

// The Functions base URL the cube talks to: the cloud it registered with, or the origin of the
// pairing URL. False when it has neither.
bool cloud_base_url(char *out, size_t cap);
