// The cube's own web panel on the home network: recent logs and settings,
// behind a password. Served over plain HTTP on the local network only.
//
// First visit: the page asks for a 6-digit code that the cube shows on its
// screen for 5 minutes, then the owner picks a password (at least 8
// characters). The cube stores only a PBKDF2-SHA256 record of it in NVS; a
// factory reset (BOOT held 5 s) removes it with everything else.
//
// The panel never shows the Wi-Fi password, the device key or the pairing URL
// (it carries a function key), and the cube has no other secrets to show.
#pragma once

#include "cJSON.h"
#include "esp_err.h"

// Adds main's live state (firmware, connections, screen) to /api/status.
typedef void (*webpanel_status_fn)(cJSON *status);

// Starts the server on port 80. Call when the station is up; safe to call again.
esp_err_t webpanel_start(webpanel_status_fn status_fn);
void webpanel_stop(void);
