// Sends the cube's warnings and errors to the cloud, which writes them to Dynatrace (ADR 0025).
#pragma once

#include <stdbool.h>

struct cJSON;

// Warnings and errors logged since the previous call, as a `log` device-to-cloud event without
// `at` (contracts/cube-state.schema.json `events`), or NULL when there are none. At most
// LOGSHIP_MAX_BYTES of line text per event; lines beyond that are counted in `dropped`.
// Call from one task only.
struct cJSON *logship_collect(void);

#define LOGSHIP_MAX_BYTES 2048
