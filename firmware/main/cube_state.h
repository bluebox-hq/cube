// In-memory mirror of `properties.desired.cube` (contracts/cube-state.schema.json, v1).
// The firmware only renders this; it never derives product state on its own.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#define CS_SHORT 48
#define CS_TITLE 96
#define CS_TEXT 160
#define CS_MAX_ITEMS 6
#define CS_MAX_FINDINGS 4
#define CS_SPARK 18
#define CS_HISTORY 30
#define CS_MAX_AGENTS 4

typedef enum { CS_SECTION_OK, CS_SECTION_UNAVAILABLE, CS_SECTION_MISSING } cs_section_state_t;

typedef enum {
    CS_REASON_NONE,
    CS_REASON_NOT_SUPPORTED,
    CS_REASON_DYNATRACE_NOT_CONNECTED,
    CS_REASON_SOURCE_ERROR
} cs_reason_t;

// Ordered: compare with >= CS_SEV_HIGH for "high or worse".
typedef enum { CS_SEV_NONE, CS_SEV_LOW, CS_SEV_MEDIUM, CS_SEV_HIGH, CS_SEV_CRITICAL } cs_severity_t;

// CS_LED_GREY (dim neutral, an unavailable source) is used by the top fields only.
typedef enum {
    CS_LED_OFF,
    CS_LED_BLUE,
    CS_LED_WHITE,
    CS_LED_GREEN,
    CS_LED_AMBER,
    CS_LED_RED,
    CS_LED_GREY
} cs_led_color_t;
typedef enum { CS_PAT_SOLID, CS_PAT_BREATHE, CS_PAT_PULSE, CS_PAT_SPIN } cs_led_pattern_t;

typedef struct {
    cs_led_color_t color;
    cs_led_pattern_t pattern;
    cs_led_color_t alt; // top fields only: second colour to alternate with, CS_LED_OFF = none
} cs_led_t;

// `leds.fields`, left to right as labelled on the lid (ADR 0010).
typedef enum { CS_FIELD_OBSERVE, CS_FIELD_REPO, CS_FIELD_CODING, CS_FIELD_COUNT } cs_field_t;

// `sources.<name>.status`. Anything but "ok" or "not_connected" (an error, an unknown value, or no
// entry at all although the contract requires one) is CS_SOURCE_ERROR.
typedef enum { CS_SOURCE_ERROR, CS_SOURCE_OK, CS_SOURCE_NOT_CONNECTED } cs_source_status_t;

// Status of a service on the Environment screen (ADR 0021).
typedef enum { CS_SERVICE_OK, CS_SERVICE_SLOW, CS_SERVICE_FAILING } cs_service_status_t;
#define CS_MAX_SERVICES 3

typedef struct {
    bool ok;
    cs_source_status_t status;
    time_t last_ok_at;
} cs_source_t;

typedef struct {
    char id[CS_SHORT];
    char title[CS_TITLE];
    char entity[CS_SHORT];
    char status[CS_SHORT]; // investigating | resolved | escalated | ...
    cs_severity_t severity;
    time_t updated_at;
    bool is_new;
} cs_investigation_t;

typedef struct {
    char id[CS_SHORT];
    char title[CS_TITLE];
    char entity[CS_SHORT];
    char category[CS_SHORT];
    char status[CS_SHORT];
    char investigation_id[CS_SHORT];
    cs_severity_t severity;
    time_t started_at;
} cs_finding_t;

typedef struct {
    char repo[CS_SHORT];
    int number;
    char title[CS_TITLE];
    char status[CS_SHORT]; // ready | running | review | changes_requested | draft | failed
    char sha[CS_SHORT];
    char risk[CS_SHORT];
    int approvals_n, approvals_of;
    int checks_n, checks_of;
    char checks_state[CS_SHORT]; // passing | running | failing; "" = no check runs, or an older cloud
    int comments; // conversation plus review comments
    int additions, deletions, files;
    bool by_bluebox;
    bool is_new;
    time_t updated_at;
} cs_pr_t;

typedef struct {
    char repo[CS_SHORT];
    int number;
    char title[CS_TITLE];
    char kind[CS_SHORT]; // assigned | review_requested
    char type[24]; // the issue's type for its badge (Bug, Feature, Task, custom); "" = none
    cs_severity_t severity;
    bool by_bluebox;
    bool is_new;
    time_t updated_at;
} cs_issue_t;

typedef struct {
    cs_section_state_t state;
    cs_reason_t reason;
    int n, of;
} cs_counter_t;

// One coding-agent session (ADR 0007). Names, states and a title (ADR 0023); the cloud never sends prompts or
// commands.
typedef struct {
    char id[CS_SHORT];
    char source[16]; // claude_code | copilot
    char project[CS_SHORT];
    char title[CS_TEXT]; // session title (Claude Code, opt-in), at most 48 characters = 144 bytes; empty =
                         // show project
    char state[24]; // working | needs_approval | needs_answer | needs_review | done | failed | idle
    char detail[CS_SHORT]; // tool name, "PR #41", "issue #12", error kind
    time_t since;
    time_t updated_at;
} cs_agent_t;

typedef struct {
    int v;
    time_t updated_at;
    bool incident_mode;
    bool auto_merge_paused;

    cs_led_t leds[4]; // front, back, left, right
    // false: an older cloud without `leds.fields`; the fields keep their neutral fallback.
    bool fields_present;
    cs_led_t fields[CS_FIELD_COUNT];
    struct {
        cs_source_t bluebox, github, dynatrace;
        bool dynatrace_present;
        char workspace[CS_SHORT];
    } sources;

    struct {
        float autonomy;
        int merged, total, reverted;
        time_t away_since;
        int away_findings, away_reports, away_prs;
    } pickup;

    struct {
        cs_section_state_t state;
        cs_reason_t reason;
        int total, fresh;
        int count;
        cs_investigation_t items[CS_MAX_ITEMS];
    } investigations;

    struct {
        cs_section_state_t state;
        cs_reason_t reason;
        char basis[CS_SHORT];
        int total, fresh;
        bool auto_investigations;
        bool has_featured;
        cs_finding_t featured;
        int count;
        cs_finding_t items[CS_MAX_FINDINGS];
    } findings;

    struct {
        cs_section_state_t state;
        cs_reason_t reason;
    } routines;

    struct {
        cs_counter_t attention_services, attention_entities;
        int kubernetes; // -1 when the twin does not carry it (Bluebox-only tier)
        struct {
            cs_section_state_t state;
            int requests_per_min;
            float spark[CS_SPARK];
        } traffic;
        struct {
            cs_section_state_t state;
            int events_per_min;
            int sources_n, sources_of;
            time_t last_event_at;
            float spark[CS_SPARK];
        } telemetry;
        // Top services (ADR 0021), worst first. Kept small: three copies of the state live in internal RAM
        // (ADR 0012), so the name is cut at 31 bytes and the sparkline is 0..255 instead of floats.
        struct {
            cs_section_state_t state; // CS_SECTION_MISSING from an older cloud
            cs_reason_t reason;
            int count;
            int healthy; // measured, ok and not listed
            struct {
                char name[32];
                cs_service_status_t status;
                int requests_per_min;
                float error_rate; // 0..1
                int p95_ms; // -1 = not measured
                uint8_t spark[CS_SPARK];
            } items[CS_MAX_SERVICES];
        } services;
    } environment;

    struct {
        int days, issues_opened, issues_closed, prs_merged, prs_open;
        int issues_per_day[CS_HISTORY];
        int prs_per_day[CS_HISTORY];
        int count;
    } history;

    struct {
        int pr_count;
        cs_pr_t prs[CS_MAX_ITEMS];
        int issue_count;
        cs_issue_t issues[CS_MAX_ITEMS];
    } github;

    // Coding agents context (ADR 0007). CS_SECTION_MISSING when no agent source is connected.
    struct {
        cs_section_state_t state;
        cs_reason_t reason;
        char hero[16]; // need_you | failed | working | sessions
        int waiting, failed, working, total;
        int count;
        cs_agent_t items[CS_MAX_AGENTS];
    } agents;

    struct {
        bool present;
        char investigation_id[CS_SHORT];
        char entity[CS_SHORT];
        char title[CS_TITLE];
        char detail[CS_TEXT];
        time_t since;
    } incident;
} cube_state_t;

// Report reply (C2D `report`), kept separately from the twin.
typedef struct {
    char request_id[CS_SHORT];
    char investigation_id[CS_SHORT];
    char title[CS_TITLE];
    char entity[CS_SHORT];
    char summary[601];
    char root_cause[601];
    char recommendation[601];
    char tracking_repo[CS_SHORT];
    int tracking_number;
    bool truncated;
} cube_report_t;

// Parses the `cube` object (already extracted from the twin). Unknown fields are
// ignored, missing ones leave their section in CS_SECTION_MISSING. Returns false
// when the document is not an object or has an unsupported major version.
struct cJSON;
bool cube_state_parse(const char *json, int len, cube_state_t *out);
bool cube_state_parse_obj(const struct cJSON *cube, cube_state_t *out);
bool cube_report_parse(const char *json, int len, cube_report_t *out);
bool cube_report_parse_obj(const struct cJSON *obj, cube_report_t *out);

time_t cube_state_parse_time(const char *iso8601);
cs_severity_t cube_state_parse_severity(const char *s);
// needs_approval, needs_answer or needs_review: the session waits for the owner.
bool cube_state_agent_needs_owner(const cs_agent_t *a);
const char *cube_state_severity_label(cs_severity_t s);
// "3 min", "2 h", "5 d" relative to now; "" when unknown.
void cube_state_age(time_t at, time_t now, char *buf, int cap);
