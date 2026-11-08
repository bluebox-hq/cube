#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

typedef void (*wifi_status_cb_t)(bool connected);

// Initialises netif, the default event loop and the Wi-Fi driver. Call once.
esp_err_t wifi_init(wifi_status_cb_t cb);

// Station mode with the given credentials; reconnects on its own until wifi_stop().
esp_err_t wifi_connect(const char *ssid, const char *pass);

// Access point for the setup portal (192.168.4.1). Open network; the portal
// page is served over plain HTTP on the local link only.
esp_err_t wifi_start_ap(const char *ssid);

// Scans nearby networks (blocking, ~2 s) and writes a JSON array
// [{"ssid":..,"rssi":..,"open":..}] strongest first. Returns the count.
int wifi_scan(char *out, int cap);
bool wifi_is_connected(void);
// Station IPv4 address as text ("" when not connected) and signal strength (0 when unknown).
void wifi_ip(char *out, size_t cap);
int wifi_rssi(void);
void wifi_stop(void);

// Blocks up to timeout_ms for an SNTP sync after the station is up.
bool wifi_sync_time(int timeout_ms);
