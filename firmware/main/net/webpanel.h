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

#include <stdbool.h>
#include <stddef.h>

#include "cJSON.h"
#include "esp_err.h"
#include "esp_http_server.h"

// Adds main's live state (firmware, connections, screen) to /api/status.
typedef void (*webpanel_status_fn)(cJSON *status);

// Asks main to try `percent` on the awake screen (0 = back to the saved value). Called from the HTTP task;
// main sets the panel brightness from its own task.
typedef void (*webpanel_brightness_fn)(int percent);
void webpanel_set_screen_brightness_fn(webpanel_brightness_fn fn);

// Starts the server on port 80. Call when the station is up; safe to call again.
esp_err_t webpanel_start(webpanel_status_fn status_fn);
void webpanel_stop(void);

// More routes from other modules (net/ota.c), registered at once if the server runs and again on
// every start. `uris` must stay valid. Up to WEBPANEL_EXTRA_ROUTES in total.
#define WEBPANEL_EXTRA_ROUTES 8
void webpanel_add_routes(const httpd_uri_t *uris, size_t count);

// For those routes, the panel's own rules: X-Cube header and a signed-in session (false: the
// error answer was sent), JSON out, JSON in (at most 511 bytes, NULL otherwise).
bool webpanel_guard(httpd_req_t *req);
esp_err_t webpanel_send_json(httpd_req_t *req, const char *status, cJSON *o);
esp_err_t webpanel_send_error(httpd_req_t *req, const char *status, const char *message);
cJSON *webpanel_read_json(httpd_req_t *req);
