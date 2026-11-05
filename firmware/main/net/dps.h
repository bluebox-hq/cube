#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char assigned_hub[128];
    char device_id[128];
    char pairing_url[256]; // optional, from the enrollment's custom payload `pairingUrl`
} dps_result_t;

// Registers the device with Azure Device Provisioning Service using the
// symmetric key of an individual enrollment. Blocks for up to ~60 s.
// `error` receives a short human-readable reason on failure.
bool dps_register(const char *id_scope, const char *registration_id, const char *key_b64, dps_result_t *out,
    char *error, size_t error_cap);
