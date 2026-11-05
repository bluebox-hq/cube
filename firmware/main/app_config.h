// Persistent device configuration (NVS). Holds Wi-Fi credentials and the DPS
// identity. Never holds a Bluebox, Dynatrace or GitHub token: those stay in Azure.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#define APP_CFG_STR 128

typedef struct {
    char wifi_ssid[33];
    char wifi_pass[65];
    char dps_id_scope[16]; // "0ne00XXXXXX"
    char registration_id[APP_CFG_STR]; // device id in IoT Hub
    char device_key[APP_CFG_STR]; // base64 symmetric key of the individual enrollment
    char assigned_hub[APP_CFG_STR]; // cached DPS result, e.g. "bbcube.azure-devices.net"
    char pairing_url[APP_CFG_STR]; // shown as QR on the pairing screen (set by DPS payload or portal)
} app_config_t;

esp_err_t app_config_init(void);
const app_config_t *app_config_get(void);
bool app_config_has_wifi(void);
bool app_config_has_identity(void);
esp_err_t app_config_set_wifi(const char *ssid, const char *pass);
esp_err_t app_config_set_identity(const char *id_scope, const char *registration_id, const char *device_key);
esp_err_t app_config_set_assigned_hub(const char *hub);
esp_err_t app_config_set_pairing_url(const char *url);
esp_err_t app_config_erase(void);
