// Screen state machine. Every function here takes the LVGL lock itself and may
// be called from any task. Handlers run inside the LVGL task and must not block.
#pragma once

#include <stdbool.h>

#include <stdint.h>

#include "cube_state.h"

// Panel brightness in percent (bsp_display_brightness_set). Awake: the web panel's screen brightness
// (app_config, 80 % by default). Asleep: this, or the awake level if that is lower.
// 10 % made the sleep scene invisible on the real panel.
#define SLEEP_BRIGHTNESS 25

typedef enum {
    UI_PHASE_BOOT, // start-up greeting and checklist (ui_boot_*)
    UI_PHASE_SETUP_WIFI, // X4 QR to join the cube's network
    UI_PHASE_CONNECTING, // the same screen: joining Wi-Fi, time, cloud, first twin
    UI_PHASE_CLOUD_CODE, // type the 3-character code from scripts/deploy.sh
    UI_PHASE_PAIRING, // X6 code for the phone
    UI_PHASE_PAIRED, // X7 greeting, waits for the first twin
    UI_PHASE_LIVE // rendering the twin
} ui_phase_t;

// Talking to the cube (docs/adr/0008). Holding the screen for UI_VOICE_HOLD_MS starts listening, letting go
// sends; the voice task reports what follows. Not on the merge screen, where a hold merges (ADR 0004).
#define UI_VOICE_HOLD_MS 400
typedef enum {
    UI_VOICE_IDLE, // no voice screen; the previous screen is back
    UI_VOICE_LISTENING,
    UI_VOICE_THINKING,
    UI_VOICE_SPEAKING,
    UI_VOICE_ERROR,
} ui_voice_phase_t;
typedef enum {
    UI_VOICE_ERR_NONE,
    UI_VOICE_ERR_NO_SPEECH, // "Didn't catch that"
    UI_VOICE_ERR_NOT_SET_UP, // "Voice not set up"
    UI_VOICE_ERR_UNREACHABLE, // "Cloud unreachable"
    UI_VOICE_ERR_BUSY, // "Cloud busy", try again in a minute
} ui_voice_error_t;
typedef enum {
    UI_VOICE_PRESS, // the hold started: record
    UI_VOICE_RELEASE, // let go: send what was recorded
    UI_VOICE_CANCEL, // tapped away: stop listening, waiting or playing
    // A conversation (docs/adr/0009): the cube was picked up. Listen, send when the owner stops talking,
    // play the answer, listen again, until it is put down.
    UI_VOICE_PICKUP,
    UI_VOICE_PUTDOWN, // put down: stop listening (send what was said so); an answer already coming still
                      // plays
} ui_voice_event_t;

typedef struct {
    void (*on_get_report)(const char *investigation_id);
    // A hold started on a ready PR: the cloud should issue a hold token.
    void (*on_hold_start)(const cs_pr_t *pr);
    // The hold completed (1.5 s): merge with the token received earlier.
    void (*on_hold_complete)(const cs_pr_t *pr);
    void (*on_hold_cancel)(void);
    void (*on_screen)(const char *screen_id);
    void (*on_factory_reset)(void);
    // "Try demo" on the setup screen.
    void (*on_demo)(void);
    void (*on_cloud_code)(const char *code); // three characters, lower case
    // The sleep screen came up (true) or went away (false): dim or restore the panel. Runs in the
    // LVGL task, so it must only hand the work to another task.
    void (*on_sleep)(bool asleep);
    // Voice (see above). `session` numbers each hold; pass it back to ui_voice_post. Runs in the
    // LVGL task: hand the event to the voice task, never block.
    void (*on_voice)(ui_voice_event_t event, uint32_t session);
} ui_handlers_t;

void ui_init(const ui_handlers_t *handlers);
void ui_set_phase(ui_phase_t phase);
// Text under the phase screens: SSID for setup, pairing URL and code, device name, status lines.
void ui_set_setup_info(const char *ap_ssid);
void ui_set_pairing_info(const char *url, const char *code, int seconds_left);
void ui_set_status(const char *line); // short status on connecting/paired screens
void ui_set_identity(const char *wifi_ssid, const char *device_id);

// Start-up greeting (README "Start-up"): "Hi, <name>!" over a checklist of the steps below, each row
// appearing as its step starts, with a spinner while it runs and a check mark once done. Any task may
// call these; they do not touch flash. Ignored once ui_boot_finish() ran.
typedef enum {
    UI_BOOT_WAKE, // display and hardware
    UI_BOOT_WIFI,
    UI_BOOT_TIME, // SNTP
    UI_BOOT_CLOUD, // cloud hello / pairing, DPS, IoT Hub
    UI_BOOT_SIGNALS, // waiting for the first twin
} ui_boot_step_t;
#define UI_BOOT_FINAL_MS 1500 // "All caught up. Let's build." stays this long before the live screens
void ui_set_owner_name(const char *name); // UTF-8, "" = "Hi there!"
// `step` starts: earlier rows tick, later ones disappear (a step that has to be repeated).
void ui_boot_step(ui_boot_step_t step);
// `step` is retrying: its row turns amber with a humane `text` ("Azure isn't answering yet - ...").
void ui_boot_problem(ui_boot_step_t step, const char *text);
// `step` (and every earlier one) is done; later rows stay as they are.
void ui_boot_done(ui_boot_step_t step);
// Every step done: the last line, then whatever ui_set_phase() asked for after UI_BOOT_FINAL_MS.
void ui_boot_finish(void);
// Shows the DEMO badge above every screen.
void ui_set_demo(bool demo);
void ui_set_state(const cube_state_t *state);
void ui_show_report(const cube_report_t *report);
void ui_hold_result(bool merged, const char *message);
// Device-side overlays.
void ui_set_offline(bool offline);
void ui_set_paused(bool paused, int prs_waiting);
void ui_set_docked(bool docked, int battery_pct);
// A card above every screen for `seconds` (the web panel's one-time setup code, OTA progress).
// A new notice replaces the previous one; seconds <= 0 removes it. Unlike the other calls it
// waits only a moment for the screen: false means the screen is stuck and nothing was shown.
bool ui_show_notice(const char *title, const char *text, int seconds);
// The same, as a small two-line pill low on the screen (label, then value) that fades in and out and
// leaves the screen's content visible; for information, like the web panel address, not for prompts.
// Shares the one notice slot with ui_show_notice.
bool ui_show_notice_compact(const char *title, const char *text, int seconds);
// The cube moved (IMU). `lifted` is true while it is picked up. Any motion event stops the carousel and
// wakes the screen (first screen, manual); the carousel starts again once the cube has been still (and
// untouched) for 10 s.
void ui_note_motion(bool lifted);
// Voice task -> UI. These three never take the display lock: they store the value and an LVGL timer
// applies it within a frame or two. A post for an older session is ignored.
void ui_voice_post(uint32_t session, ui_voice_phase_t phase, ui_voice_error_t error);
void ui_voice_level(int level); // 0-100, microphone while listening, playback while speaking
void ui_voice_progress(int permille); // listening time used, 0-1000
// The cube was picked up (true) or put down (false) (hw/handheld.h, ADR 0009). Picking it up starts a
// conversation when talking on pickup is on and voice is allowed on the current screen; putting it down
// stops listening. Takes the display lock.
void ui_voice_hand(bool in_hand);
// Returns the current screen id for `reported.screen`.
const char *ui_screen_id(void);
// Returns the current Bluebox, GitHub or Agents context for the web panel.
const char *ui_context_id(void);
