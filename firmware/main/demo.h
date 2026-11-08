// Demo mode: renders the synthetic examples from contracts/examples without any
// network, so the cube can be shown before it is paired. Nothing is sent anywhere.
#pragma once

#include <stdbool.h>

#include "cube_state.h"

#define DEMO_ROTATE_S 45

int demo_scenario_count(void);
// Loads scenario `index` (wraps around) and sets the wall clock to its `updatedAt`
// plus one minute, so relative ages ("3 min") read as in the examples.
bool demo_load(int index, cube_state_t *out);
// A short synthetic report for an investigation of the current demo state.
void demo_report(const cube_state_t *state, const char *investigation_id, cube_report_t *out);
