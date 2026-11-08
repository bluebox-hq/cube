#include "demo.h"

#include <stdio.h>
#include <string.h>
#include <sys/time.h>

// Embedded by main/CMakeLists.txt (EMBED_TXTFILES, NUL terminated).
extern const char demo_a_start[] asm("_binary_tier_mcp_dynatrace_json_start");
extern const char demo_b_start[] asm("_binary_incident_json_start");
extern const char demo_c_start[] asm("_binary_tier_mcp_only_json_start");

static const char *const SCENARIOS[] = {demo_a_start, demo_b_start, demo_c_start};
#define N (int)(sizeof(SCENARIOS) / sizeof(SCENARIOS[0]))

int demo_scenario_count(void)
{
    return N;
}

bool demo_load(int index, cube_state_t *out)
{
    const char *json = SCENARIOS[((index % N) + N) % N];
    if (!cube_state_parse(json, (int)strlen(json), out)) {
        return false;
    }
    if (out->updated_at > 0) {
        struct timeval tv = {.tv_sec = out->updated_at + 60, .tv_usec = 0};
        settimeofday(&tv, NULL);
    }
    return true;
}

void demo_report(const cube_state_t *state, const char *investigation_id, cube_report_t *out)
{
    memset(out, 0, sizeof(*out));
    strlcpy(out->investigation_id, investigation_id, sizeof(out->investigation_id));
    const cs_investigation_t *inv = NULL;
    for (int i = 0; i < state->investigations.count; i++) {
        if (!strcmp(state->investigations.items[i].id, investigation_id)) {
            inv = &state->investigations.items[i];
        }
    }
    if (inv) {
        strlcpy(out->title, inv->title, sizeof(out->title));
        strlcpy(out->entity, inv->entity, sizeof(out->entity));
    } else {
        strlcpy(out->title, state->incident.title, sizeof(out->title));
        strlcpy(out->entity, state->incident.entity, sizeof(out->entity));
    }
    snprintf(out->summary, sizeof(out->summary),
        "Demo report. Bluebox correlated the signals around %s, checked recent deployments and "
        "traced the change that started it.",
        out->entity[0] ? out->entity : "the service");
    strlcpy(out->root_cause,
        "A configuration change in the last deployment raised latency on a downstream call. "
        "This text is synthetic.",
        sizeof(out->root_cause));
    strlcpy(out->recommendation, "Roll back the change, then add a check to the pipeline.",
        sizeof(out->recommendation));
    strlcpy(out->tracking_repo, "example/fabulous-app", sizeof(out->tracking_repo));
    out->tracking_number = 128;
}
