#include "ui/ui.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "bsp/esp32_s3_touch_amoled_1_75.h"
#include "esp_log.h"
#include "lvgl.h"

#include "ui/screens.h"
#include "ui/theme.h"
#include "ui/widgets.h"

static const char *TAG = "ui";

#define BB_SCREENS 6
#define GH_SCREENS 2
#define HOLD_MS 1500
#define NOTICE_LOCK_MS 2000 // a notice waits this long for the screen, then is dropped

typedef enum { CTX_BLUEBOX, CTX_GITHUB } ctx_t;
typedef enum { DETAIL_NONE, DETAIL_REPORT_LOADING, DETAIL_REPORT, DETAIL_MERGE, DETAIL_MESSAGE } detail_t;

static ui_handlers_t s_h;
static ui_phase_t s_phase = UI_PHASE_BOOT;
static cube_state_t s_state;
static bool s_have_state;
static ctx_t s_ctx = CTX_BLUEBOX;
static int s_idx[2];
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

static screen_t s_scr; // current content screen
static lv_obj_t *s_overlay; // offline / paused overlay above the content
static char s_screen_id[24] = "boot";
static lv_timer_t *s_timer;
static bool s_holding;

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

static void render(int slide);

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
        s_h.on_hold_complete(pr);
    }
}

static void on_merge_press(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    const cs_pr_t *pr = pr_at(s_detail_index);
    if (!pr || strcmp(pr->status, "ready") != 0 || s_paused || !s_scr.ring) {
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
        "Voice arrives with the next firmware.\nSwipe to go back.");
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
        show_message(
            LV_SYMBOL_AUDIO, C_RED, "Ask", "Voice arrives with the next firmware.\nSwipe to go back.");
    }
}

static void on_gesture(lv_event_t *e)
{
    (void)e;
    lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
    if (s_phase != UI_PHASE_LIVE) {
        return;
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
    int n = s_ctx == CTX_BLUEBOX ? BB_SCREENS : GH_SCREENS;
    switch (dir) {
    case LV_DIR_LEFT:
        s_idx[s_ctx] = (s_idx[s_ctx] + 1) % n;
        render(1);
        break;
    case LV_DIR_RIGHT:
        s_idx[s_ctx] = (s_idx[s_ctx] + n - 1) % n;
        render(-1);
        break;
    case LV_DIR_TOP:
    case LV_DIR_BOTTOM:
        s_ctx = s_ctx == CTX_BLUEBOX ? CTX_GITHUB : CTX_BLUEBOX;
        render(dir == LV_DIR_TOP ? 1 : -1);
        break;
    default:
        break;
    }
}

// ------------------------------------------------------------------ rendering

static screen_t build_content(lv_obj_t *parent)
{
    time_t now = time(NULL);
    switch (s_phase) {
    case UI_PHASE_BOOT:
        set_screen_id("boot");
        return screen_boot(parent);
    case UI_PHASE_SETUP_WIFI:
        set_screen_id("setup_wifi");
        return screen_setup_wifi(parent, s_ap_ssid, on_demo_button);
    case UI_PHASE_CLOUD_CODE:
        set_screen_id("cloud_code");
        return screen_cloud_code(parent, s_cloud_code, s_status, on_code_key);
    case UI_PHASE_CONNECTING:
        set_screen_id("connecting");
        return screen_connecting(parent, s_status);
    case UI_PHASE_PAIRING:
        set_screen_id("pairing");
        return screen_pairing(parent, s_pair_url, s_pair_code, s_pair_seconds);
    case UI_PHASE_PAIRED:
        set_screen_id("paired");
        return screen_paired(parent, s_have_state ? &s_state : NULL, s_wifi_ssid, s_device_id);
    default:
        break;
    }
    if (!s_have_state) {
        set_screen_id("connecting");
        return screen_connecting(parent, "waiting for the first state...");
    }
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
    if (s_ctx == CTX_BLUEBOX) {
        switch (s_idx[CTX_BLUEBOX]) {
        case 0:
            set_screen_id("pickup");
            return screen_pickup(parent, &s_state, now, 0);
        case 1:
            set_screen_id("investigations");
            return screen_investigations(parent, &s_state, now, on_investigation_row);
        case 2:
            set_screen_id("routines");
            return screen_routines(parent, &s_state);
        case 3:
            set_screen_id("findings");
            return screen_findings(parent, &s_state, now);
        case 4:
            set_screen_id("environment");
            return screen_environment(parent, &s_state, now);
        default:
            set_screen_id("history");
            return screen_history(parent, &s_state);
        }
    }
    if (s_idx[CTX_GITHUB] == 0) {
        set_screen_id("prs");
        return screen_prs(parent, &s_state, on_pr_row);
    }
    set_screen_id("issues");
    return screen_issues(parent, &s_state, now);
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

// slide: 0 replace in place, +1 slide in from the right, -1 from the left.
static void render(int slide)
{
    lv_obj_t *parent = lv_screen_active();
    lv_obj_t *old = s_scr.root;
    s_holding = false;
    widget_slide_settle(); // a slide still running: its outgoing screen goes now, before `old` does
    s_scr = build_content(parent);
    if (old) {
        if (slide != 0) {
            widget_slide_in(s_scr.root, old, slide);
        } else {
            lv_obj_delete(old);
        }
    }
    if (s_overlay) {
        lv_obj_move_to_index(s_overlay, -1);
    }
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
    if (++ticks % 60 == 0 && s_phase == UI_PHASE_LIVE && s_detail == DETAIL_NONE && !s_holding) {
        render(0);
    }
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
    unlock();
    ESP_LOGI(TAG, "ready");
}

void ui_set_phase(ui_phase_t phase)
{
    lock();
    if (phase != s_phase) {
        s_phase = phase;
        if (phase == UI_PHASE_CLOUD_CODE) {
            s_cloud_code[0] = '\0';
        }
        if (phase == UI_PHASE_LIVE) {
            s_detail = DETAIL_NONE;
        }
        render(phase == UI_PHASE_BOOT ? 0 : 1);
        render_overlay();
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
    s_state = *state;
    s_have_state = true;
    if (s_phase == UI_PHASE_LIVE) {
        if (s_detail == DETAIL_MERGE && !pr_at(s_detail_index)) {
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
            char text[48];
            if (prs_waiting > 0) {
                snprintf(text, sizeof(text), LV_SYMBOL_PAUSE "  Auto-merge paused - %d waiting", prs_waiting);
            } else {
                snprintf(text, sizeof(text), LV_SYMBOL_PAUSE "  Auto-merge paused");
            }
            banner = theme_chip(lv_layer_top(), text, C_AMBER, C_AMBER_FILL);
            lv_obj_align(banner, LV_ALIGN_TOP_MID, 0, 46);
        }
        if (s_phase == UI_PHASE_LIVE && s_detail == DETAIL_MERGE && !s_holding) {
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

static void notice_close(void)
{
    if (s_notice_timer) {
        lv_timer_delete(s_notice_timer);
        s_notice_timer = NULL;
    }
    if (s_notice) {
        lv_obj_delete(s_notice);
        s_notice = NULL;
    }
}

static void notice_expired(lv_timer_t *t)
{
    (void)t;
    s_notice_timer = NULL; // one-shot: LVGL deletes it after this call
    if (s_notice) {
        lv_obj_delete(s_notice);
        s_notice = NULL;
    }
}

bool ui_show_notice(const char *title, const char *text, int seconds)
{
    if (!try_lock(NOTICE_LOCK_MS)) {
        ESP_LOGW(TAG, "screen busy - notice \"%s\" dropped", title);
        return false;
    }
    notice_close();
    if (seconds > 0) {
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
        lv_obj_t *t = theme_label(s_notice, title, F_16, C_BLUE_TEXT);
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_t *b = theme_label(s_notice, text, F_24, C_TEXT);
        lv_obj_set_width(b, 294);
        lv_label_set_long_mode(b, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(s_notice, LV_ALIGN_BOTTOM_MID, 0, -70);
        s_notice_timer = lv_timer_create(notice_expired, (uint32_t)seconds * 1000, NULL);
        lv_timer_set_repeat_count(s_notice_timer, 1);
    }
    unlock();
    return true;
}

const char *ui_screen_id(void)
{
    return s_screen_id;
}

// Setters used by main for the labels on the paired screen.
void ui_set_identity(const char *wifi_ssid, const char *device_id)
{
    lock();
    strlcpy(s_wifi_ssid, wifi_ssid ? wifi_ssid : "", sizeof(s_wifi_ssid));
    strlcpy(s_device_id, device_id ? device_id : "", sizeof(s_device_id));
    unlock();
}
