#include "ui/ui.h"

#include <ctype.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "bsp/esp32_s3_touch_amoled_1_75.h"
#include "esp_log.h"
#include "lvgl.h"

#include "app_config.h"
#include "ui/screens.h"
#include "ui/theme.h"
#include "ui/voice_screen.h"
#include "ui/widgets.h"

static const char *TAG = "ui";

#define HOLD_MS 1500
#define QUIET_MS 10000 // still and untouched this long: the carousel starts
#define CAROUSEL_TICK_MS 250
#define CAROUSEL_TICKER_MAX_MS 16000 // longest a ticker may hold a carousel screen
#define SLEEP_PERIOD_MS 50 // animation and refresh period while asleep (the sleep scene moves slowly)
#define NOTICE_LOCK_MS 2000 // a notice waits this long for the screen, then is dropped

typedef enum { CTX_BLUEBOX, CTX_GITHUB, CTX_AGENTS, CTX_COUNT } ctx_t;
typedef enum { DETAIL_NONE, DETAIL_REPORT_LOADING, DETAIL_REPORT, DETAIL_MERGE, DETAIL_MESSAGE } detail_t;

// The screens of each context, in swipe order. Screens without cloud data are skipped.
typedef enum {
    SCR_NONE = -1,
    SCR_PICKUP,
    SCR_INVESTIGATIONS,
    SCR_ROUTINES,
    SCR_FINDINGS,
    SCR_ENVIRONMENT,
    SCR_HISTORY,
    SCR_PRS,
    SCR_ISSUES,
    SCR_AGENTS, // coding agents (ADR 0007)
} scr_t;

#define CTX_MAX 6
static const scr_t CTX_SCREENS[CTX_COUNT][CTX_MAX] = {
    {SCR_PICKUP, SCR_INVESTIGATIONS, SCR_ROUTINES, SCR_FINDINGS, SCR_ENVIRONMENT, SCR_HISTORY},
    {SCR_PRS, SCR_ISSUES, SCR_NONE, SCR_NONE, SCR_NONE, SCR_NONE},
    {SCR_AGENTS, SCR_NONE, SCR_NONE, SCR_NONE, SCR_NONE, SCR_NONE},
};

static ui_handlers_t s_h;
static ui_phase_t s_phase = UI_PHASE_BOOT;
static cube_state_t s_state;
static bool s_have_state;
static ctx_t s_ctx = CTX_BLUEBOX;
static scr_t s_cur[CTX_COUNT] = {SCR_PICKUP, SCR_PRS, SCR_AGENTS}; // the screen shown in each context

// Carousel and sleep.
static bool s_carousel; // advancing on its own
static lv_obj_t *s_progress; // progress arc on the current screen
static uint32_t s_progress_at; // lv_tick when the current carousel screen started
static uint32_t s_motion_at; // lv_tick of the last IMU movement
static bool s_lifted;
static bool s_asleep;
static uint32_t s_changed_at; // lv_tick of the last meaningful change in the twin
static uint32_t s_signature; // of the meaningful twin content
static detail_t s_detail = DETAIL_NONE;
static int s_detail_index;
static cube_report_t s_report;
static char s_msg_title[48], s_msg_text[160], s_msg_symbol[8];
static uint32_t s_msg_color;

static bool s_offline, s_paused, s_docked = true;
static int s_paused_prs;
static char s_ap_ssid[40] = "Bluebox-Cube";
static char s_wifi_ssid[40];
static char s_device_id[64];
static char s_pair_url[256], s_pair_code[16];
static int s_pair_seconds;
static char s_status[96];
static char s_cloud_code[4];

// Start-up checklist (screen_boot). The boot screen stays up for UI_BOOT_FINAL_MS after the last line
// even when the phase is already LIVE (s_boot_hold).
static boot_view_t s_boot = {.state = {BOOT_ROW_ACTIVE}, .text = {"Waking up"}};
static bool s_boot_built; // the screen on display is the boot screen
static bool s_boot_hold;
static const char *const BOOT_ACTIVE_TEXT[BOOT_ROWS] = {"Waking up", "Connecting to Wi-Fi",
    "Checking the time", "Reaching the control plane in Azure", "Catching up on your signals"};
static const char *const BOOT_DONE_TEXT[BOOT_ROWS] = {
    "Awake", NULL, "Time checked", "Connected to Azure", "Got your signals"};

static screen_t s_scr; // current content screen
static lv_obj_t *s_overlay; // offline / paused overlay above the content
static char s_screen_id[24] = "boot";
static lv_timer_t *s_timer;
static bool s_holding;
// The hold completed and the merge went to the cloud; the merge detail waits for ui_hold_result. Only
// meaningful while s_detail is DETAIL_MERGE.
static bool s_merging;

// Voice (docs/adr/0008). The voice task posts into the atomics; voice_tick applies them in the LVGL task.
#define VOICE_TICK_MS 40
#define VOICE_MOVE_PX 30 // a hold that wandered further is a slow swipe, not a question
#define VOICE_ERROR_MS 3500 // an error screen goes by itself
#define VOICE_STUCK_MS 45000 // no word from the voice task this long while thinking: give up
static ui_voice_phase_t s_voice = UI_VOICE_IDLE; // what is shown
static uint32_t s_voice_session; // the hold the voice screen belongs to
static uint32_t s_voice_applied; // the last post applied
static uint32_t s_voice_shown_at;
static bool s_voice_touch; // the finger that started listening is still down
static bool s_voice_conversation; // the voice screen belongs to a pick-up conversation (ADR 0009)
static lv_indev_t *s_voice_indev;
static lv_point_t s_press_at;
static lv_obj_t *s_voice_root;
static _Atomic uint32_t s_voice_posted; // session << 8 | error << 4 | phase
static _Atomic int s_voice_level_in;
static _Atomic int s_voice_progress_in;

// ------------------------------------------------------------------ helpers

static void lock(void)
{
    // The adapter treats a negative timeout as "wait forever"; 0 would fail at once.
    bsp_display_lock((uint32_t)-1);
}

// For callers that must not hang when the screen is stuck (the web panel's HTTP task).
static bool try_lock(uint32_t timeout_ms)
{
    return bsp_display_lock(timeout_ms) == ESP_OK;
}

static void unlock(void)
{
    bsp_display_unlock();
}

static void set_screen_id(const char *id)
{
    if (strcmp(s_screen_id, id) != 0) {
        strlcpy(s_screen_id, id, sizeof(s_screen_id));
        if (s_h.on_screen) {
            s_h.on_screen(s_screen_id);
        }
    }
}

static bool tapped(void)
{
    // A swipe also ends with LV_EVENT_CLICKED; ignore those.
    return lv_indev_get_gesture_dir(lv_indev_active()) == LV_DIR_NONE;
}

static const cs_investigation_t *investigation_at(int i)
{
    if (!s_have_state || i < 0 || i >= s_state.investigations.count) {
        return NULL;
    }
    return &s_state.investigations.items[i];
}

static const cs_pr_t *pr_at(int i)
{
    if (!s_have_state || i < 0 || i >= s_state.github.pr_count) {
        return NULL;
    }
    return &s_state.github.prs[i];
}

// slide: 0 replace in place, +1/-1 from the right/left (same context), +2/-2 from below/above (other
// context).
#define SLIDE_NEXT 1
#define SLIDE_PREV (-1)
#define SLIDE_UP 2
#define SLIDE_DOWN (-2)
static void render(int slide);
static void notice_follow_context(void);

// ------------------------------------------------------------------ rotation

static bool has_data(scr_t k)
{
    if (!s_have_state) {
        return false;
    }
    switch (k) {
    case SCR_PICKUP:
        return screen_has_data_pickup(&s_state);
    case SCR_INVESTIGATIONS:
        return screen_has_data_investigations(&s_state);
    case SCR_ROUTINES:
        return screen_has_data_routines(&s_state);
    case SCR_FINDINGS:
        return screen_has_data_findings(&s_state);
    case SCR_ENVIRONMENT:
        return screen_has_data_environment(&s_state);
    case SCR_HISTORY:
        return screen_has_data_history(&s_state);
    case SCR_PRS:
        return screen_has_data_prs(&s_state);
    case SCR_ISSUES:
        return screen_has_data_issues(&s_state);
    case SCR_AGENTS:
        return screen_has_data_agents(&s_state);
    default:
        return false;
    }
}

// The screens of `c` that have data, in order. Returns how many.
static int ctx_list(ctx_t c, scr_t out[CTX_MAX])
{
    int n = 0;
    for (int i = 0; i < CTX_MAX; i++) {
        if (CTX_SCREENS[c][i] != SCR_NONE && has_data(CTX_SCREENS[c][i])) {
            out[n++] = CTX_SCREENS[c][i];
        }
    }
    return n;
}

static ctx_t ctx_of(scr_t k)
{
    return k >= SCR_AGENTS ? CTX_AGENTS : k >= SCR_PRS ? CTX_GITHUB : CTX_BLUEBOX;
}

static int index_in(const scr_t *list, int n, scr_t k)
{
    for (int i = 0; i < n; i++) {
        if (list[i] == k) {
            return i;
        }
    }
    return -1;
}

// Keeps the current context and screen on something that has data; moves to the next screen of the
// same context (or the other context) when the current one lost its data. False: nothing to show.
static bool settle_current(void)
{
    for (int tries = 0; tries < CTX_COUNT; tries++) {
        scr_t list[CTX_MAX];
        int n = ctx_list(s_ctx, list);
        if (n > 0) {
            if (index_in(list, n, s_cur[s_ctx]) < 0) {
                // The next screen after the one that went away, in swipe order.
                scr_t pick = list[0];
                for (int i = 0; i < CTX_MAX; i++) {
                    scr_t k = CTX_SCREENS[s_ctx][i];
                    if (k != SCR_NONE && k > s_cur[s_ctx] && index_in(list, n, k) >= 0) {
                        pick = k;
                        break;
                    }
                }
                s_cur[s_ctx] = pick;
            }
            return true;
        }
        s_ctx = (ctx_t)((s_ctx + 1) % CTX_COUNT);
    }
    return false;
}

static void go_to(scr_t k)
{
    s_ctx = ctx_of(k);
    s_cur[s_ctx] = k;
}

static void go_first(void)
{
    s_ctx = CTX_BLUEBOX;
    scr_t list[CTX_MAX];
    if (ctx_list(CTX_BLUEBOX, list) > 0) {
        s_cur[CTX_BLUEBOX] = list[0];
    }
    settle_current();
}

// Next (+1) or previous (-1) screen within the context. Returns false with one screen only.
static bool step_screen(int dir)
{
    scr_t list[CTX_MAX];
    int n = ctx_list(s_ctx, list);
    if (n < 2) {
        return false;
    }
    int i = index_in(list, n, s_cur[s_ctx]);
    i = i < 0 ? 0 : (i + dir + n) % n;
    s_cur[s_ctx] = list[i];
    return true;
}

// The next (+1) or previous (-1) context that has any screen; contexts without data are skipped.
static bool step_context(int dir)
{
    scr_t list[CTX_MAX];
    for (int c = 1; c < CTX_COUNT; c++) {
        ctx_t other = (ctx_t)((s_ctx + dir * c + CTX_COUNT) % CTX_COUNT);
        if (ctx_list(other, list) > 0) {
            s_ctx = other;
            return settle_current();
        }
    }
    return false;
}

static const theme_ctx_t *ctx_theme(ctx_t c)
{
    return c == CTX_AGENTS ? &THEME_CTX_AGENT : c == CTX_GITHUB ? &THEME_CTX_GITHUB : &THEME_CTX_BLUEBOX;
}

// ------------------------------------------------------------------ hold to merge

static void hold_exec(void *var, int32_t v)
{
    lv_arc_set_value(var, v);
}

static void hold_done(lv_anim_t *a)
{
    (void)a;
    if (!s_holding) {
        return;
    }
    s_holding = false;
    const cs_pr_t *pr = pr_at(s_detail_index);
    if (pr && s_h.on_hold_complete) {
        if (s_scr.footer) {
            lv_label_set_text(s_scr.footer, "merging...");
        }
        s_merging = true;
        s_h.on_hold_complete(pr);
    }
}

static void on_merge_press(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    const cs_pr_t *pr = pr_at(s_detail_index);
    // While a merge is in flight the list may already have moved on: s_detail_index can name another PR.
    if (!pr || strcmp(pr->status, "ready") != 0 || s_paused || !s_scr.ring || s_merging) {
        return;
    }
    if (code == LV_EVENT_PRESSED) {
        s_holding = true;
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, s_scr.ring);
        lv_anim_set_exec_cb(&a, hold_exec);
        lv_anim_set_values(&a, 0, 1000);
        lv_anim_set_duration(&a, HOLD_MS);
        lv_anim_set_completed_cb(&a, hold_done);
        lv_anim_start(&a);
        if (s_h.on_hold_start) {
            s_h.on_hold_start(pr);
        }
    } else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && s_holding) {
        s_holding = false;
        lv_anim_delete(s_scr.ring, hold_exec);
        lv_arc_set_value(s_scr.ring, 0);
        if (s_h.on_hold_cancel) {
            s_h.on_hold_cancel();
        }
    }
}

// ------------------------------------------------------------------ events

static void on_investigation_row(lv_event_t *e)
{
    if (!tapped()) {
        return;
    }
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    const cs_investigation_t *inv = investigation_at(i);
    if (!inv) {
        return;
    }
    s_detail = DETAIL_REPORT_LOADING;
    s_detail_index = i;
    render(1);
    if (s_h.on_get_report) {
        s_h.on_get_report(inv->id);
    }
}

static void on_pr_row(lv_event_t *e)
{
    if (!tapped()) {
        return;
    }
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!pr_at(i)) {
        return;
    }
    s_detail = DETAIL_MERGE;
    s_detail_index = i;
    s_merging = false;
    render(1);
}

static void show_message(const char *symbol, uint32_t color, const char *title, const char *text)
{
    strlcpy(s_msg_symbol, symbol, sizeof(s_msg_symbol));
    s_msg_color = color;
    strlcpy(s_msg_title, title, sizeof(s_msg_title));
    strlcpy(s_msg_text, text, sizeof(s_msg_text));
    s_detail = DETAIL_MESSAGE;
    render(1);
}

static void on_demo_button(lv_event_t *e)
{
    (void)e;
    if (tapped() && s_h.on_demo) {
        s_h.on_demo();
    }
}

static void on_code_key(lv_event_t *e)
{
    lv_obj_t *kb = lv_event_get_target(e);
    uint32_t id = lv_buttonmatrix_get_selected_button(kb);
    const char *txt = id == LV_BUTTONMATRIX_BUTTON_NONE ? NULL : lv_buttonmatrix_get_button_text(kb, id);
    if (!txt) {
        return;
    }
    size_t n = strlen(s_cloud_code);
    if (!strcmp(txt, LV_SYMBOL_BACKSPACE)) {
        if (n > 0) {
            s_cloud_code[n - 1] = '\0';
        }
    } else if (!strcmp(txt, "OK")) {
        if (n == 3 && s_h.on_cloud_code) {
            char code[4];
            for (int i = 0; i < 4; i++) {
                code[i] = (char)((s_cloud_code[i] >= 'A' && s_cloud_code[i] <= 'Z') ? s_cloud_code[i] + 32
                                                                                    : s_cloud_code[i]);
            }
            s_h.on_cloud_code(code);
        }
        return;
    } else if (n < 3 && strlen(txt) == 1) {
        s_cloud_code[n] = txt[0];
        s_cloud_code[n + 1] = '\0';
    }
    n = strlen(s_cloud_code);
    for (int i = 0; i < 3; i++) {
        if (s_scr.slots[i]) {
            char c[2] = {i < (int)n ? s_cloud_code[i] : '\0', '\0'};
            lv_label_set_text(s_scr.slots[i], c);
            lv_obj_set_style_border_color(
                lv_obj_get_parent(s_scr.slots[i]), C(i == (int)n ? C_BLUE : C_LINE2), 0);
        }
    }
}

static void on_report_button(lv_event_t *e)
{
    if (!tapped()) {
        return;
    }
    int which = (int)(intptr_t)lv_event_get_user_data(e);
    show_message(LV_SYMBOL_AUDIO, C_BLUE, which == 1 ? "Read aloud" : "Reply",
        "Not on the cube yet. Hold the screen to ask a question.\nSwipe to go back.");
}

static void on_incident_button(lv_event_t *e)
{
    if (!tapped()) {
        return;
    }
    int which = (int)(intptr_t)lv_event_get_user_data(e);
    if (which == 1 && s_state.incident.investigation_id[0]) {
        // Find the investigation in the list for the loading screen; fall back to a synthetic one.
        s_detail_index = -1;
        for (int i = 0; i < s_state.investigations.count; i++) {
            if (!strcmp(s_state.investigations.items[i].id, s_state.incident.investigation_id)) {
                s_detail_index = i;
            }
        }
        s_detail = DETAIL_REPORT_LOADING;
        render(1);
        if (s_h.on_get_report) {
            s_h.on_get_report(s_state.incident.investigation_id);
        }
    } else {
        show_message(LV_SYMBOL_AUDIO, C_BLUE, "Ask", "Hold the screen, ask, then let go.\nSwipe to go back.");
    }
}

static void on_gesture(lv_event_t *e)
{
    (void)e;
    lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
    if (s_phase != UI_PHASE_LIVE || s_voice != UI_VOICE_IDLE) {
        return;
    }
    if (s_asleep) {
        return; // the touch itself wakes the screen (carousel_tick)
    }
    if (s_detail != DETAIL_NONE) {
        if (s_holding) {
            s_holding = false;
            if (s_h.on_hold_cancel) {
                s_h.on_hold_cancel();
            }
        }
        s_detail = DETAIL_NONE;
        render(-1);
        return;
    }
    if (s_have_state && s_state.incident_mode) {
        return; // the incident stays until the cloud clears it
    }
    switch (dir) {
    case LV_DIR_LEFT:
        if (step_screen(1)) {
            render(SLIDE_NEXT);
        }
        break;
    case LV_DIR_RIGHT:
        if (step_screen(-1)) {
            render(SLIDE_PREV);
        }
        break;
    case LV_DIR_TOP:
    case LV_DIR_BOTTOM:
        if (step_context(dir == LV_DIR_TOP ? 1 : -1)) {
            render(dir == LV_DIR_TOP ? SLIDE_UP : SLIDE_DOWN);
        }
        break;
    default:
        break;
    }
}

// ------------------------------------------------------------------ rendering

// The start-up greeting covers booting, connecting, a live phase before the first twin, and the last
// line's moment after it.
static bool boot_on_screen(void)
{
    return s_boot_hold || s_phase == UI_PHASE_BOOT || s_phase == UI_PHASE_CONNECTING ||
        (s_phase == UI_PHASE_LIVE && !s_have_state);
}

static screen_t build_content(lv_obj_t *parent)
{
    time_t now = time(NULL);
    s_boot_built = false;
    if (boot_on_screen()) {
        set_screen_id(s_phase == UI_PHASE_BOOT ? "boot" : "connecting");
        s_boot_built = true;
        return screen_boot(parent, &s_boot);
    }
    switch (s_phase) {
    case UI_PHASE_SETUP_WIFI:
        set_screen_id("setup_wifi");
        return screen_setup_wifi(parent, s_ap_ssid, on_demo_button);
    case UI_PHASE_CLOUD_CODE:
        set_screen_id("cloud_code");
        return screen_cloud_code(parent, s_cloud_code, s_status, on_code_key);
    case UI_PHASE_PAIRING:
        set_screen_id("pairing");
        return screen_pairing(parent, s_pair_url, s_pair_code, s_pair_seconds);
    case UI_PHASE_PAIRED:
        set_screen_id("paired");
        return screen_paired(parent, s_have_state ? &s_state : NULL, s_wifi_ssid, s_device_id);
    default:
        break;
    }
    if (s_asleep) {
        set_screen_id("sleep");
        return screen_sleep(parent, &s_state);
    }
    theme_set_context(ctx_theme(s_ctx));
    switch (s_detail) {
    case DETAIL_REPORT_LOADING: {
        set_screen_id("report");
        const cs_investigation_t *inv = investigation_at(s_detail_index);
        cs_investigation_t fallback = {0};
        if (!inv) {
            strlcpy(fallback.title, s_state.incident.title, sizeof(fallback.title));
            strlcpy(fallback.entity, s_state.incident.entity, sizeof(fallback.entity));
            inv = &fallback;
        }
        return screen_report_loading(parent, inv);
    }
    case DETAIL_REPORT:
        set_screen_id("report");
        return screen_report(parent, &s_report, on_report_button);
    case DETAIL_MERGE: {
        set_screen_id("merge");
        const cs_pr_t *pr = pr_at(s_detail_index);
        screen_t sc = screen_merge(parent, pr, s_paused || s_state.auto_merge_paused);
        lv_obj_add_flag(sc.root, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(sc.root, on_merge_press, LV_EVENT_PRESSED, NULL);
        lv_obj_add_event_cb(sc.root, on_merge_press, LV_EVENT_RELEASED, NULL);
        lv_obj_add_event_cb(sc.root, on_merge_press, LV_EVENT_PRESS_LOST, NULL);
        return sc;
    }
    case DETAIL_MESSAGE:
        set_screen_id("message");
        return screen_message(parent, s_msg_symbol, s_msg_color, s_msg_title, s_msg_text);
    default:
        break;
    }
    if (s_state.incident_mode && s_state.incident.present) {
        set_screen_id("incident");
        return screen_incident(parent, &s_state, on_incident_button);
    }
    if (!settle_current()) {
        set_screen_id("empty");
        return screen_waiting(parent, &s_state);
    }
    theme_set_context(ctx_theme(s_ctx));
    screen_t sc;
    switch (s_cur[s_ctx]) {
    case SCR_PICKUP:
        set_screen_id("pickup");
        sc = screen_pickup(parent, &s_state, now);
        break;
    case SCR_INVESTIGATIONS:
        set_screen_id("investigations");
        sc = screen_investigations(parent, &s_state, now, on_investigation_row);
        break;
    case SCR_ROUTINES:
        set_screen_id("routines");
        sc = screen_routines(parent, &s_state);
        break;
    case SCR_FINDINGS:
        set_screen_id("findings");
        sc = screen_findings(parent, &s_state, now);
        break;
    case SCR_ENVIRONMENT:
        set_screen_id("environment");
        sc = screen_environment(parent, &s_state, now);
        break;
    case SCR_HISTORY:
        set_screen_id("history");
        sc = screen_history(parent, &s_state);
        break;
    case SCR_PRS:
        set_screen_id("prs");
        sc = screen_prs(parent, &s_state, on_pr_row);
        break;
    case SCR_AGENTS:
        set_screen_id("agents");
        sc = screen_agents(parent, &s_state, now);
        break;
    default:
        set_screen_id("issues");
        sc = screen_issues(parent, &s_state, now);
        break;
    }
    scr_t list[CTX_MAX];
    int n = ctx_list(s_ctx, list);
    if (n > 1) {
        theme_dots(sc.root, n, index_in(list, n, s_cur[s_ctx]));
    }
    return sc;
}

// A context screen of the rotation is showing (not a detail, incident or phase screen).
static bool on_rotation_screen(void)
{
    return s_phase == UI_PHASE_LIVE && s_have_state && !s_asleep && s_detail == DETAIL_NONE &&
        !(s_state.incident_mode && s_state.incident.present) && settle_current();
}

static void render_overlay(void)
{
    if (s_overlay) {
        lv_obj_delete(s_overlay);
        s_overlay = NULL;
    }
    if (s_phase != UI_PHASE_LIVE) {
        return;
    }
    lv_obj_t *parent = lv_screen_active();
    if (s_offline) {
        s_overlay =
            screen_offline(parent, s_have_state ? s_state.updated_at : 0, time(NULL), s_wifi_ssid).root;
        set_screen_id("offline");
    }
    if (s_overlay) {
        lv_obj_set_style_bg_opa(s_overlay, LV_OPA_90, 0);
        widget_fade_in(s_overlay, 250, 0);
    }
}

static void carousel_next(lv_anim_t *a);

static void progress_show(void)
{
    const app_config_t *cfg = app_config_get();
    uint32_t total = (uint32_t)cfg->carousel_s * 1000;
    // A screen with a ticker stays until its title was read once: the rest, one loop and half a second,
    // at most CAROUSEL_TICKER_MAX_MS (screen set v2). Never shorter than the panel's setting.
    uint32_t ticker = widget_ticker_loop_ms();
    if (ticker && ticker + 500 > total) {
        uint32_t want = ticker + 500;
        total = want < CAROUSEL_TICKER_MAX_MS ? want
            : total > CAROUSEL_TICKER_MAX_MS  ? total
                                              : CAROUSEL_TICKER_MAX_MS;
    }
    uint32_t elapsed = lv_tick_elaps(s_progress_at);
    if (elapsed >= total) {
        elapsed = total - 1;
    }
    s_progress = widget_progress_edge(s_scr.root, theme_context()->dot, total, elapsed, carousel_next);
}

static void render(int slide)
{
    lv_obj_t *parent = lv_screen_active();
    // A transition still running ends now, so the screen being replaced is the one on display.
    widget_transition_finish();
    if (s_progress) {
        lv_anim_delete(s_progress, NULL); // it goes with its screen; its callback must not fire later
        s_progress = NULL;
    }
    if (s_boot_built && boot_on_screen()) {
        screen_boot_update(&s_boot); // the same screen: no rebuild, the spinner keeps turning
        return;
    }
    lv_obj_t *old = s_scr.root;
    s_holding = false;
    theme_set_entry_anim(slide != 0);
    widget_ticker_reset();
    s_scr = build_content(parent);
    theme_set_entry_anim(false);
    if (s_carousel && on_rotation_screen()) {
        if (slide != 0) {
            s_progress_at = lv_tick_get();
        }
        progress_show();
    }
    if (old) {
        if (slide == SLIDE_UP || slide == SLIDE_DOWN) {
            widget_slide_vertical(s_scr.root, old, slide > 0 ? 1 : -1);
        } else if (slide != 0) {
            widget_slide_in(s_scr.root, old, slide);
        } else {
            lv_obj_delete(old);
        }
    }
    if (s_overlay) {
        lv_obj_move_to_index(s_overlay, -1);
    }
    notice_follow_context();
}

// ------------------------------------------------------------------ carousel

static void carousel_stop(void)
{
    if (!s_carousel) {
        return;
    }
    s_carousel = false;
    if (s_progress) {
        lv_obj_delete(s_progress); // deletes its animation too
        s_progress = NULL;
    }
}

// The progress arc is full: the next screen, across contexts in order (Bluebox, then GitHub).
static void carousel_next(lv_anim_t *a)
{
    // The full arc normally goes with its screen in the transition below. Where there is none (a
    // single screen, or no carousel step) it is deleted here, so it neither stays under the next
    // countdown nor piles up. Safe inside its own completed callback: LVGL has already removed the
    // animation.
    lv_obj_t *done = a ? (lv_obj_t *)a->var : NULL;
    s_progress = NULL;
    if (!s_carousel || !on_rotation_screen()) {
        if (done) {
            lv_obj_delete(done);
        }
        return;
    }
    scr_t list[CTX_MAX];
    int n = ctx_list(s_ctx, list);
    int i = index_in(list, n, s_cur[s_ctx]);
    int slide = SLIDE_NEXT;
    if (i + 1 < n) {
        s_cur[s_ctx] = list[i + 1];
    } else {
        ctx_t from = s_ctx;
        for (int c = 1; c <= CTX_COUNT; c++) {
            ctx_t next = (ctx_t)((from + c) % CTX_COUNT);
            if (ctx_list(next, list) > 0) {
                s_ctx = next;
                s_cur[next] = list[0];
                break;
            }
        }
        slide = s_ctx != from ? SLIDE_UP : SLIDE_NEXT;
        if (s_ctx == from && n < 2) {
            // A single screen in all: stay, start the next round on a fresh arc.
            if (done) {
                lv_obj_delete(done);
            }
            s_progress_at = lv_tick_get();
            progress_show();
            return;
        }
    }
    s_progress_at = lv_tick_get();
    render(slide);
}

static bool quiet_for(uint32_t ms)
{
    return !s_lifted && lv_tick_elaps(s_motion_at) >= ms && lv_display_get_inactive_time(NULL) >= ms;
}

// ------------------------------------------------------------------ sleep

static void set_asleep(bool asleep)
{
    if (asleep == s_asleep) {
        return;
    }
    s_asleep = asleep;
    // The sleep scene moves slowly; a lower frame rate is enough and keeps the LVGL task light.
    // LVGL timers keep running, so anything watching them sees the task alive.
    // Both timers are created with LV_DEF_REFR_PERIOD.
    uint32_t period = asleep && SLEEP_PERIOD_MS > LV_DEF_REFR_PERIOD ? SLEEP_PERIOD_MS : LV_DEF_REFR_PERIOD;
    lv_timer_t *anim = lv_anim_get_timer();
    lv_timer_t *refr = lv_display_get_refr_timer(NULL);
    if (anim) {
        lv_timer_set_period(anim, period);
    }
    if (refr) {
        lv_timer_set_period(refr, period);
    }
    if (s_h.on_sleep) {
        s_h.on_sleep(asleep);
    }
    ESP_LOGI(TAG, "%s", asleep ? "asleep" : "awake");
}

static void go_to_sleep(void)
{
    carousel_stop();
    s_detail = DETAIL_NONE;
    set_asleep(true);
    render(0);
}

// target SCR_NONE: the first screen, manual (pickup or touch). Otherwise that screen, then the carousel.
static void wake(scr_t target)
{
    set_asleep(false);
    s_changed_at = lv_tick_get();
    if (target == SCR_NONE) {
        go_first();
    } else {
        go_to(target);
    }
    render(0);
}

static bool may_sleep(void)
{
    const app_config_t *cfg = app_config_get();
    if (cfg->sleep_min <= 0 || s_asleep || s_phase != UI_PHASE_LIVE || !s_have_state || s_holding ||
        s_offline || s_state.incident_mode || s_voice != UI_VOICE_IDLE) {
        return false;
    }
    uint32_t ms = (uint32_t)cfg->sleep_min * 60 * 1000;
    return lv_tick_elaps(s_changed_at) >= ms && quiet_for(ms);
}

static void carousel_tick(lv_timer_t *t)
{
    (void)t;
    if (s_asleep) {
        if (lv_display_get_inactive_time(NULL) < CAROUSEL_TICK_MS * 2) {
            wake(SCR_NONE); // touched
            s_motion_at = lv_tick_get(); // manual: the carousel waits for 10 s of quiet again
        }
        return;
    }
    if (may_sleep()) {
        go_to_sleep();
        return;
    }
    const app_config_t *cfg = app_config_get();
    bool want = cfg->carousel && on_rotation_screen() && !s_holding && !s_offline &&
        s_voice == UI_VOICE_IDLE && quiet_for(QUIET_MS);
    if (want && !s_carousel) {
        s_carousel = true;
        s_progress_at = lv_tick_get();
        progress_show();
    } else if (!want && s_carousel) {
        carousel_stop();
    }
}

// FNV-1a over what is worth waking for: items appearing or going, their state, counts of what waits
// for the owner. Not routine counters (requests per minute, charts).
static uint32_t fnv(uint32_t h, const void *p, size_t n)
{
    const uint8_t *b = p;
    for (size_t i = 0; i < n; i++) {
        h = (h ^ b[i]) * 16777619u;
    }
    return h;
}

static uint32_t fnv_str(uint32_t h, const char *s)
{
    return fnv(h, s, strlen(s) + 1);
}

static uint32_t fnv_int(uint32_t h, int v)
{
    return fnv(h, &v, sizeof(v));
}

static uint32_t signature(const cube_state_t *s)
{
    uint32_t h = 2166136261u;
    h = fnv_int(h, s->incident_mode);
    h = fnv_int(h, s->investigations.total);
    h = fnv_int(h, s->investigations.fresh);
    for (int i = 0; i < s->investigations.count; i++) {
        h = fnv_str(h, s->investigations.items[i].id);
        h = fnv_str(h, s->investigations.items[i].status);
    }
    h = fnv_int(h, s->findings.total);
    h = fnv_int(h, s->findings.fresh);
    h = fnv_str(h, s->findings.has_featured ? s->findings.featured.id : "");
    for (int i = 0; i < s->findings.count; i++) {
        h = fnv_str(h, s->findings.items[i].id);
    }
    h = fnv_int(h, s->pickup.away_findings);
    h = fnv_int(h, s->pickup.away_reports);
    h = fnv_int(h, s->pickup.away_prs);
    h = fnv_int(h, s->github.pr_count);
    for (int i = 0; i < s->github.pr_count; i++) {
        h = fnv_str(h, s->github.prs[i].repo);
        h = fnv_int(h, s->github.prs[i].number);
        h = fnv_str(h, s->github.prs[i].status);
    }
    h = fnv_int(h, s->github.issue_count);
    for (int i = 0; i < s->github.issue_count; i++) {
        h = fnv_str(h, s->github.issues[i].repo);
        h = fnv_int(h, s->github.issues[i].number);
        h = fnv_str(h, s->github.issues[i].kind);
    }
    // Agents: sessions coming, going and changing state; not the tool of the moment, and not their order
    // (the cloud re-sorts busy sessions by their last event). Summing per-session hashes ignores the order.
    h = fnv_int(h, s->agents.waiting);
    h = fnv_int(h, s->agents.failed);
    uint32_t sessions = 0;
    for (int i = 0; i < s->agents.count; i++) {
        sessions += fnv_str(fnv_str(2166136261u, s->agents.items[i].id), s->agents.items[i].state);
    }
    return fnv(h, &sessions, sizeof(sessions));
}

// The session started waiting for the owner since `prev` (new, or in another state before).
static bool agent_newly_waiting(const cube_state_t *prev, const cs_agent_t *a)
{
    if (!cube_state_agent_needs_owner(a)) {
        return false;
    }
    for (int i = 0; i < prev->agents.count; i++) {
        const cs_agent_t *p = &prev->agents.items[i];
        if (!strcmp(p->id, a->id)) {
            return strcmp(p->state, a->state) != 0;
        }
    }
    return true;
}

static bool had_investigation(const cube_state_t *prev, const char *id)
{
    for (int i = 0; i < prev->investigations.count; i++) {
        if (!strcmp(prev->investigations.items[i].id, id)) {
            return true;
        }
    }
    return false;
}

static bool had_issue(const cube_state_t *prev, const cs_issue_t *it)
{
    for (int i = 0; i < prev->github.issue_count; i++) {
        const cs_issue_t *p = &prev->github.issues[i];
        if (p->number == it->number && !strcmp(p->repo, it->repo) && !strcmp(p->kind, it->kind)) {
            return true;
        }
    }
    return false;
}

// The screen of something new that waits for the owner, as the cloud marks it: a coding agent that
// needs approval, an answer or a review, a new investigation, a new finding, a PR whose review was
// requested. SCR_NONE when nothing like that arrived.
static scr_t needs_owner(const cube_state_t *prev, const cube_state_t *next)
{
    if (screen_has_data_agents(next)) {
        // A blocked agent first: it does nothing until the owner answers.
        for (int i = 0; i < next->agents.count; i++) {
            if (agent_newly_waiting(prev, &next->agents.items[i])) {
                return SCR_AGENTS;
            }
        }
    }
    for (int i = 0; i < next->investigations.count; i++) {
        const cs_investigation_t *it = &next->investigations.items[i];
        if (it->is_new && !had_investigation(prev, it->id)) {
            return SCR_INVESTIGATIONS;
        }
    }
    if (next->findings.state == CS_SECTION_OK &&
        (next->findings.fresh > prev->findings.fresh ||
            (next->findings.has_featured &&
                (!prev->findings.has_featured ||
                    strcmp(prev->findings.featured.id, next->findings.featured.id))))) {
        return SCR_FINDINGS;
    }
    for (int i = 0; i < next->github.issue_count; i++) {
        const cs_issue_t *it = &next->github.issues[i];
        if (!strcmp(it->kind, "review_requested") && !had_issue(prev, it)) {
            return SCR_ISSUES;
        }
    }
    return SCR_NONE;
}

static void on_timer(lv_timer_t *t)
{
    (void)t;
    if (s_phase == UI_PHASE_PAIRING && s_pair_seconds > 0) {
        s_pair_seconds--;
        if (s_scr.footer) {
            char buf[40];
            snprintf(buf, sizeof(buf), "code valid %d:%02d", s_pair_seconds / 60, s_pair_seconds % 60);
            lv_label_set_text(s_scr.footer, buf);
        }
    }
    // Refresh relative ages on list screens once a minute.
    static int ticks;
    if (++ticks % 60 == 0) {
        // The sleep screen keeps its own clock and burn-in shift (screen_sleep).
        if (!s_asleep && s_phase == UI_PHASE_LIVE && s_detail == DETAIL_NONE && !s_holding &&
            s_voice == UI_VOICE_IDLE && strcmp(s_screen_id, "empty") != 0) {
            // The waiting screen shows no ages; rebuilding it would only restart its animations.
            render(0);
        }
    }
}

// ------------------------------------------------------------------ voice

// Holding the screen means "talk" everywhere live, except where a hold already means something.
static bool voice_allowed(void)
{
    return s_h.on_voice && s_phase == UI_PHASE_LIVE && s_have_state && !s_asleep && !s_offline &&
        s_detail != DETAIL_MERGE && !s_holding;
}

static void voice_show(ui_voice_phase_t phase, ui_voice_error_t error)
{
    if (s_voice_root) {
        lv_obj_delete(s_voice_root);
        s_voice_root = NULL;
    }
    s_voice = phase;
    s_voice_shown_at = lv_tick_get();
    if (phase == UI_VOICE_IDLE) {
        s_voice_conversation = false;
        // Back to the screen underneath, which kept updating. The carousel waits for quiet again.
        s_motion_at = lv_tick_get();
        lv_display_trigger_activity(NULL);
        return;
    }
    carousel_stop();
    static const struct {
        const char *title, *hint;
        uint32_t color;
    } ERRORS[] = {
        [UI_VOICE_ERR_NONE] = {"Didn't catch that", "Hold, speak, then let go.", C_AMBER},
        [UI_VOICE_ERR_NO_SPEECH] = {"Didn't catch that", "Hold, speak, then let go.", C_AMBER},
        [UI_VOICE_ERR_NOT_SET_UP] = {"Voice not set up", "This cloud has no voice.", C_AMBER},
        [UI_VOICE_ERR_UNREACHABLE] = {"Cloud unreachable", "Check the Wi-Fi.", C_RED},
        [UI_VOICE_ERR_BUSY] = {"Cloud busy", "Try again in a minute.", C_AMBER},
    };
    const theme_ctx_t *ctx = ctx_theme(s_ctx);
    lv_obj_t *top = lv_layer_top();
    switch (phase) {
    case UI_VOICE_LISTENING:
        s_voice_root = voice_screen(top, ctx, VOICE_SCREEN_LISTENING, "Listening",
            s_voice_conversation ? "Put down to stop" : "Let go to send", 0);
        break;
    case UI_VOICE_THINKING:
        s_voice_root = voice_screen(top, ctx, VOICE_SCREEN_THINKING, "Thinking", "One moment", 0);
        break;
    case UI_VOICE_SPEAKING:
        s_voice_root = voice_screen(top, ctx, VOICE_SCREEN_SPEAKING, NULL, "Tap to stop", 0);
        break;
    default: {
        int i = error <= UI_VOICE_ERR_BUSY ? (int)error : 0;
        s_voice_root =
            voice_screen(top, ctx, VOICE_SCREEN_ERROR, ERRORS[i].title, ERRORS[i].hint, ERRORS[i].color);
        break;
    }
    }
    // Above the content, below the badges and notices of the top layer; it takes the touches.
    lv_obj_add_flag(s_voice_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_to_index(s_voice_root, 0);
}

static void voice_start(lv_indev_t *indev)
{
    s_voice_session++;
    s_voice_conversation = false; // a hold on top of a conversation replaces it
    s_voice_touch = true;
    s_voice_indev = indev;
    atomic_store(&s_voice_level_in, 0);
    atomic_store(&s_voice_progress_in, 0);
    // The rest of this touch belongs to the voice screen: no release or click for the row underneath.
    lv_indev_wait_release(indev);
    voice_show(UI_VOICE_LISTENING, UI_VOICE_ERR_NONE);
    s_h.on_voice(UI_VOICE_PRESS, s_voice_session);
}

static void voice_cancel(void)
{
    uint32_t session = s_voice_session++;
    s_voice_touch = false;
    voice_show(UI_VOICE_IDLE, UI_VOICE_ERR_NONE);
    if (s_h.on_voice) {
        s_h.on_voice(UI_VOICE_CANCEL, session); // later posts for it carry the old number and are ignored
    }
}

static void on_indev(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    if (!indev) {
        return;
    }
    if (code == LV_EVENT_PRESSED && !s_voice_touch) {
        lv_indev_get_point(indev, &s_press_at);
    } else if (code == LV_EVENT_LONG_PRESSED && !s_voice_touch) {
        lv_point_t p;
        lv_indev_get_point(indev, &p);
        int dx = p.x - s_press_at.x, dy = p.y - s_press_at.y;
        bool still = dx * dx + dy * dy <= VOICE_MOVE_PX * VOICE_MOVE_PX &&
            lv_indev_get_gesture_dir(indev) == LV_DIR_NONE && !lv_indev_get_scroll_obj(indev);
        // While an answer plays or an error shows, a new hold asks again; while thinking it waits.
        if (still && voice_allowed() && s_voice != UI_VOICE_LISTENING && s_voice != UI_VOICE_THINKING) {
            voice_start(indev);
        }
    } else if (code == LV_EVENT_CLICKED && !s_voice_touch && s_voice != UI_VOICE_IDLE &&
        (s_voice != UI_VOICE_LISTENING || s_voice_conversation)) {
        lv_indev_stop_processing(indev);
        voice_cancel(); // a tap on thinking, speaking or an error closes it
    }
}

static void voice_tick(lv_timer_t *t)
{
    (void)t;
    if (s_voice_touch && s_voice_indev && lv_indev_get_state(s_voice_indev) == LV_INDEV_STATE_RELEASED) {
        s_voice_touch = false;
        if (s_voice == UI_VOICE_LISTENING) {
            voice_show(UI_VOICE_THINKING, UI_VOICE_ERR_NONE); // at once; the voice task confirms or not
            s_h.on_voice(UI_VOICE_RELEASE, s_voice_session);
        }
    }
    uint32_t posted = atomic_load(&s_voice_posted);
    if (posted != s_voice_applied && (posted >> 8) == (s_voice_session & 0xFFFFFF)) {
        s_voice_applied = posted;
        ui_voice_phase_t phase = (ui_voice_phase_t)(posted & 15);
        ui_voice_error_t error = (ui_voice_error_t)((posted >> 4) & 15);
        if (phase == UI_VOICE_LISTENING && s_voice != UI_VOICE_LISTENING &&
            !(s_voice_conversation && s_voice != UI_VOICE_IDLE)) {
            // Listening is the UI's own, except in a conversation, where the voice task listens again after
            // each answer; a late echo of it must not reopen a closed screen.
        } else if (phase != s_voice || phase == UI_VOICE_ERROR) {
            if (phase == UI_VOICE_THINKING && s_voice_touch) {
                s_voice_touch = false; // the 15 s ran out while the finger is still down
            }
            voice_show(phase, error);
        }
    }
    switch (s_voice) {
    case UI_VOICE_IDLE:
        return;
    case UI_VOICE_LISTENING:
        voice_screen_level(atomic_load(&s_voice_level_in));
        voice_screen_progress(atomic_load(&s_voice_progress_in));
        break;
    case UI_VOICE_SPEAKING:
        voice_screen_level(atomic_load(&s_voice_level_in));
        break;
    case UI_VOICE_THINKING:
        if (lv_tick_elaps(s_voice_shown_at) > VOICE_STUCK_MS) {
            voice_cancel(); // a late answer for this hold is discarded, its posts ignored
            voice_show(UI_VOICE_ERROR, UI_VOICE_ERR_UNREACHABLE);
        }
        break;
    default:
        if (lv_tick_elaps(s_voice_shown_at) > VOICE_ERROR_MS) {
            voice_show(UI_VOICE_IDLE, UI_VOICE_ERR_NONE);
        }
        break;
    }
    lv_display_trigger_activity(NULL); // talking counts as activity: no sleep, no carousel
}

void ui_voice_post(uint32_t session, ui_voice_phase_t phase, ui_voice_error_t error)
{
    atomic_store(
        &s_voice_posted, (session & 0xFFFFFF) << 8 | ((uint32_t)error & 15) << 4 | ((uint32_t)phase & 15));
}

void ui_voice_hand(bool in_hand)
{
    lock();
    if (in_hand) {
        bool idle = s_voice == UI_VOICE_IDLE || s_voice == UI_VOICE_ERROR;
        if (app_config_get()->talk_on_pickup && voice_allowed() && idle && !s_voice_touch) {
            s_voice_session++;
            s_voice_conversation = true;
            atomic_store(&s_voice_level_in, 0);
            atomic_store(&s_voice_progress_in, 0);
            voice_show(UI_VOICE_LISTENING, UI_VOICE_ERR_NONE);
            s_h.on_voice(UI_VOICE_PICKUP, s_voice_session);
        }
    } else if (s_voice_conversation && s_h.on_voice) {
        // The voice task decides what follows: send what was said, finish the answer, or close.
        s_h.on_voice(UI_VOICE_PUTDOWN, s_voice_session);
    }
    unlock();
}

void ui_voice_level(int level)
{
    atomic_store(&s_voice_level_in, level);
}

void ui_voice_progress(int permille)
{
    atomic_store(&s_voice_progress_in, permille);
}

// ------------------------------------------------------------------ public API

void ui_init(const ui_handlers_t *handlers)
{
    if (handlers) {
        s_h = *handlers;
    }
    lock();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, C(C_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(scr, on_gesture, LV_EVENT_GESTURE, NULL);
    s_scr = build_content(scr);
    s_timer = lv_timer_create(on_timer, 1000, NULL);
    s_motion_at = lv_tick_get();
    s_changed_at = lv_tick_get();
    lv_timer_create(carousel_tick, CAROUSEL_TICK_MS, NULL);
    lv_timer_create(voice_tick, VOICE_TICK_MS, NULL);
    for (lv_indev_t *i = lv_indev_get_next(NULL); i; i = lv_indev_get_next(i)) {
        if (lv_indev_get_type(i) == LV_INDEV_TYPE_POINTER) {
            lv_indev_set_long_press_time(i, UI_VOICE_HOLD_MS);
            lv_indev_add_event_cb(i, on_indev, LV_EVENT_ALL, NULL);
        }
    }
    unlock();
    ESP_LOGI(TAG, "ready");
}

void ui_set_phase(ui_phase_t phase)
{
    lock();
    if (phase != s_phase) {
        s_phase = phase;
        if (phase != UI_PHASE_LIVE) {
            carousel_stop();
            set_asleep(false);
            if (s_voice != UI_VOICE_IDLE) {
                voice_cancel();
            }
        }
        if (phase == UI_PHASE_CLOUD_CODE) {
            s_cloud_code[0] = '\0';
        }
        if (phase == UI_PHASE_LIVE) {
            s_detail = DETAIL_NONE;
        }
        if (s_boot_built && boot_on_screen()) {
            // Booting -> connecting, or live before the first twin: the same screen goes on.
            set_screen_id(phase == UI_PHASE_BOOT ? "boot" : "connecting");
        } else {
            render(phase == UI_PHASE_BOOT ? 0 : 1);
            render_overlay();
        }
    }
    unlock();
}

void ui_set_setup_info(const char *ap_ssid)
{
    lock();
    strlcpy(s_ap_ssid, ap_ssid, sizeof(s_ap_ssid));
    if (s_phase == UI_PHASE_SETUP_WIFI) {
        render(0);
    }
    unlock();
}

void ui_set_pairing_info(const char *url, const char *code, int seconds_left)
{
    lock();
    strlcpy(s_pair_url, url ? url : "", sizeof(s_pair_url));
    strlcpy(s_pair_code, code ? code : "", sizeof(s_pair_code));
    s_pair_seconds = seconds_left;
    if (s_phase == UI_PHASE_PAIRING) {
        render(0);
    }
    unlock();
}

void ui_set_status(const char *line)
{
    lock();
    strlcpy(s_status, line ? line : "", sizeof(s_status));
    if (s_scr.status) {
        lv_label_set_text(s_scr.status, s_status);
    }
    unlock();
}

void ui_set_state(const cube_state_t *state)
{
    lock();
    bool first = !s_have_state;
    bool was_incident = s_have_state && s_state.incident_mode;
    scr_t attention = first ? SCR_NONE : needs_owner(&s_state, state);
    s_state = *state;
    s_have_state = true;
    uint32_t sig = signature(state);
    if (first || sig != s_signature) {
        s_signature = sig;
        s_changed_at = lv_tick_get();
    }
    if (s_phase == UI_PHASE_LIVE && s_asleep) {
        bool urgent = state->incident_mode && !was_incident;
        if (app_config_get()->wake_on_event && (attention != SCR_NONE || urgent)) {
            wake(attention); // that screen first, then the carousel once the cube is quiet
        }
        if (s_asleep) {
            screen_sleep_set_state(&s_state); // the counters on the sleep clock
        }
        unlock();
        return;
    }
    if (s_phase == UI_PHASE_LIVE && s_carousel && attention != SCR_NONE && s_detail == DETAIL_NONE &&
        !state->incident_mode) {
        // Something waits for the owner: show it now, the carousel goes on from there.
        ctx_t before = s_ctx;
        scr_t shown = s_cur[s_ctx];
        go_to(attention);
        s_progress_at = lv_tick_get();
        render(s_ctx != before ? SLIDE_UP : shown == attention ? 0 : SLIDE_NEXT);
        unlock();
        return;
    }
    if (s_phase == UI_PHASE_LIVE) {
        // A merged PR leaves the twin, often before merge_result arrives (the GitHub webhook refreshes
        // the twin while the merge function is still commenting on the PR). Closing the detail then
        // dropped the result, and with no PR or issue left the cube fell back to the Bluebox context.
        if (s_detail == DETAIL_MERGE && !s_merging && !pr_at(s_detail_index)) {
            s_detail = DETAIL_NONE;
        }
        if (s_detail == DETAIL_NONE || first || (state->incident_mode && !was_incident)) {
            if (state->incident_mode && !was_incident) {
                s_detail = DETAIL_NONE;
            }
            render(first ? 1 : 0);
        }
    } else if (s_phase == UI_PHASE_PAIRED) {
        render(0);
    }
    unlock();
}

void ui_show_report(const cube_report_t *report)
{
    lock();
    s_report = *report;
    if (s_phase == UI_PHASE_LIVE && s_detail == DETAIL_REPORT_LOADING) {
        s_detail = DETAIL_REPORT;
        render(0);
    }
    unlock();
}

void ui_hold_result(bool merged, const char *message)
{
    lock();
    s_merging = false;
    if (s_phase == UI_PHASE_LIVE && s_detail == DETAIL_MERGE) {
        if (merged) {
            show_message(
                LV_SYMBOL_OK, C_GREEN, "Merged", message && message[0] ? message : "Squashed and merged.");
        } else {
            if (s_scr.ring) {
                lv_arc_set_value(s_scr.ring, 0);
            }
            if (s_scr.footer) {
                lv_label_set_text(s_scr.footer, message && message[0] ? message : "merge refused");
                lv_obj_set_style_text_color(s_scr.footer, C(C_RED), 0);
            }
        }
    }
    unlock();
}

void ui_set_offline(bool offline)
{
    lock();
    if (offline != s_offline) {
        s_offline = offline;
        render_overlay();
    }
    unlock();
}

void ui_set_paused(bool paused, int prs_waiting)
{
    lock();
    static lv_obj_t *banner;
    if (paused != s_paused || prs_waiting != s_paused_prs) {
        s_paused = paused;
        s_paused_prs = prs_waiting;
        // A banner, not an overlay: browsing keeps working, only hold-to-merge stops.
        if (banner) {
            lv_obj_delete(banner);
            banner = NULL;
        }
        if (paused) {
            // Short enough to fit the narrow top of the circle at T_BODY; the merge screen says the rest.
            banner = theme_chip(lv_layer_top(), LV_SYMBOL_PAUSE " paused", C_AMBER, C_AMBER_FILL);
            lv_obj_align(banner, LV_ALIGN_TOP_MID, 0, 12);
        }
        // Not while merging: the PR may be gone from the twin, and the result is on its way.
        if (s_phase == UI_PHASE_LIVE && s_detail == DETAIL_MERGE && !s_holding && !s_merging) {
            render(0);
        }
    }
    unlock();
}

void ui_set_docked(bool docked, int battery_pct)
{
    (void)battery_pct;
    lock();
    s_docked = docked;
    unlock();
}

void ui_set_demo(bool demo)
{
    static lv_obj_t *badge;
    lock();
    if (demo && !badge) {
        badge = theme_chip(lv_layer_top(), "DEMO", C_AMBER, C_AMBER_FILL);
        lv_obj_align(badge, LV_ALIGN_TOP_MID, 0, 18);
    } else if (!demo && badge) {
        lv_obj_delete(badge);
        badge = NULL;
    }
    unlock();
}

static lv_obj_t *s_notice;
static lv_timer_t *s_notice_timer;
static bool s_notice_compact;

#define NOTICE_FADE_MS 300
#define NOTICE_COMPACT_Y 346 // top of the compact pill: above the page dots, clear of hero and rows
#define NOTICE_COMPACT_MAX_W 300

static void notice_close(void)
{
    if (s_notice_timer) {
        lv_timer_delete(s_notice_timer);
        s_notice_timer = NULL;
    }
    if (s_notice) {
        lv_obj_delete(s_notice); // deletes its fade animation too
        s_notice = NULL;
    }
}

static void notice_opa_exec(void *var, int32_t v)
{
    lv_obj_set_style_opa(var, (lv_opa_t)v, 0);
}

static void notice_fade(lv_obj_t *obj, int32_t from, int32_t to, lv_anim_completed_cb_t done)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, notice_opa_exec);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, NOTICE_FADE_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, done);
    lv_anim_start(&a);
}

static void notice_faded_out(lv_anim_t *a)
{
    lv_obj_t *obj = a->var;
    if (obj == s_notice) {
        s_notice = NULL;
    }
    lv_obj_delete_async(obj); // not from inside its own animation
}

static void notice_expired(lv_timer_t *t)
{
    (void)t;
    s_notice_timer = NULL; // one-shot: LVGL deletes it after this call
    if (!s_notice) {
        return;
    }
    if (s_notice_compact) {
        notice_fade(s_notice, LV_OPA_COVER, LV_OPA_TRANSP, notice_faded_out);
    } else {
        lv_obj_delete(s_notice);
        s_notice = NULL;
    }
}

// The pill follows the context the screen behind it belongs to: its background, its ring colour.
static void notice_follow_context(void)
{
    if (s_notice && s_notice_compact) {
        lv_obj_set_style_bg_color(s_notice, C(theme_context()->bg), 0);
        lv_obj_set_style_border_color(s_notice, C(theme_context()->ring), 0);
    }
}

static void notice_build_card(const char *title, const char *text)
{
    s_notice = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_notice);
    lv_obj_set_size(s_notice, 330, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(s_notice, C(C_SURFACE), 0);
    lv_obj_set_style_bg_opa(s_notice, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_notice, C(C_BLUE), 0);
    lv_obj_set_style_border_width(s_notice, 2, 0);
    lv_obj_set_style_radius(s_notice, 24, 0);
    lv_obj_set_style_pad_all(s_notice, 18, 0);
    lv_obj_set_style_pad_row(s_notice, 6, 0);
    lv_obj_set_flex_flow(s_notice, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_notice, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *t = theme_label(s_notice, title, T_BODY, C_BLUE_TEXT);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *b = theme_label(s_notice, text, F_24, C_TEXT);
    lv_obj_set_width(b, 294);
    lv_label_set_long_mode(b, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_notice, LV_ALIGN_BOTTOM_MID, 0, -70);
}

static void notice_build_compact(const char *title, const char *text)
{
    char upper[32];
    size_t i = 0;
    for (; title[i] && i < sizeof(upper) - 1; i++) {
        upper[i] = (char)toupper((unsigned char)title[i]);
    }
    upper[i] = '\0';

    s_notice = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_notice);
    lv_obj_remove_flag(s_notice, LV_OBJ_FLAG_CLICKABLE); // touches go to the screen below
    lv_obj_set_size(s_notice, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(s_notice, NOTICE_COMPACT_MAX_W, 0);
    lv_obj_set_style_bg_opa(s_notice, LV_OPA_90, 0); // translucent, yet nothing behind competes with it
    lv_obj_set_style_border_width(s_notice, 1, 0);
    lv_obj_set_style_radius(s_notice, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(s_notice, 28, 0);
    lv_obj_set_style_pad_ver(s_notice, 6, 0);
    lv_obj_set_style_pad_row(s_notice, 0, 0);
    lv_obj_set_flex_flow(s_notice, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_notice, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *t = theme_label(s_notice, upper, T_BODY, C_MUTED);
    lv_obj_set_style_text_letter_space(t, 2, 0);
    lv_obj_t *b = theme_label(s_notice, text, T_PRIMARY, C_TEXT);
    lv_obj_set_style_max_width(b, NOTICE_COMPACT_MAX_W - 56, 0);
    lv_obj_set_height(b, lv_font_get_line_height(T_PRIMARY)); // one line: dots, never a wrap
    lv_label_set_long_mode(b, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(s_notice, LV_ALIGN_TOP_MID, 0, NOTICE_COMPACT_Y);
    notice_follow_context();
    notice_fade(s_notice, LV_OPA_TRANSP, LV_OPA_COVER, NULL);
}

static bool notice_show(const char *title, const char *text, int seconds, bool compact)
{
    if (!try_lock(NOTICE_LOCK_MS)) {
        ESP_LOGW(TAG, "screen busy - notice \"%s\" dropped", title);
        return false;
    }
    notice_close();
    if (seconds > 0) {
        s_notice_compact = compact;
        if (compact) {
            notice_build_compact(title, text);
        } else {
            notice_build_card(title, text);
        }
        s_notice_timer = lv_timer_create(notice_expired, (uint32_t)seconds * 1000, NULL);
        lv_timer_set_repeat_count(s_notice_timer, 1);
    }
    unlock();
    return true;
}

bool ui_show_notice(const char *title, const char *text, int seconds)
{
    return notice_show(title, text, seconds, false);
}

bool ui_show_notice_compact(const char *title, const char *text, int seconds)
{
    return notice_show(title, text, seconds, true);
}

const char *ui_screen_id(void)
{
    return s_screen_id;
}

const char *ui_context_id(void)
{
    switch (s_ctx) {
    case CTX_GITHUB:
        return "gh";
    case CTX_AGENTS:
        return "ag";
    default:
        return "bb";
    }
}

void ui_note_motion(bool lifted)
{
    lock();
    s_motion_at = lv_tick_get();
    s_lifted = lifted;
    carousel_stop(); // back to manual; carousel_tick starts it again after QUIET_MS
    if (s_asleep) {
        // Any handling wakes, not only a strict lift: a gentle pick-up often never reaches one.
        // wake() restores the frame rate and, through on_sleep, the awake brightness; it resets
        // s_changed_at so sleep waits the full sleep_min again, and s_motion_at (above) makes the
        // carousel wait QUIET_MS.
        wake(SCR_NONE);
    }
    unlock();
}

// Setters used by main for the labels on the paired screen.
void ui_set_identity(const char *wifi_ssid, const char *device_id)
{
    lock();
    strlcpy(s_wifi_ssid, wifi_ssid ? wifi_ssid : "", sizeof(s_wifi_ssid));
    strlcpy(s_device_id, device_id ? device_id : "", sizeof(s_device_id));
    unlock();
}

// ------------------------------------------------------------------ start-up checklist

static void boot_set(int i, boot_row_state_t st, const char *text)
{
    s_boot.state[i] = st;
    if (!text && st == BOOT_ROW_DONE && i == UI_BOOT_WIFI) {
        if (s_wifi_ssid[0]) {
            snprintf(s_boot.text[i], sizeof(s_boot.text[i]), "Connected to %s", s_wifi_ssid);
        } else {
            strlcpy(s_boot.text[i], "Connected to Wi-Fi", sizeof(s_boot.text[i]));
        }
        return;
    }
    if (!text) {
        text = st == BOOT_ROW_DONE ? BOOT_DONE_TEXT[i] : BOOT_ACTIVE_TEXT[i];
    }
    strlcpy(s_boot.text[i], text, sizeof(s_boot.text[i]));
}

static void boot_show(void)
{
    if (s_boot_built) {
        screen_boot_update(&s_boot);
    }
}

// Earlier steps done, `step` running (or retrying with `problem`), later ones not started.
static void boot_at(ui_boot_step_t step, const char *problem)
{
    if ((int)step < 0 || (int)step >= BOOT_ROWS) {
        return;
    }
    lock();
    if (!s_boot.finished) {
        for (int i = 0; i < BOOT_ROWS; i++) {
            if (i < (int)step) {
                if (s_boot.state[i] != BOOT_ROW_DONE) {
                    boot_set(i, BOOT_ROW_DONE, NULL);
                }
            } else if (i == (int)step) {
                boot_set(i, problem ? BOOT_ROW_PROBLEM : BOOT_ROW_ACTIVE, problem);
            } else {
                s_boot.state[i] = BOOT_ROW_HIDDEN;
            }
        }
        boot_show();
    }
    unlock();
}

void ui_set_owner_name(const char *name)
{
    lock();
    strlcpy(s_boot.name, name ? name : "", sizeof(s_boot.name));
    boot_show();
    unlock();
}

void ui_boot_step(ui_boot_step_t step)
{
    boot_at(step, NULL);
}

void ui_boot_problem(ui_boot_step_t step, const char *text)
{
    boot_at(step,
        text && text[0] ? text : BOOT_ACTIVE_TEXT[(int)step < 0 || (int)step >= BOOT_ROWS ? 0 : (int)step]);
}

void ui_boot_done(ui_boot_step_t step)
{
    if ((int)step < 0 || (int)step >= BOOT_ROWS) {
        return;
    }
    lock();
    if (!s_boot.finished) {
        for (int i = 0; i <= (int)step; i++) {
            if (s_boot.state[i] != BOOT_ROW_DONE) {
                boot_set(i, BOOT_ROW_DONE, NULL);
            }
        }
        boot_show();
    }
    unlock();
}

static void boot_hold_over(lv_timer_t *t)
{
    (void)t; // a one-shot timer: LVGL deletes it after this call
    s_boot_hold = false;
    if (s_boot_built && !boot_on_screen()) {
        render(1);
        render_overlay();
    }
}

void ui_boot_finish(void)
{
    lock();
    if (!s_boot.finished) {
        for (int i = 0; i < BOOT_ROWS; i++) {
            if (s_boot.state[i] != BOOT_ROW_DONE) {
                boot_set(i, BOOT_ROW_DONE, NULL);
            }
        }
        s_boot.finished = true;
        if (s_boot_built) {
            screen_boot_update(&s_boot);
            s_boot_hold = true; // the next phase waits for the timer
            lv_timer_t *t = lv_timer_create(boot_hold_over, UI_BOOT_FINAL_MS, NULL);
            lv_timer_set_repeat_count(t, 1);
        }
    }
    unlock();
}
