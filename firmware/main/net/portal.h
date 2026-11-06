#pragma once

#include "esp_err.h"

// Setup portal served on the cube's own access point: Wi-Fi credentials and the
// DPS identity (ID scope, registration id, enrollment key). Every DNS name
// resolves to the cube so phones open the page on their own. On submit the
// values are saved to NVS and the device restarts.
esp_err_t portal_start(void);
void portal_stop(void);
// Short message shown at the top of the setup page (e.g. why Wi-Fi failed). Call before portal_start().
void portal_set_note(const char *note);
