// Firmware updates through the cloud (docs/adr/0006, contracts/firmware.md).
//
// The cube asks its cloud for a newer release and downloads the app image from it; it never talks
// to GitHub and never holds a token. Requests carry the cube's own device key (X-Cube-Key), the
// one it registered with in devices/hello. The image goes into the inactive OTA slot and is used
// only when its size and SHA-256 match what the cloud announced.
//
// Rollback without the bootloader's rollback support (enabling it would need a new bootloader,
// i.e. the merged image, which erases NVS): before switching, NVS records the previous slot and
// the new version. The new image must receive the twin and keep its UI running within 3 minutes
// of Wi-Fi coming up (10 minutes at most); if it does not, or it restarts more than twice before
// that, the previous slot is selected again and the cube restarts.
#pragma once

#include "cJSON.h"

// Call right after app_config_init(), before anything else that could crash: counts the boots of
// a new image and rolls back one that keeps restarting.
void ota_boot_check(void);

// Call once after ui_init(): health check of a new image, the nightly check, the web panel routes.
void ota_start(void);

// A desired twin (full or patch) arrived: the cloud connection of this image works.
void ota_note_cloud(void);

// The cube was lifted, put down or turned: no automatic update for the next 10 minutes.
void ota_note_activity(void);

// Adds `lastUpdate` ({from, to, result, at} or null) to the web panel's /api/status.
void ota_status_json(cJSON *status);
