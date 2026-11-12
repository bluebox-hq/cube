// Screen builders. Each returns a full-size root created on `parent`; ui.c owns
// navigation and lifetime. Row clicks deliver the item index as user data.
#pragma once

#include <stdbool.h>
#include <time.h>

#include "cube_state.h"
#include "lvgl.h"

typedef struct {
    lv_obj_t *root;
    lv_obj_t *ring; // progress arc on the merge screen
    lv_obj_t *status; // status label on connecting / paired screens
    lv_obj_t *code; // pairing code label
    lv_obj_t *footer;
    lv_obj_t *slots[3]; // cloud code characters
} screen_t;

// Start-up greeting and checklist (boot and connecting phases). One row per step, in order; a row is
// hidden until its step starts. ui.c owns the model and fills in the texts.
#define BOOT_ROWS 5
#define BOOT_TEXT 80
#define BOOT_NAME 40 // the owner's name, UTF-8 (app_config.h, APP_CFG_NAME)
typedef enum { BOOT_ROW_HIDDEN, BOOT_ROW_ACTIVE, BOOT_ROW_PROBLEM, BOOT_ROW_DONE } boot_row_state_t;
typedef struct {
    char name[BOOT_NAME]; // "" greets "Hi there!"
    boot_row_state_t state[BOOT_ROWS];
    char text[BOOT_ROWS][BOOT_TEXT];
    bool finished; // every step done: the last line, "All caught up. Let's build."
} boot_view_t;
screen_t screen_boot(lv_obj_t *parent, const boot_view_t *v);
// The model changed: new rows fade in, the rest change in place (no rebuild, the spinner keeps turning).
void screen_boot_update(const boot_view_t *v);
screen_t screen_setup_wifi(lv_obj_t *parent, const char *ap_ssid, lv_event_cb_t on_demo);
// Three-character cloud code (scripts/deploy.sh prints it). Keys deliver LV_EVENT_VALUE_CHANGED.
screen_t screen_cloud_code(lv_obj_t *parent, const char *typed, const char *note, lv_event_cb_t on_key);
screen_t screen_pairing(lv_obj_t *parent, const char *url, const char *code, int seconds_left);
screen_t screen_paired(
    lv_obj_t *parent, const cube_state_t *state, const char *wifi_ssid, const char *device_id);

// Context screens. They take the background and ring of theme_context(); ui.c adds the page dots.
screen_t screen_pickup(lv_obj_t *parent, const cube_state_t *s, time_t now);
screen_t screen_investigations(lv_obj_t *parent, const cube_state_t *s, time_t now, lv_event_cb_t on_row);
screen_t screen_routines(lv_obj_t *parent, const cube_state_t *s);
screen_t screen_findings(lv_obj_t *parent, const cube_state_t *s, time_t now);
screen_t screen_environment(lv_obj_t *parent, const cube_state_t *s, time_t now);
screen_t screen_history(lv_obj_t *parent, const cube_state_t *s);
screen_t screen_prs(lv_obj_t *parent, const cube_state_t *s, lv_event_cb_t on_row);
screen_t screen_merge(lv_obj_t *parent, const cs_pr_t *pr, bool paused);
screen_t screen_issues(lv_obj_t *parent, const cube_state_t *s, time_t now);
// Coding agents (ADR 0007): Claude Code and Copilot sessions. Nothing on it is actionable.
screen_t screen_agents(lv_obj_t *parent, const cube_state_t *s, time_t now);

screen_t screen_report_loading(lv_obj_t *parent, const cs_investigation_t *inv);
screen_t screen_report(lv_obj_t *parent, const cube_report_t *r, lv_event_cb_t on_button);
screen_t screen_message(
    lv_obj_t *parent, const char *symbol, uint32_t color, const char *title, const char *text);

// Overlays (device-side states and the incident mode).
screen_t screen_incident(lv_obj_t *parent, const cube_state_t *s, lv_event_cb_t on_button);
screen_t screen_paused(lv_obj_t *parent, int prs_waiting);
screen_t screen_offline(lv_obj_t *parent, time_t last_update, time_t now, const char *ssid);
// Sleep clock (docs/design SleepClockA): weekday, HH:MM, date and the counters of active investigations,
// open PRs and coding-agent sessions waiting for the owner, on black. It runs itself: one LVGL timer
// every 2.5 s drifts the colours and opacities, keeps the clock current and shifts the layout a few px
// once a minute against burn-in.
screen_t screen_sleep(lv_obj_t *parent, const cube_state_t *s);
// A new twin while asleep: the counters follow it (no rebuild of the screen).
void screen_sleep_set_state(const cube_state_t *s);
// The owner picked the cube up or touched it: what is new now counts as seen on the sleep clock.
void screen_sleep_mark_seen(const cube_state_t *s);
// No screen has cloud data: a breathing cube sends out radar rings ("Waiting for signals") above
// one source at a time, morphing every 2.5 s through Bluebox, GitHub and, when the section exists,
// Coding agents: its icon, name and status ("ok" in its context colour, "error" in C_RED,
// "not connected" in C_DIM).
screen_t screen_waiting(lv_obj_t *parent, const cube_state_t *s);

// Whether a context screen has cloud data to show. Screens without data leave the rotation.
bool screen_has_data_pickup(const cube_state_t *s);
bool screen_has_data_investigations(const cube_state_t *s);
bool screen_has_data_routines(const cube_state_t *s);
bool screen_has_data_findings(const cube_state_t *s);
bool screen_has_data_environment(const cube_state_t *s);
bool screen_has_data_history(const cube_state_t *s);
bool screen_has_data_prs(const cube_state_t *s);
bool screen_has_data_issues(const cube_state_t *s);
bool screen_has_data_agents(const cube_state_t *s);
