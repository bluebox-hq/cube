#pragma once

#include "esp_err.h"

// Setup portal served on the cube's own access point: Wi-Fi credentials and the
// DPS identity (ID scope, registration id, enrollment key). Every DNS name
// resolves to the cube so phones open the page on their own. On submit the
// values are saved to NVS and the device restarts.
esp_err_t portal_start(void);
void portal_stop(void);
