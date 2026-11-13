#include "ui/screens.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "ui/github_mark.h"
#include "ui/logo.h"
#include "ui/theme.h"
#include "ui/widgets.h"

// Every screen follows the same grid (theme.h): a header, one hero fact, at most two large rows
// or a few supporting lines, a "+N more" count, one footer line. Read at 50-80 cm, so nothing is
// smaller than T_BODY; long text is cut with "..." rather than shrunk.

#define BTN_W 160
#define BTN_Y 304

// Phase, overlay and error screens: unchanged navy, no context ring.
static screen_t base(lv_obj_t *parent)
{
    screen_t s = {0};
    s.root = theme_screen(parent);
    return s;
}

// A screen of the rotation: context background and edge ring. ui.c adds the page dots.
static screen_t ctx_base(lv_obj_t *parent)
{
    screen_t s = {0};
    s.root = theme_context_screen(parent, theme_context());
    return s;
}

// A detail opened from a context screen (report, merge): the context background, no ring.
static screen_t detail_base(lv_obj_t *parent)
{
    screen_t s = base(parent);
    lv_obj_set_style_bg_color(s.root, C(theme_context()->bg), 0);
    return s;
}

static void age(time_t at, time_t now, char *buf, int cap)
{
    cube_state_age(at, now, buf, cap);
}

static void short_repo(const char *repo, char *out, int cap)
{
    const char *slash = strrchr(repo, '/');
    strlcpy(out, slash ? slash + 1 : repo, cap);
}

static const char *status_icon(const char *status, uint32_t *color, bool *spin)
{
    *spin = false;
    if (!strcmp(status, "investigating") || !strcmp(status, "running")) {
        *spin = true;
        return NULL;
    }
    if (!strcmp(status, "resolved") || !strcmp(status, "ready") || !strcmp(status, "merged")) {
        *color = C_GREEN;
        return LV_SYMBOL_OK;
    }
    if (!strcmp(status, "changes_requested") || !strcmp(status, "failed") || !strcmp(status, "escalated") ||
        !strcmp(status, "conflict")) {
        *color = C_RED;
        return LV_SYMBOL_CLOSE;
    }
    if (!strcmp(status, "draft")) {
        *color = C_MUTED;
        return LV_SYMBOL_EDIT;
    }
    if (!strcmp(status, "review")) {
        *color = C_AMBER;
        return LV_SYMBOL_EYE_OPEN;
    }
    *color = C_MUTED;
    return LV_SYMBOL_MINUS;
}

// "updated 3 min ago" / "last data 25 min ago"; empty when the time is unknown.
static void freshness(char *buf, int cap, const char *what, time_t at, time_t now)
{
    char ag[16];
    age(at, now, ag, sizeof(ag));
    if (!ag[0]) {
        buf[0] = '\0';
    } else if (!strcmp(ag, "now")) {
        snprintf(buf, cap, "%s just now", what);
    } else {
        snprintf(buf, cap, "%s %s ago", what, ag);
    }
}

// A section the source could not deliver: "-", never "0" (ADR 0005), the reason, and how old the last
// data is. `source` names the source in "Can't reach Bluebox".
static void unavailable(
    lv_obj_t *root, cs_reason_t reason, const char *what, const char *source, time_t last_ok, time_t now)
{
    char title[48], when[48];
    const char *why;
    switch (reason) {
    case CS_REASON_DYNATRACE_NOT_CONNECTED:
        strlcpy(title, "Needs Dynatrace", sizeof(title));
        why = "Connect Dynatrace to see this.";
        break;
    case CS_REASON_SOURCE_ERROR:
        snprintf(title, sizeof(title), "Can't reach %s", source);
        why = "Source error, the cloud keeps trying";
        break;
    default:
        strlcpy(title, "Not available", sizeof(title));
        why = what;
    }
    theme_center(root, "-", T_HERO, C_MUTED, Y_HERO);
    theme_center(root, title, T_PRIMARY, C_TEXT, Y_ROW1);
    theme_paragraph(root, why, T_BODY, C_MUTED, Y_ROW1 + 40, SAFE_W, 2);
    freshness(when, sizeof(when), "last data", last_ok, now);
    if (when[0]) {
        theme_center(root, when, T_BODY, C_MUTED, Y_MORE - 40);
    }
}

// The source answered and there is nothing (docs/design/system, Empty): "0", a short line, what is
// counted, and how fresh the answer is.
static void empty_state(lv_obj_t *root, const char *line, const char *counts, time_t ok_at, time_t now)
{
    char when[48];
    theme_center(root, "0", T_HERO, C_TEXT, Y_HERO);
    theme_center(root, line, T_PRIMARY, C_TEXT, Y_ROW1);
    theme_paragraph(root, counts, T_BODY, C_MUTED, Y_ROW1 + 40, SAFE_W, 2);
    freshness(when, sizeof(when), "updated", ok_at, now);
    if (when[0]) {
        theme_center(root, when, T_BODY, C_MUTED, Y_MORE - 40);
    }
}

// Findings come from Dynatrace problems when Dynatrace is connected, otherwise from Bluebox.
static bool dynatrace_connected(const cube_state_t *s)
{
    return s->sources.dynatrace_present && s->sources.dynatrace.status != CS_SOURCE_NOT_CONNECTED;
}

// "+3 more" under the rows when the list is longer than what is shown.
static void more(lv_obj_t *root, int total, int shown)
{
    if (total > shown) {
        char buf[24];
        snprintf(buf, sizeof(buf), "+%d more", total - shown);
        theme_center(root, buf, T_BODY, C_MUTED, Y_MORE);
    }
}

// Logo and a step title on one centered line (first-boot screens).
static void step_header(lv_obj_t *root, const char *text)
{
    lv_obj_t *l = theme_label(root, text, T_BODY, C_TEXT);
    lv_obj_update_layout(l);
    int w = lv_obj_get_width(l);
    lv_obj_t *lg = logo_create(root, 24, NULL);
    int lw = lg ? logo_width_for(24) + 10 : 0;
    int x = (SCREEN_W - w - lw) / 2;
    if (lg) {
        lv_obj_set_pos(lg, x, 52);
    }
    lv_obj_set_pos(l, x + lw, 50);
}

// ---------------------------------------------------------------- phase screens

// Start-up greeting and checklist (README "Start-up"): "Hi, <name>!" and one row per step, each
// appearing as its step starts: a small spinner while it runs (amber with a humane line while it
// retries), a check mark once done. The rows are updated in place by screen_boot_update(); only the
// row that changes is touched, so the one spinner is all that moves.
#define BOOT_GREET_Y 62
#define BOOT_GREET_W 300 // the circle is about 316 px wide at the top of the greeting
#define BOOT_LIST_Y 140
#define BOOT_ROW_GAP 7
#define BOOT_ICON 18 // spinner and check mark; small so the longest step line still fits in SAFE_W
#define BOOT_ICON_GAP 4
#define BOOT_TEXT_W (SAFE_W - BOOT_ICON - BOOT_ICON_GAP)
#define BOOT_FADE_MS 300

static struct {
    lv_obj_t *root;
    lv_obj_t *greet;
    lv_obj_t *list;
    lv_obj_t *row[BOOT_ROWS];
    lv_obj_t *slot[BOOT_ROWS]; // holds the spinner or the check mark
    lv_obj_t *label[BOOT_ROWS];
    lv_obj_t *final;
    boot_row_state_t shown[BOOT_ROWS];
    bool building; // screen_boot: what is already there appears at once
} s_boot;

static void boot_deleted(lv_event_t *e)
{
    (void)e;
    memset(&s_boot, 0, sizeof(s_boot));
}

static void boot_greeting(const char *name)
{
    char text[BOOT_NAME + 8];
    if (name && name[0]) {
        snprintf(text, sizeof(text), "Hi, %s!", name);
    } else {
        strlcpy(text, "Hi there!", sizeof(text));
    }
    // T_HERO when it fits the top of the circle, else T_TITLE (a long name), cut with "..." past that.
    const lv_font_t *font = T_HERO_PL;
    lv_point_t size;
    lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (size.x > BOOT_GREET_W) {
        font = T_TITLE_PL;
    }
    lv_obj_set_style_text_font(s_boot.greet, font, 0);
    lv_label_set_text(s_boot.greet, text);
    int y = BOOT_GREET_Y;
    if (font != T_HERO_PL) {
        y += (lv_font_get_line_height(T_HERO_PL) - lv_font_get_line_height(font)) / 2;
    }
    lv_obj_set_y(s_boot.greet, y);
}

static const lv_point_precise_t BOOT_CHECK[] = {{2, 9}, {7, 14}, {16, 4}};

static void boot_icon(int i, boot_row_state_t st)
{
    lv_obj_clean(s_boot.slot[i]);
    if (st == BOOT_ROW_DONE) {
        lv_obj_t *ok = lv_line_create(s_boot.slot[i]);
        lv_line_set_points(ok, BOOT_CHECK, 3);
        lv_obj_set_style_line_width(ok, 3, 0);
        lv_obj_set_style_line_rounded(ok, true, 0);
        lv_obj_set_style_line_color(ok, C(C_GREEN), 0);
        lv_obj_center(ok);
    } else {
        lv_obj_t *sp = widget_spinner(s_boot.slot[i], BOOT_ICON, st == BOOT_ROW_PROBLEM ? C_AMBER : C_BLUE);
        lv_obj_center(sp);
    }
}

// A done row is one line ("..." if longer); the running one may take two (a retry line is long).
static void boot_text(int i, boot_row_state_t st, const char *text)
{
    lv_obj_t *l = s_boot.label[i];
    lv_label_set_text(l, text);
    lv_obj_set_style_text_color(l,
        C(st == BOOT_ROW_DONE            ? C_MUTED
                : st == BOOT_ROW_PROBLEM ? C_AMBER
                                         : C_TEXT),
        0);
    int lh = lv_font_get_line_height(T_BODY);
    lv_point_t size;
    lv_text_get_size(&size, text, T_BODY, 0, 0, BOOT_TEXT_W, LV_TEXT_FLAG_NONE);
    int lines = st == BOOT_ROW_DONE ? 1 : 2;
    lv_obj_set_width(l, size.x < BOOT_TEXT_W ? size.x + 1 : BOOT_TEXT_W);
    lv_obj_set_height(l, size.y > lines * lh ? lines * lh : size.y);
}

static void boot_row(int i, const boot_view_t *v)
{
    boot_row_state_t st = v->state[i];
    if (st == BOOT_ROW_HIDDEN) {
        if (s_boot.row[i]) {
            lv_obj_delete(s_boot.row[i]); // back to an earlier step (Wi-Fi dropped)
            s_boot.row[i] = NULL;
        }
        s_boot.shown[i] = BOOT_ROW_HIDDEN;
        return;
    }
    bool fresh = !s_boot.row[i];
    if (fresh) {
        lv_obj_t *r = lv_obj_create(s_boot.list);
        lv_obj_remove_style_all(r);
        lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(r, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_column(r, BOOT_ICON_GAP, 0);
        s_boot.slot[i] = theme_box(r, 0, 0, BOOT_ICON, lv_font_get_line_height(T_BODY));
        s_boot.label[i] = theme_label(r, "", T_BODY, C_TEXT);
        lv_label_set_long_mode(s_boot.label[i], LV_LABEL_LONG_MODE_DOTS);
        s_boot.row[i] = r;
        if (s_boot.final) {
            lv_obj_move_to_index(s_boot.final, -1);
        }
    }
    if (fresh || st != s_boot.shown[i]) {
        // A spinner keeps spinning through a retry; only its colour changes.
        if (fresh || st == BOOT_ROW_DONE || s_boot.shown[i] == BOOT_ROW_DONE) {
            boot_icon(i, st);
        } else {
            lv_obj_t *sp = lv_obj_get_child(s_boot.slot[i], 0);
            if (sp) {
                lv_obj_set_style_arc_color(
                    sp, C(st == BOOT_ROW_PROBLEM ? C_AMBER : C_BLUE), LV_PART_INDICATOR);
            }
        }
    }
    if (fresh || st != s_boot.shown[i] || strcmp(lv_label_get_text(s_boot.label[i]), v->text[i]) != 0) {
        boot_text(i, st, v->text[i]);
    }
    s_boot.shown[i] = st;
    if (fresh && !s_boot.building) {
        widget_fade_in(s_boot.row[i], BOOT_FADE_MS, 0);
    }
}

void screen_boot_update(const boot_view_t *v)
{
    if (!s_boot.root) {
        return;
    }
    boot_greeting(v->name);
    for (int i = 0; i < BOOT_ROWS; i++) {
        boot_row(i, v);
    }
    if (v->finished && !s_boot.final) {
        s_boot.final = theme_label(s_boot.list, "All caught up. Let's build.", T_PRIMARY, C_TEXT);
        lv_obj_set_style_margin_top(s_boot.final, 4, 0);
        if (!s_boot.building) {
            widget_fade_in(s_boot.final, BOOT_FADE_MS, 0);
        }
    }
}

screen_t screen_boot(lv_obj_t *parent, const boot_view_t *v)
{
    screen_t s = base(parent);
    memset(&s_boot, 0, sizeof(s_boot));
    s_boot.root = s.root;
    lv_obj_add_event_cb(s.root, boot_deleted, LV_EVENT_DELETE, NULL);
    s_boot.greet = theme_label(s.root, "", T_HERO_PL, C_TEXT);
    lv_label_set_long_mode(s_boot.greet, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(s_boot.greet, BOOT_GREET_W);
    lv_obj_set_style_text_align(s_boot.greet, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_x(s_boot.greet, (SCREEN_W - BOOT_GREET_W) / 2);
    s_boot.list = theme_box(s.root, SAFE_X, BOOT_LIST_Y, SAFE_W, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s_boot.list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_boot.list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(s_boot.list, BOOT_ROW_GAP, 0);
    // Built again (after the pairing or cloud-code screen): what is already there appears at once.
    s_boot.building = true;
    screen_boot_update(v);
    s_boot.building = false;
    widget_fade_in(s_boot.greet, BOOT_FADE_MS * 2, 0);
    return s;
}

screen_t screen_setup_wifi(lv_obj_t *parent, const char *ap_ssid, lv_event_cb_t on_demo)
{
    screen_t s = base(parent);
    step_header(s.root, "STEP 1/3 - WI-FI");

    lv_obj_t *qr = lv_qrcode_create(s.root);
    lv_qrcode_set_size(qr, 150);
    lv_qrcode_set_dark_color(qr, C(C_BG));
    lv_qrcode_set_light_color(qr, C(C_TEXT));
    char payload[96];
    snprintf(payload, sizeof(payload), "WIFI:T:nopass;S:%s;;", ap_ssid);
    lv_qrcode_update(qr, payload, (uint32_t)strlen(payload));
    lv_obj_set_style_border_color(qr, C(C_TEXT), 0);
    lv_obj_set_style_border_width(qr, 10, 0);
    lv_obj_set_style_radius(qr, 10, 0);
    lv_obj_align(qr, LV_ALIGN_TOP_MID, 0, 90);

    theme_center(s.root, "Scan with your phone", T_PRIMARY, C_TEXT, 266);
    char line[64];
    snprintf(line, sizeof(line), "joins %s", ap_ssid);
    theme_center(s.root, line, T_BODY, C_MUTED, 302);
    lv_obj_t *demo =
        theme_button(s.root, LV_SYMBOL_PLAY "  Try demo", C_SURFACE, C_TEXT, (SCREEN_W - 200) / 2, 342, 200);
    lv_obj_set_style_border_color(demo, C(C_LINE2), 0);
    lv_obj_set_style_border_width(demo, 1, 0);
    if (on_demo) {
        lv_obj_add_event_cb(demo, on_demo, LV_EVENT_CLICKED, NULL);
    }
    return s;
}

// Same alphabet as scripts/deploy.sh: no i, l, o, 0, 1.
static const char *const CODE_KEYS[] = {"A", "B", "C", "D", "E", "F", "\n", "G", "H", "J", "K", "M", "N",
    "\n", "P", "Q", "R", "S", "T", "U", "\n", "V", "W", "X", "Y", "Z", "2", "\n", "3", "4", "5", "6", "7",
    "8", "\n", "9", LV_SYMBOL_BACKSPACE, "OK", ""};

screen_t screen_cloud_code(lv_obj_t *parent, const char *typed, const char *note, lv_event_cb_t on_key)
{
    screen_t s = base(parent);
    lv_obj_t *h = theme_header(s.root, "YOUR CLOUD CODE", C_TEXT);
    lv_obj_set_y(h, 40);

    size_t n = typed ? strlen(typed) : 0;
    for (int i = 0; i < 3; i++) {
        lv_obj_t *box = lv_obj_create(s.root);
        lv_obj_remove_style_all(box);
        lv_obj_set_size(box, 52, 60);
        lv_obj_set_pos(box, SCREEN_W / 2 - 88 + i * 62, 76);
        lv_obj_set_style_radius(box, 10, 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(box, C(C_SURFACE), 0);
        lv_obj_set_style_border_width(box, 2, 0);
        lv_obj_set_style_border_color(box, C((size_t)i == n ? C_BLUE : C_LINE2), 0);
        lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        char c[2] = {(size_t)i < n ? typed[i] : '\0', '\0'};
        s.slots[i] = theme_label(box, c, T_TITLE, C_TEXT);
        lv_obj_center(s.slots[i]);
    }
    s.status =
        theme_center(s.root, note && note[0] ? note : "from the cloud deployment", T_BODY, C_MUTED, 142);

    lv_obj_t *kb = lv_buttonmatrix_create(s.root);
    lv_buttonmatrix_set_map(kb, CODE_KEYS);
    lv_buttonmatrix_set_button_width(kb, 32, 2); // last row: 9, backspace, wide OK
    lv_obj_set_size(kb, 316, 226);
    lv_obj_set_pos(kb, (SCREEN_W - 316) / 2, 180);
    lv_obj_set_style_bg_opa(kb, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(kb, 0, 0);
    lv_obj_set_style_pad_all(kb, 0, 0);
    lv_obj_set_style_pad_gap(kb, 5, 0);
    lv_obj_set_style_bg_color(kb, C(C_SURFACE), LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(kb, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, C(C_BLUE_BTN), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_radius(kb, 8, LV_PART_ITEMS);
    lv_obj_set_style_border_width(kb, 1, LV_PART_ITEMS);
    lv_obj_set_style_border_color(kb, C(C_LINE2), LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(kb, 0, LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, C(C_TEXT), LV_PART_ITEMS);
    lv_obj_set_style_text_font(kb, T_BODY, LV_PART_ITEMS);
    if (on_key) {
        lv_obj_add_event_cb(kb, on_key, LV_EVENT_VALUE_CHANGED, NULL);
    }
    return s;
}

screen_t screen_pairing(lv_obj_t *parent, const char *url, const char *code, int seconds_left)
{
    screen_t s = base(parent);
    step_header(s.root, "STEP 2/3 - PAIRING");

    if (url && url[0]) {
        lv_obj_t *qr = lv_qrcode_create(s.root);
        lv_qrcode_set_size(qr, 140);
        lv_qrcode_set_dark_color(qr, C(C_BG));
        lv_qrcode_set_light_color(qr, C(C_TEXT));
        char payload[320];
        snprintf(
            payload, sizeof(payload), "%s%scode=%s", url, strchr(url, '?') ? "&" : "?", code ? code : "");
        lv_qrcode_update(qr, payload, (uint32_t)strlen(payload));
        lv_obj_set_style_border_color(qr, C(C_TEXT), 0);
        lv_obj_set_style_border_width(qr, 10, 0);
        lv_obj_set_style_radius(qr, 10, 0);
        lv_obj_align(qr, LV_ALIGN_TOP_MID, 0, 90);
    } else {
        lv_obj_t *sp = widget_spinner(s.root, 48, C_BLUE);
        lv_obj_align(sp, LV_ALIGN_TOP_MID, 0, 140);
    }

    bool has_code = code && code[0];
    s.code = theme_center(s.root, has_code ? code : "waiting for a code...", has_code ? F_40 : T_BODY, C_TEXT,
        has_code ? 254 : 266);
    lv_obj_set_style_text_letter_space(s.code, has_code ? 3 : 0, 0);
    // Host of the pairing page only ("sign in at bbcube-xyz.azurewebsites.net").
    char host[96] = "";
    if (url && url[0]) {
        const char *h = strstr(url, "://") ? strstr(url, "://") + 3 : url;
        strlcpy(host, h, sizeof(host));
        char *slash = strchr(host, '/');
        if (slash) {
            *slash = '\0';
        }
    }
    char line[128];
    snprintf(line, sizeof(line), host[0] ? "sign in at %s" : "sign in on your phone", host);
    theme_center(s.root, line, T_BODY, C_MUTED, 310);
    if (seconds_left > 0) {
        snprintf(line, sizeof(line), "code valid %d:%02d", seconds_left / 60, seconds_left % 60);
    } else {
        strlcpy(line, "restart the cube for a new code", sizeof(line));
    }
    s.footer = theme_center(s.root, line, T_BODY, C_MUTED, 346);
    return s;
}

static void ok_row(lv_obj_t *parent, int y, bool ok, const char *title)
{
    lv_obj_t *ic = theme_label(parent, ok ? LV_SYMBOL_OK : LV_SYMBOL_MINUS, T_BODY, ok ? C_GREEN : C_DIM);
    lv_obj_set_pos(ic, 112, y);
    lv_obj_t *t = theme_line(parent, title, T_BODY, ok ? C_TEXT : C_MUTED, 250);
    lv_obj_set_pos(t, 150, y);
}

screen_t screen_paired(
    lv_obj_t *parent, const cube_state_t *state, const char *wifi_ssid, const char *device_id)
{
    (void)device_id;
    screen_t s = base(parent);
    theme_center(s.root, "This cube is yours", T_TITLE, C_TEXT, 66);
    char buf[64];
    snprintf(buf, sizeof(buf), "Wi-Fi %s", wifi_ssid ? wifi_ssid : "");
    ok_row(s.root, 128, true, buf);
    ok_row(s.root, 166, true, "Azure IoT Hub");
    ok_row(s.root, 204, state && state->sources.github.ok, "GitHub");
    ok_row(s.root, 242, state && state->sources.bluebox.ok, "Bluebox");
    bool dt = state && state->sources.dynatrace_present && state->sources.dynatrace.ok;
    ok_row(s.root, 280, dt, dt ? "Dynatrace" : "Dynatrace (optional)");
    s.status = theme_center(s.root, "first sync...", T_BODY, C_MUTED, 336);
    return s;
}

// ---------------------------------------------------------------- Bluebox context

// Hero line of a list screen: the total, and how many are new when there are any.
static void count_hero(lv_obj_t *root, int total, int fresh, const char *noun)
{
    char value[16], suffix[24];
    snprintf(value, sizeof(value), "%d", total);
    if (fresh > 0) {
        snprintf(suffix, sizeof(suffix), "%d new", fresh);
    }
    theme_hero(root, value, C_TEXT, fresh > 0 ? suffix : noun, fresh > 0 ? C_BLUE_TEXT : C_MUTED, Y_HERO);
}

screen_t screen_investigations(lv_obj_t *parent, const cube_state_t *s, time_t now, lv_event_cb_t on_row)
{
    screen_t sc = ctx_base(parent);
    const typeof(s->investigations) *inv = &s->investigations;
    theme_context_header(sc.root, "INVESTIGATIONS");
    if (inv->state != CS_SECTION_OK) {
        unavailable(sc.root, inv->reason, "Bluebox did not return investigations.", "Bluebox",
            s->sources.bluebox.last_ok_at, now);
    } else if (inv->count == 0) {
        empty_state(sc.root, "No investigations", "Counts Bluebox investigations of the last 30 days",
            s->sources.bluebox.last_ok_at, now);
    } else {
        count_hero(sc.root, inv->total, inv->fresh, "total");
        int shown = 0;
        for (int i = 0; i < inv->count && i < WIDGET_LIST_ROWS; i++, shown++) {
            const cs_investigation_t *it = &inv->items[i];
            char sub[96], ag[16];
            age(it->updated_at, now, ag, sizeof(ag));
            // Age first: the entity name is the part that may be cut with "...".
            snprintf(sub, sizeof(sub), "%s%s%s", ag, ag[0] ? " - " : "", it->entity);
            widget_row_t r = {.title = it->title, .sub = sub, .is_new = it->is_new, .ticker = i == 0};
            r.icon = status_icon(it->status, &r.icon_color, &r.spin);
            widget_row(sc.root, Y_ROW1 + i * ROW_H, &r, on_row, (void *)(intptr_t)i);
        }
        more(sc.root, inv->total, shown);
        theme_footer(sc.root, "tap for the report", C_MUTED);
    }
    return sc;
}

// The badge of a finding (ADR 0019): AVAILABILITY red, ERROR amber, SLOWDOWN / RESOURCE / CUSTOM neutral.
// Free text from an older cloud is matched by its words; anything else is CUSTOM, nothing no badge.
static const char *finding_badge(const char *category, uint32_t *fg, uint32_t *bg)
{
    char c[CS_SHORT];
    int i = 0;
    for (; category[i] && i < (int)sizeof(c) - 1; i++) {
        c[i] = (char)((category[i] >= 'A' && category[i] <= 'Z') ? category[i] + 32 : category[i]);
    }
    c[i] = '\0';
    *fg = C_TEXT2;
    *bg = C_LINE;
    if (!c[0]) {
        return NULL;
    }
    if (strstr(c, "availab") || strstr(c, "unavailable")) {
        *fg = C_RED;
        *bg = C_RED_FILL;
        return "AVAILABILITY";
    }
    if (strstr(c, "error") || strstr(c, "failure")) {
        *fg = C_AMBER;
        *bg = C_AMBER_FILL;
        return "ERROR";
    }
    if (strstr(c, "slow") || strstr(c, "latency")) {
        return "SLOWDOWN";
    }
    if (strstr(c, "resource") || strstr(c, "saturation")) {
        return "RESOURCE";
    }
    return "CUSTOM";
}

// A caps label on a filled, rounded box (badges on rows).
static void badge(lv_obj_t *parent, const char *text, uint32_t fg, uint32_t bg)
{
    lv_obj_t *l = theme_label(parent, text, T_BODY, fg);
    lv_obj_set_style_bg_color(l, C(bg), 0);
    lv_obj_set_style_bg_opa(l, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(l, 6, 0);
    lv_obj_set_style_pad_hor(l, 8, 0);
    lv_obj_set_style_text_letter_space(l, 1, 0);
}

static time_t s_finding_now; // the screen's time, for finding_meta

static void finding_meta(lv_obj_t *line, const void *ctx)
{
    const cs_finding_t *f = ctx;
    uint32_t fg, bg;
    const char *b = finding_badge(f->category, &fg, &bg);
    if (b) {
        badge(line, b, fg, bg);
    }
    char ag[16];
    age(f->started_at, s_finding_now, ag, sizeof(ag));
    char buf[CS_SHORT + 24];
    snprintf(buf, sizeof(buf), "%s%s%s", ag, ag[0] && f->entity[0] ? " - " : "", f->entity);
    theme_label(line, buf, T_BODY, C_MUTED);
}

screen_t screen_findings(lv_obj_t *parent, const cube_state_t *s, time_t now)
{
    screen_t sc = ctx_base(parent);
    const typeof(s->findings) *f = &s->findings;
    theme_context_header(sc.root, "FINDINGS");
    bool dt = dynatrace_connected(s);
    const cs_source_t *src = dt ? &s->sources.dynatrace : &s->sources.bluebox;
    if (f->state != CS_SECTION_OK) {
        unavailable(sc.root, f->reason, "Findings need Dynatrace problems or investigation severities.",
            dt ? "Dynatrace" : "Bluebox", src->last_ok_at, now);
        return sc;
    }
    if (f->total == 0) {
        empty_state(sc.root, "No findings",
            dt ? "Counts open Dynatrace problems" : "Counts open Bluebox investigations by severity",
            src->last_ok_at, now);
        return sc;
    }
    count_hero(sc.root, f->total, f->fresh, "open");

    // The featured finding first, then the others (screen set v2): title, then badge, age and entity.
    const cs_finding_t *rows[WIDGET_LIST_ROWS];
    int n = 0;
    if (f->has_featured) {
        rows[n++] = &f->featured;
    }
    for (int i = 0; i < f->count && n < WIDGET_LIST_ROWS; i++) {
        if (!f->has_featured || strcmp(f->items[i].id, f->featured.id) != 0) {
            rows[n++] = &f->items[i];
        }
    }
    if (n == 0) {
        theme_center(sc.root, "Nothing open", T_PRIMARY, C_MUTED, 200);
        return sc;
    }
    for (int i = 0; i < n; i++) {
        s_finding_now = now;
        widget_row_t r = {.title = rows[i]->title,
            .no_icon = true,
            .meta = finding_meta,
            .meta_ctx = rows[i],
            .ticker = i == 0};
        widget_row(sc.root, Y_ROW1 + i * ROW_H, &r, NULL, NULL);
    }
    more(sc.root, f->total, n);
    return sc;
}

// Label on the left, value on the right, one T_BODY line.
static void kv(lv_obj_t *root, int y, const char *k, const char *v, uint32_t color)
{
    lv_obj_t *a = theme_line(root, k, T_BODY, C_MUTED, 170);
    lv_obj_set_pos(a, SAFE_X + 16, y);
    lv_obj_t *b = theme_line(root, v, T_BODY, color, 170);
    lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(b, SAFE_X + SAFE_W - 16 - 170, y);
}

static void fmt_k(int n, char *out, int cap)
{
    if (n >= 10000) {
        snprintf(out, cap, "%dk", n / 1000);
    } else if (n >= 1000) {
        snprintf(out, cap, "%d.%dk", n / 1000, (n % 1000) / 100);
    } else {
        snprintf(out, cap, "%d", n);
    }
}

// Top 3 services (screen set v2, ADR 0021): status dot, name, a sparkline of requests per minute over the
// last hour in the status colour (blue when ok), then requests per minute and the one signal that matters:
// the error rate, or p95 when slow. "+N healthy - last hour" at the bottom.
#define SVC_ROW_Y 96
#define SVC_ROW_H 80
#define SVC_SPARK_W 110
#define SVC_SPARK_H 34
static void environment_services(lv_obj_t *root, const cube_state_t *s)
{
    const typeof(s->environment.services) *sv = &s->environment.services;
    for (int i = 0; i < sv->count; i++) {
        const typeof(sv->items[0]) *it = &sv->items[i];
        uint32_t color = it->status == CS_SERVICE_FAILING ? C_RED
            : it->status == CS_SERVICE_SLOW               ? C_AMBER
                                                          : C_GREEN;
        int y = SVC_ROW_Y + i * SVC_ROW_H;
        int line1 = lv_font_get_line_height(T_PRIMARY);
        lv_obj_t *dot = theme_box(root, SAFE_X + 8, y + (line1 - 12) / 2, 12, 12);
        lv_obj_set_style_radius(dot, 6, 0);
        lv_obj_set_style_bg_color(dot, C(color), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        int text_x = SAFE_X + 30, text_w = SAFE_W - 30 - SVC_SPARK_W - 12;
        lv_obj_t *name = theme_line(root, it->name, T_PRIMARY, C_TEXT, text_w);
        lv_obj_set_pos(name, text_x, y);

        char rpm[16], buf[64];
        fmt_k(it->requests_per_min, rpm, sizeof(rpm));
        uint32_t signal_color = C_MUTED;
        if (it->status == CS_SERVICE_SLOW && it->p95_ms >= 0) {
            if (it->p95_ms >= 1000) {
                snprintf(buf, sizeof(buf), "%s/min - p95 %d.%d s", rpm, it->p95_ms / 1000,
                    (it->p95_ms % 1000) / 100);
            } else {
                snprintf(buf, sizeof(buf), "%s/min - p95 %d ms", rpm, it->p95_ms);
            }
            signal_color = C_AMBER;
        } else {
            int tenths = (int)(it->error_rate * 1000.0f + 0.5f); // per mille = tenths of a percent
            snprintf(buf, sizeof(buf), "%s/min - %d.%d%% err", rpm, tenths / 10, tenths % 10);
            signal_color = it->status == CS_SERVICE_FAILING ? C_RED : C_MUTED;
        }
        lv_obj_t *meta = theme_line(root, buf, T_BODY, signal_color, SAFE_W - 30);
        lv_obj_set_pos(meta, text_x, y + line1 + 2);

        float spark[CS_SPARK];
        for (int k = 0; k < CS_SPARK; k++) {
            spark[k] = it->spark[k] / 255.0f;
        }
        widget_sparkline(root, SAFE_X + SAFE_W - SVC_SPARK_W, y, SVC_SPARK_W, SVC_SPARK_H, spark, CS_SPARK,
            it->status == CS_SERVICE_OK ? C_BLUE : color);
    }
    char foot[48];
    if (sv->healthy > 0) {
        snprintf(foot, sizeof(foot), "+%d healthy - last hour", sv->healthy);
    } else {
        snprintf(foot, sizeof(foot), "last hour");
    }
    theme_center(root, foot, T_BODY, C_MUTED, Y_MORE + 8);
}

screen_t screen_environment(lv_obj_t *parent, const cube_state_t *s, time_t now)
{
    screen_t sc = ctx_base(parent);
    const typeof(s->environment) *e = &s->environment;
    char buf[48], k[16];
    bool att_ok = e->attention_services.state == CS_SECTION_OK;
    bool traffic = e->traffic.state == CS_SECTION_OK;
    bool telemetry = e->telemetry.state == CS_SECTION_OK;
    theme_context_header(sc.root, "ENVIRONMENT");
    if (e->services.state == CS_SECTION_OK && e->services.count > 0) {
        environment_services(sc.root, s);
        return sc;
    }
    if (!att_ok && !traffic) {
        unavailable(sc.root, e->attention_services.reason, "No environment data.", "Dynatrace",
            s->sources.dynatrace.last_ok_at, now);
        return sc;
    }

    int y = 168;
    if (traffic) {
        fmt_k(e->traffic.requests_per_min, k, sizeof(k));
        theme_hero(sc.root, k, C_TEXT, "req/min", C_MUTED, Y_HERO);
    } else {
        snprintf(k, sizeof(k), "%d", e->attention_services.n);
        snprintf(buf, sizeof(buf), "of %d services", e->attention_services.of);
        theme_hero(sc.root, k, e->attention_services.n ? C_AMBER : C_TEXT, buf, C_MUTED, Y_HERO);
        theme_center(sc.root, "need attention", T_BODY, C_MUTED, 146);
        y = 196;
    }

    if (att_ok && traffic) {
        snprintf(buf, sizeof(buf), "%d of %d", e->attention_services.n, e->attention_services.of);
        kv(sc.root, y, "Services", buf, e->attention_services.n ? C_AMBER : C_TEXT);
        y += 38;
    }
    if (att_ok && e->attention_entities.state == CS_SECTION_OK) {
        snprintf(buf, sizeof(buf), "%d of %d", e->attention_entities.n, e->attention_entities.of);
        kv(sc.root, y, "Entities", buf, e->attention_entities.n ? C_AMBER : C_TEXT);
        y += 38;
    }
    if (telemetry) {
        fmt_k(e->telemetry.events_per_min, k, sizeof(k));
        kv(sc.root, y, "Events/min", k, C_TEXT);
        y += 38;
    } else if (att_ok && e->kubernetes >= 0) {
        snprintf(buf, sizeof(buf), "%d", e->kubernetes);
        kv(sc.root, y, "Kubernetes", buf, C_TEXT);
        y += 38;
    }

    if (telemetry || traffic) {
        widget_sparkline(sc.root, 83, y + 10, 300, 46, telemetry ? e->telemetry.spark : e->traffic.spark,
            CS_SPARK, C_BLUE);
    } else {
        theme_center(sc.root, "Traffic needs Dynatrace", T_BODY, C_MUTED, Y_MORE);
    }
    return sc;
}

// ---------------------------------------------------------------- GitHub context

static const char *pr_state_text(const cs_pr_t *pr, char *buf, int cap)
{
    if (!strcmp(pr->status, "ready")) {
        return "ready to merge";
    }
    if (!strcmp(pr->status, "running")) {
        snprintf(buf, cap, "CI %d/%d", pr->checks_n, pr->checks_of);
        return buf;
    }
    if (!strcmp(pr->status, "changes_requested")) {
        return "changes requested";
    }
    if (!strcmp(pr->status, "review")) {
        return "awaiting review";
    }
    return pr->status;
}

// The twin carries at most CS_MAX_ITEMS items, so a full list may mean more.
static void list_hero(lv_obj_t *root, int count, const char *noun)
{
    char buf[16];
    snprintf(buf, sizeof(buf), count >= CS_MAX_ITEMS ? "%d+" : "%d", count);
    theme_hero(root, buf, C_TEXT, noun, C_MUTED, Y_HERO);
}

// A speech bubble drawn from boxes (no third-party icons): a rounded outline and a small tail.
static void comment_bubble(lv_obj_t *parent, uint32_t color)
{
    lv_obj_t *b = theme_box(parent, 0, 0, 22, 22);
    lv_obj_t *body = theme_box(b, 0, 2, 22, 15);
    lv_obj_set_style_radius(body, 5, 0);
    lv_obj_set_style_border_width(body, 2, 0);
    lv_obj_set_style_border_color(body, C(color), 0);
    lv_obj_t *tail = theme_box(b, 5, 15, 5, 6);
    lv_obj_set_style_bg_color(tail, C(color), 0);
    lv_obj_set_style_bg_opa(tail, LV_OPA_COVER, 0);
}

// What GitHub shows under a pull request (screen set v2): checks "4/4" with a tick (green), a spinner
// (amber, running) or a cross (red, failing); the comment count in a bubble, hidden at 0; "repo #n".
static void pr_meta(lv_obj_t *line, const void *ctx)
{
    const cs_pr_t *pr = ctx;
    char buf[CS_SHORT + 24]; // "repo #n" with the longest repo name
    if (pr->checks_of > 0) {
        // An older cloud sends no checksState: the PR status says whether checks run or failed.
        const char *st = pr->checks_state;
        bool failing = !strcmp(st, "failing") ||
            (!st[0] && !strcmp(pr->status, "changes_requested") && pr->checks_n < pr->checks_of);
        bool running = !failing && (!strcmp(st, "running") || (!st[0] && !strcmp(pr->status, "running")));
        uint32_t c = failing ? C_RED : running ? C_AMBER : C_GREEN;
        if (running) {
            widget_spinner(line, 20, c);
        }
        snprintf(buf, sizeof(buf), "%s%d/%d",
            running       ? ""
                : failing ? LV_SYMBOL_CLOSE " "
                          : LV_SYMBOL_OK " ",
            pr->checks_n, pr->checks_of);
        theme_label(line, buf, T_BODY, c);
    }
    if (pr->comments > 0) {
        comment_bubble(line, C_MUTED);
        snprintf(buf, sizeof(buf), "%d", pr->comments);
        theme_label(line, buf, T_BODY, C_MUTED);
    }
    char repo[CS_SHORT];
    short_repo(pr->repo, repo, sizeof(repo));
    snprintf(buf, sizeof(buf), "%s #%d", repo, pr->number);
    theme_label(line, buf, T_BODY, C_MUTED);
}

screen_t screen_prs(lv_obj_t *parent, const cube_state_t *s, time_t now, lv_event_cb_t on_row)
{
    screen_t sc = ctx_base(parent);
    theme_context_header(sc.root, "PULL REQUESTS");
    if (!s->sources.github.ok && s->github.pr_count == 0) {
        unavailable(sc.root, CS_REASON_SOURCE_ERROR, "", "GitHub", s->sources.github.last_ok_at, now);
    } else if (s->github.pr_count == 0) {
        empty_state(sc.root, "No open pull requests", "Counts open pull requests in your repositories",
            s->sources.github.last_ok_at, now);
    } else {
        list_hero(sc.root, s->github.pr_count, "open");
        bool top_ready = false;
        int shown = 0;
        for (int i = 0; i < s->github.pr_count && i < WIDGET_LIST_ROWS; i++, shown++) {
            const cs_pr_t *pr = &s->github.prs[i];
            widget_row_t r = {.title = pr->title,
                .is_new = pr->is_new,
                .no_icon = true,
                .meta = pr_meta,
                .meta_ctx = pr,
                .ticker = i == 0};
            if (!strcmp(pr->status, "ready")) {
                top_ready = top_ready || i == 0;
            }
            widget_row(sc.root, Y_ROW1 + i * ROW_H, &r, on_row, (void *)(intptr_t)i);
        }
        more(sc.root, s->github.pr_count, shown);
        theme_footer(sc.root, top_ready ? "tap, then hold to merge" : "tap for details", C_MUTED);
    }
    return sc;
}

static void check_line(lv_obj_t *root, int y, bool ok, const char *text)
{
    char buf[112];
    snprintf(buf, sizeof(buf), "%s  %s", ok ? LV_SYMBOL_OK : LV_SYMBOL_MINUS, text);
    theme_center(root, buf, T_BODY, ok ? C_GREEN_TEXT : C_MUTED, y);
}

screen_t screen_merge(lv_obj_t *parent, const cs_pr_t *pr, bool paused)
{
    screen_t sc = detail_base(parent);
    bool ready = !strcmp(pr->status, "ready") && !paused;
    sc.ring = widget_ring(sc.root, 438, 14, ready ? C_GREEN : C_LINE, C_LINE, 0);

    const char *title = ready ? "READY TO MERGE" : paused ? "AUTO-MERGE PAUSED" : "NOT READY";
    uint32_t color = ready ? C_GREEN : paused ? C_AMBER : C_MUTED;
    lv_obj_t *h = theme_header(sc.root, title, color);
    lv_obj_set_y(h, 64);

    char repo[CS_SHORT], buf[96], st[32];
    short_repo(pr->repo, repo, sizeof(repo));
    snprintf(buf, sizeof(buf), "%s #%d", repo, pr->number);
    theme_center(sc.root, buf, T_BODY, C_MUTED, 100);
    theme_paragraph(sc.root, pr->title, T_TITLE, C_TEXT, 134, 340, 2);

    bool approvals_ok = pr->approvals_of > 0 && pr->approvals_n >= pr->approvals_of;
    bool checks_ok = (pr->checks_of > 0 && pr->checks_n >= pr->checks_of) || !strcmp(pr->status, "ready");
    snprintf(buf, sizeof(buf), "%d/%d approvals", pr->approvals_n, pr->approvals_of);
    check_line(sc.root, 226, approvals_ok, buf);
    snprintf(buf, sizeof(buf), "%d/%d checks", pr->checks_n, pr->checks_of);
    check_line(sc.root, 260, checks_ok, buf);

    if (ready) {
        theme_center(sc.root, "Hold 1.5 s to merge", T_PRIMARY, C_TEXT, 304);
        sc.footer = theme_center(sc.root, "lift to cancel", T_BODY, C_MUTED, 344);
    } else if (paused) {
        theme_center(sc.root, "Stand the cube up", T_PRIMARY, C_TEXT, 304);
        sc.footer = theme_center(sc.root, "to resume", T_BODY, C_MUTED, 344);
    } else {
        bool bad = !strcmp(pr->status, "changes_requested") || !strcmp(pr->status, "conflict");
        theme_center(sc.root, pr_state_text(pr, st, sizeof(st)), T_PRIMARY, bad ? C_RED : C_AMBER, 304);
        sc.footer = theme_center(sc.root, "swipe to go back", T_BODY, C_MUTED, 344);
    }
    return sc;
}

// The type badge of an issue (ADR 0020): BUG red, FEATURE blue, TASK and custom types neutral; caps, at
// most 10 characters.
static void issue_type_badge(lv_obj_t *parent, const char *type)
{
    char caps[12];
    int i = 0;
    for (; type[i] && i < 10; i++) {
        caps[i] = (char)((type[i] >= 'a' && type[i] <= 'z') ? type[i] - 32 : type[i]);
    }
    caps[i] = '\0';
    bool bug = !strcmp(caps, "BUG"), feature = !strcmp(caps, "FEATURE");
    lv_obj_t *l = theme_label(parent, caps, T_BODY, bug ? C_RED : feature ? C_BLUE_TEXT : C_TEXT2);
    lv_obj_set_style_bg_color(l, C(bug ? C_RED_FILL : feature ? C_BLUE_FILL : C_CTX_GH_DOT_OFF), 0);
    lv_obj_set_style_bg_opa(l, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(l, 6, 0);
    lv_obj_set_style_pad_hor(l, 8, 0);
    lv_obj_set_style_text_letter_space(l, 1, 0);
}

// "review - repo #n" in amber, or the issue's type badge and "repo #n" ("issue - repo #n" without a type).
static void issue_meta(lv_obj_t *line, const void *ctx)
{
    const cs_issue_t *it = ctx;
    char repo[CS_SHORT], buf[CS_SHORT + 32];
    short_repo(it->repo, repo, sizeof(repo));
    if (!strcmp(it->kind, "review_requested")) {
        snprintf(buf, sizeof(buf), "review - %s #%d", repo, it->number);
        theme_label(line, buf, T_BODY, C_AMBER);
        return;
    }
    if (it->type[0]) {
        issue_type_badge(line, it->type);
        snprintf(buf, sizeof(buf), "%s #%d", repo, it->number);
    } else {
        snprintf(buf, sizeof(buf), "issue - %s #%d", repo, it->number);
    }
    theme_label(line, buf, T_BODY, C_MUTED);
}

// Issues (screen set v2, was "Assigned to me", header ISSUES since ADR 0024): review requests first (the
// cloud sorts them), then issues with their type. The hero is the total with the reviews as its word ("5 - 1
// review").
screen_t screen_issues(lv_obj_t *parent, const cube_state_t *s, time_t now)
{
    screen_t sc = ctx_base(parent);
    theme_context_header(sc.root, "ISSUES");
    if (!s->sources.github.ok && s->github.issue_count == 0) {
        unavailable(sc.root, CS_REASON_SOURCE_ERROR, "", "GitHub", s->sources.github.last_ok_at, now);
    } else if (s->github.issue_count == 0) {
        empty_state(sc.root, "Nothing for you", "Counts issues and review requests assigned to you",
            s->sources.github.last_ok_at, now);
    } else {
        int reviews = 0;
        for (int i = 0; i < s->github.issue_count; i++) {
            reviews += !strcmp(s->github.issues[i].kind, "review_requested") ? 1 : 0;
        }
        char value[16], word[24];
        snprintf(value, sizeof(value), s->github.issue_count >= CS_MAX_ITEMS ? "%d+" : "%d",
            s->github.issue_count);
        snprintf(word, sizeof(word), "%d review%s", reviews, reviews == 1 ? "" : "s");
        theme_hero(
            sc.root, value, C_TEXT, reviews > 0 ? word : "for you", reviews > 0 ? C_AMBER : C_MUTED, Y_HERO);
        int shown = 0;
        for (int i = 0; i < s->github.issue_count && i < WIDGET_LIST_ROWS; i++, shown++) {
            const cs_issue_t *it = &s->github.issues[i];
            bool review = !strcmp(it->kind, "review_requested");
            widget_row_t r = {.title = it->title,
                .is_new = it->is_new,
                .meta = issue_meta,
                .meta_ctx = it,
                .ticker = i == 0};
            if (review) {
                r.icon = LV_SYMBOL_EYE_OPEN;
                r.icon_color = C_AMBER;
            }
            widget_row(sc.root, Y_ROW1 + i * ROW_H, &r, NULL, NULL);
        }
        more(sc.root, s->github.issue_count, shown);
        theme_footer(sc.root, "reply on GitHub", C_MUTED);
    }
    return sc;
}

// ---------------------------------------------------------------- coding agents (ADR 0007)

#define MARK_W 30
#define BREATH_MS 1200 // one way; a full breath is 2.4 s

static void scale_exec(void *var, int32_t v)
{
    lv_obj_set_style_transform_scale(var, v, 0);
}

// The hero of a session waiting for the owner breathes: scale 1 -> 1.05 and back, every 2.4 s.
static void breathe(lv_obj_t *label)
{
    lv_obj_set_style_transform_pivot_x(label, SAFE_W / 2, 0);
    lv_obj_set_style_transform_pivot_y(label, lv_font_get_line_height(T_HERO) / 2, 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, label);
    lv_anim_set_exec_cb(&a, scale_exec);
    lv_anim_set_values(&a, LV_SCALE_NONE, LV_SCALE_NONE * 105 / 100);
    lv_anim_set_duration(&a, BREATH_MS);
    lv_anim_set_reverse_duration(&a, BREATH_MS);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_start(&a);
}

// State icon: amber for what waits for the owner, the usual colours otherwise.
static void agent_icon(lv_obj_t *row, const char *state, int line1)
{
    const char *sym = NULL;
    uint32_t color = C_MUTED;
    if (!strcmp(state, "working")) {
        lv_obj_t *sp = widget_spinner(row, 26, C_TEXT);
        lv_obj_set_pos(sp, 16, 8 + (line1 - 26) / 2);
        return;
    }
    if (!strcmp(state, "needs_answer")) {
        // A question mark in a circle (no such symbol in the built-in font).
        lv_obj_t *ring = theme_box(row, 12, 8 + (line1 - MARK_W) / 2, MARK_W, MARK_W);
        lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_color(ring, C(C_AMBER), 0);
        lv_obj_set_style_border_width(ring, 3, 0);
        lv_obj_set_style_border_opa(ring, LV_OPA_COVER, 0);
        lv_obj_center(theme_label(ring, "?", T_BODY, C_AMBER));
        return;
    }
    if (!strcmp(state, "needs_approval")) {
        sym = LV_SYMBOL_WARNING;
        color = C_AMBER;
    } else if (!strcmp(state, "needs_review")) {
        sym = LV_SYMBOL_EYE_OPEN;
        color = C_AMBER;
    } else if (!strcmp(state, "done")) {
        sym = LV_SYMBOL_OK;
        color = C_GREEN;
    } else if (!strcmp(state, "failed")) {
        sym = LV_SYMBOL_CLOSE;
        color = C_RED;
    } else {
        sym = LV_SYMBOL_MINUS;
        color = theme_context()->secondary;
    }
    lv_obj_set_pos(theme_label(row, sym, T_PRIMARY, color), 12, 8);
}

// Which agent: a generic letter in a rounded square (C = Claude Code, G = GitHub Copilot). No logos.
static void agent_mark(lv_obj_t *row, const char *source, int x, int y)
{
    lv_obj_t *m = theme_box(row, x, y, MARK_W, MARK_W);
    lv_obj_set_style_radius(m, 7, 0);
    lv_obj_set_style_border_color(m, C(theme_context()->secondary), 0);
    lv_obj_set_style_border_width(m, 2, 0);
    lv_obj_set_style_border_opa(m, LV_OPA_COVER, 0);
    lv_obj_center(theme_label(m, !strcmp(source, "copilot") ? "G" : "C", T_BODY, theme_context()->secondary));
}

static const char *agent_state_text(const char *state)
{
    static const char *const MAP[][2] = {{"needs_approval", "approve"}, {"needs_answer", "answer"},
        {"needs_review", "review"}, {"working", "working"}, {"done", "done"}, {"failed", "failed"},
        {"idle", "idle"}};
    for (size_t i = 0; i < sizeof(MAP) / sizeof(MAP[0]); i++) {
        if (!strcmp(state, MAP[i][0])) {
            return MAP[i][1];
        }
    }
    return state;
}

// A large row like widget_row: state icon, source mark and title (or project), then "approve - 2 min - Bash".
static void agent_row(lv_obj_t *root, int y, const cs_agent_t *a, time_t now)
{
    lv_obj_t *row = theme_box(root, SAFE_X, y, SAFE_W, ROW_H);
    int line1 = lv_font_get_line_height(T_PRIMARY);
    int x = 52;
    agent_icon(row, a->state, line1);
    agent_mark(row, a->source, x, 8 + (line1 - MARK_W) / 2);
    // The session's own title when the owner enabled it (ADR 0023); otherwise the project folder.
    lv_obj_set_pos(
        theme_line(row, a->title[0] ? a->title : a->project, T_PRIMARY_PL, C_TEXT, SAFE_W - x - MARK_W - 16),
        x + MARK_W + 8, 8);

    // The age of a review is the PR's business; everywhere else it says how long the state lasts.
    char ag[16] = "", sub[128];
    if (strcmp(a->state, "idle") && strcmp(a->state, "needs_review")) {
        cube_state_age(a->since, now, ag, sizeof(ag));
    }
    snprintf(sub, sizeof(sub), "%s%s%s%s%s", agent_state_text(a->state), ag[0] ? " - " : "", ag,
        a->detail[0] ? " - " : "", a->detail);
    bool waits = cube_state_agent_needs_owner(a);
    uint32_t color = waits ? C_AMBER : !strcmp(a->state, "failed") ? C_RED : theme_context()->secondary;
    lv_obj_set_pos(theme_line(row, sub, T_BODY, color, SAFE_W - x - 8), x, 8 + line1 + 2);
    if (theme_entry_anim()) {
        widget_rise_in(row, (uint32_t)(y - Y_ROW1) / ROW_H * 150 + 80);
    }
}

screen_t screen_agents(lv_obj_t *parent, const cube_state_t *s, time_t now)
{
    screen_t sc = ctx_base(parent);
    const typeof(s->agents) *ag = &s->agents;
    const theme_ctx_t *ctx = theme_context();
    theme_header(sc.root, "CODING AGENTS", ctx->header);

    char hero[32];
    uint32_t color = C_TEXT;
    bool need_you = !strcmp(ag->hero, "need_you");
    if (need_you) {
        snprintf(hero, sizeof(hero), "%d need you", ag->waiting);
        color = C_AMBER;
    } else if (!strcmp(ag->hero, "failed")) {
        snprintf(hero, sizeof(hero), "%d failed", ag->failed);
        color = C_RED;
    } else if (!strcmp(ag->hero, "working")) {
        snprintf(hero, sizeof(hero), "%d working", ag->working);
    } else {
        snprintf(hero, sizeof(hero), "%d session%s", ag->total, ag->total == 1 ? "" : "s");
    }
    lv_obj_t *h = theme_center(sc.root, hero, T_HERO, color, Y_HERO);
    if (need_you) {
        // The ring glows and the hero breathes while something waits; nothing else on the cube moves like it.
        widget_pulse(widget_ring(sc.root, SCREEN_W, RING_W + 4, ctx->ring, 0, 1000), 2 * BREATH_MS);
        breathe(h);
    } else if (theme_entry_anim()) {
        theme_pop_in(h, SAFE_W, lv_font_get_line_height(T_HERO));
    }

    int shown = 0;
    for (int i = 0; i < ag->count && i < WIDGET_LIST_ROWS; i++, shown++) {
        agent_row(sc.root, Y_ROW1 + i * ROW_H, &ag->items[i], now);
    }
    more(sc.root, ag->total, shown);
    theme_footer(sc.root, "answer on your laptop", ctx->secondary);
    return sc;
}

// ---------------------------------------------------------------- details

screen_t screen_report_loading(lv_obj_t *parent, const cs_investigation_t *inv)
{
    screen_t sc = detail_base(parent);
    theme_center(sc.root, inv->entity, T_BODY, C_MUTED, 64);
    theme_paragraph(sc.root, inv->title, T_TITLE, C_TEXT, 100, 340, 2);
    lv_obj_t *sp = widget_spinner(sc.root, 48, C_BLUE);
    lv_obj_align(sp, LV_ALIGN_CENTER, 0, 30);
    sc.status = theme_center(sc.root, "fetching the report...", T_BODY, C_MUTED, 306);
    theme_footer(sc.root, "swipe to go back", C_MUTED);
    return sc;
}

screen_t screen_report(lv_obj_t *parent, const cube_report_t *r, lv_event_cb_t on_button)
{
    screen_t sc = detail_base(parent);
    theme_center(sc.root, r->entity, T_BODY, C_MUTED, 60);
    theme_paragraph(sc.root, r->title, T_PRIMARY, C_TEXT, 94, 340, 2);
    // One section at legible size: the root cause when Bluebox has one, else the summary.
    // "Read" plays the whole report.
    bool rc = r->root_cause[0] != '\0';
    theme_center(sc.root, rc ? "ROOT CAUSE" : "SUMMARY", T_BODY, C_MUTED, 168);
    theme_paragraph(sc.root, rc ? r->root_cause : r->summary, T_BODY, C_TEXT, 200, SAFE_W, 3);

    lv_obj_t *read = theme_button(
        sc.root, LV_SYMBOL_VOLUME_MAX " Read", C_TEXT, C_BG, SCREEN_W / 2 - BTN_W - 8, BTN_Y, BTN_W);
    lv_obj_add_event_cb(read, on_button, LV_EVENT_CLICKED, (void *)(intptr_t)1);
    lv_obj_t *reply =
        theme_button(sc.root, LV_SYMBOL_AUDIO " Reply", C_BLUE_BTN, C_TEXT, SCREEN_W / 2 + 8, BTN_Y, BTN_W);
    lv_obj_add_event_cb(reply, on_button, LV_EVENT_CLICKED, (void *)(intptr_t)2);
    sc.footer = theme_footer(sc.root, r->truncated ? "shortened for the cube" : "", C_MUTED);
    return sc;
}

screen_t screen_message(
    lv_obj_t *parent, const char *symbol, uint32_t color, const char *title, const char *text)
{
    screen_t sc = detail_base(parent);
    theme_center(sc.root, symbol, T_HERO, color, 126);
    theme_center(sc.root, title, T_TITLE, C_TEXT, 196);
    theme_paragraph(sc.root, text, T_BODY, C_MUTED, 246, SAFE_W, 3);
    return sc;
}

// ---------------------------------------------------------------- overlays

screen_t screen_incident(lv_obj_t *parent, const cube_state_t *s, lv_event_cb_t on_button)
{
    screen_t sc = base(parent);
    lv_obj_t *ring = widget_ring(sc.root, 456, 10, C_RED, 0, 1000);
    widget_pulse(ring, 2000);
    lv_obj_t *h = theme_header(sc.root, "NOBODY ON IT", C_RED);
    lv_obj_set_y(h, 74);
    theme_center(sc.root, s->incident.entity, T_BODY, C_MUTED, 110);
    theme_paragraph(sc.root, s->incident.title, T_TITLE, C_TEXT, 144, 340, 2);
    theme_paragraph(sc.root, s->incident.detail, T_BODY, C_TEXT2, 232, 340, 2);
    lv_obj_t *rep =
        theme_button(sc.root, LV_SYMBOL_FILE " Report", C_TEXT, C_BG, SCREEN_W / 2 - BTN_W - 8, BTN_Y, BTN_W);
    lv_obj_add_event_cb(rep, on_button, LV_EVENT_CLICKED, (void *)(intptr_t)1);
    lv_obj_t *ask =
        theme_button(sc.root, LV_SYMBOL_AUDIO " Ask", C_RED_BTN, C_TEXT, SCREEN_W / 2 + 8, BTN_Y, BTN_W);
    lv_obj_add_event_cb(ask, on_button, LV_EVENT_CLICKED, (void *)(intptr_t)2);
    char ag[16], buf[32] = "";
    age(s->incident.since, time(NULL), ag, sizeof(ag));
    if (ag[0]) {
        snprintf(buf, sizeof(buf), "since %s", ag);
    }
    theme_footer(sc.root, buf, C_MUTED);
    return sc;
}

screen_t screen_paused(lv_obj_t *parent, int prs_waiting)
{
    screen_t sc = base(parent);
    lv_obj_t *ring = widget_ring(sc.root, 80, 3, C_AMBER, 0, 1000);
    lv_obj_align(ring, LV_ALIGN_CENTER, 0, -96);
    lv_obj_t *ic = theme_label(sc.root, LV_SYMBOL_PAUSE, T_TITLE, C_AMBER);
    lv_obj_align(ic, LV_ALIGN_CENTER, 0, -96);
    theme_center(sc.root, "Auto-merge paused", T_TITLE, C_AMBER, 186);
    theme_paragraph(
        sc.root, "Each PR waits for you. Stand the cube up to resume.", T_BODY, C_TEXT2, 236, SAFE_W, 2);
    char buf[48];
    snprintf(buf, sizeof(buf), "%d PR%s waiting", prs_waiting, prs_waiting == 1 ? "" : "s");
    theme_center(sc.root, buf, T_BODY, C_MUTED, 312);
    return sc;
}

screen_t screen_offline(lv_obj_t *parent, time_t last_update, time_t now, const char *ssid)
{
    screen_t sc = base(parent);
    theme_center(sc.root, LV_SYMBOL_WIFI, T_HERO, C_MUTED, 112);
    theme_center(sc.root, "No connection", T_TITLE, C_TEXT, 182);
    char ag[16], buf[128];
    age(last_update, now, ag, sizeof(ag));
    if (ag[0]) {
        snprintf(buf, sizeof(buf), "Last state %s ago", ag);
    } else {
        strlcpy(buf, "No state received yet", sizeof(buf));
    }
    theme_center(sc.root, buf, T_BODY, C_TEXT2, 230);
    theme_center(sc.root, "Retrying...", T_BODY, C_MUTED, 264);
    lv_obj_t *sp = widget_spinner(sc.root, 22, C_MUTED);
    snprintf(buf, sizeof(buf), "Wi-Fi %s", ssid && ssid[0] ? ssid : "-");
    lv_obj_t *l = theme_label(sc.root, buf, T_BODY, C_MUTED);
    lv_obj_update_layout(l);
    int lw = lv_obj_get_width(l) > 260 ? 260 : lv_obj_get_width(l);
    lv_obj_set_size(l, lw, lv_font_get_line_height(T_BODY));
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    int w = 22 + 10 + lw;
    lv_obj_set_pos(sp, (SCREEN_W - w) / 2, 312);
    lv_obj_set_pos(l, (SCREEN_W - w) / 2 + 32, 308);
    return sc;
}

// ---------------------------------------------------------------- waiting (no screen has data)

#define WAIT_CX (SCREEN_W / 2)
#define WAIT_CY 150 // centre of the cube and the rings
#define WAIT_CUBE 28
#define WAIT_CUBE_MAX (WAIT_CUBE * 118 / 100)
#define WAIT_BREATH_MS 1500 // each way: 3 s per breath
#define WAIT_RINGS 3
#define WAIT_RING_D 200
#define WAIT_RING_MIN (WAIT_RING_D * 15 / 100)
#define WAIT_RING_MS 3000
#define WAIT_RING_GAP_MS 1000
#define WAIT_DOTS_MS 1500
#define WAIT_DOTS_GAP_MS 250
#define WAIT_DOT_LOW 60 // opacity of a dot between its blinks
#define WAIT_TITLE_Y 262 // "Nothing yet"
#define WAIT_TEXT_Y 306 // "Waiting for signals"
#define WAIT_SRC_Y 346 // top of the source slot: its icon, then its name over its status
#define WAIT_ICON 64 // icon cell; the GitHub mark is drawn 1:1, the Bluebox mark is a little narrower
#define WAIT_ICON_GAP 14 // between the icon and its two lines
#define WAIT_SLOT_MS 2500 // one source in front
#define WAIT_MORPH_MS 400 // one source shrinks and fades out while the next grows and fades in
#define WAIT_MORPH_SCALE (LV_SCALE_NONE * 6 / 10)
#define WAIT_K 1024 // fixed-point 1.0 for the morph

// The rings, the cube and the dots animate size and opacity only: no object transform, so LVGL
// draws without an extra layer. The source icons are images (a canvas is one) and the morph scales
// them with lv_image_set_scale, an image property drawn in place, and only while it runs. Nothing
// is allocated per frame. Every animation belongs to an object of the screen and goes with it.

// A square of side v, kept centred on the cube's place.
static void cube_exec(void *var, int32_t v)
{
    lv_obj_set_size(var, v, v);
    lv_obj_set_pos(var, WAIT_CX - v / 2, WAIT_CY - v / 2);
}

// v 0..1000: a ring grows from 0.15 to 1 of its size while fading from 0.9 to 0.
static void ring_exec(void *var, int32_t v)
{
    int32_t d = WAIT_RING_MIN + (WAIT_RING_D - WAIT_RING_MIN) * v / 1000;
    lv_obj_set_size(var, d, d);
    lv_obj_set_pos(var, WAIT_CX - d / 2, WAIT_CY - d / 2);
    lv_obj_set_style_opa(var, (lv_opa_t)(LV_OPA_COVER * 9 * (1000 - v) / 10000), 0);
}

// v 0..WAIT_DOTS_MS: up and down once in the first two thirds of the cycle, then low.
static void dot_exec(void *var, int32_t v)
{
    int32_t half = WAIT_DOTS_MS / 3;
    int32_t span = LV_OPA_COVER - WAIT_DOT_LOW;
    int32_t opa = v < half ? WAIT_DOT_LOW + span * v / half
        : v < 2 * half     ? LV_OPA_COVER - span * (v - half) / half
                           : WAIT_DOT_LOW;
    lv_obj_set_style_opa(var, (lv_opa_t)opa, 0);
}

static void wait_anim(lv_obj_t *obj, lv_anim_exec_xcb_t exec, int32_t from, int32_t to, uint32_t ms,
    uint32_t back_ms, uint32_t delay_ms)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, exec);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_reverse_duration(&a, back_ms);
    lv_anim_set_delay(&a, delay_ms);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_early_apply(&a, false); // a staggered item keeps its resting look until its turn
    if (back_ms) {
        lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    }
    lv_anim_start(&a);
}

typedef enum { WAIT_SRC_OK, WAIT_SRC_ERROR, WAIT_SRC_OFF, WAIT_SRC_HIDDEN } wait_src_t;

static wait_src_t wait_source(cs_source_status_t st)
{
    return st == CS_SOURCE_OK ? WAIT_SRC_OK : st == CS_SOURCE_NOT_CONNECTED ? WAIT_SRC_OFF : WAIT_SRC_ERROR;
}

// The agents source is a section (ADR 0007): absent when no agent source is connected.
static wait_src_t wait_agents(const cube_state_t *s)
{
    if (s->agents.state == CS_SECTION_OK) {
        return WAIT_SRC_OK;
    }
    if (s->agents.state == CS_SECTION_MISSING) {
        return WAIT_SRC_HIDDEN;
    }
    return s->agents.reason == CS_REASON_NOT_SUPPORTED ||
            s->agents.reason == CS_REASON_DYNATRACE_NOT_CONNECTED
        ? WAIT_SRC_OFF
        : WAIT_SRC_ERROR;
}

// Source icons, one function per source so an asset can replace a drawing. Each returns an
// lv_image (a canvas is one) that fits a WAIT_ICON square.

// `ok` keeps the Bluebox mark in its brand blues; otherwise all four facets take `color`.
static lv_obj_t *icon_bluebox(lv_obj_t *parent, int size, bool ok, uint32_t color)
{
    const uint32_t flat[4] = {color, color, color, color};
    return logo_create(parent, size, ok ? LOGO_BRAND : flat);
}

// The official GitHub mark (owner-supplied asset, github_mark.c): an A8 mask that takes the
// recolour as its colour. Drawn at its own size; scaled only if the cell differs.
static lv_obj_t *icon_github(lv_obj_t *parent, int size, uint32_t color)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, &github_mark_64);
    lv_obj_set_style_image_recolor(img, C(color), 0);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    if (size != github_mark_64.header.w) {
        lv_image_set_scale(img, (uint32_t)(LV_SCALE_NONE * size / github_mark_64.header.w));
    }
    return img;
}

static void icon_rect(lv_layer_t *layer, int x1, int y1, int x2, int y2, int radius, uint32_t color)
{
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = C(color);
    dsc.bg_opa = LV_OPA_COVER;
    dsc.radius = radius;
    lv_area_t area = {x1, y1, x2, y2};
    lv_draw_rect(layer, &dsc, &area);
}

static void icon_free_buf(lv_event_t *e)
{
    lv_draw_buf_destroy(lv_event_get_user_data(e));
}

// A generic robot head (no product's mascot): an antenna with a ball, small ears, a rounded head
// with two round eyes and a mouth cut out in `cutout`, the colour of the background it sits on. Laid out
// on a 64 px grid.
static lv_obj_t *icon_robot(lv_obj_t *parent, int size, uint32_t color, uint32_t cutout)
{
    lv_draw_buf_t *buf = lv_draw_buf_create(size, size, LV_COLOR_FORMAT_ARGB8888, 0);
    if (!buf) {
        return NULL;
    }
    lv_obj_t *canvas = lv_canvas_create(parent);
    lv_canvas_set_draw_buf(canvas, buf);
    lv_obj_add_event_cb(canvas, icon_free_buf, LV_EVENT_DELETE, buf);
    lv_canvas_fill_bg(canvas, lv_color_black(), LV_OPA_TRANSP);

#define U(v) ((v) * size / 64)
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);
    icon_rect(&layer, U(26), U(1), U(37), U(12), LV_RADIUS_CIRCLE, color); // antenna ball
    icon_rect(&layer, U(30), U(10), U(33), U(20), 0, color); // antenna
    icon_rect(&layer, U(1), U(32), U(8), U(48), U(3), color); // ears
    icon_rect(&layer, U(55), U(32), U(62), U(48), U(3), color);
    icon_rect(&layer, U(6), U(18), U(57), U(62), U(12), color); // head
    icon_rect(&layer, U(15), U(30), U(27), U(42), LV_RADIUS_CIRCLE, cutout); // eyes
    icon_rect(&layer, U(36), U(30), U(48), U(42), LV_RADIUS_CIRCLE, cutout);
    icon_rect(&layer, U(22), U(50), U(41), U(54), U(2), cutout); // mouth
    lv_canvas_finish_layer(canvas, &layer);
#undef U
    return canvas;
}

typedef enum { WAIT_ICON_BLUEBOX, WAIT_ICON_GITHUB, WAIT_ICON_ROBOT } wait_icon_t;

static lv_obj_t *wait_icon(lv_obj_t *parent, wait_icon_t icon, bool ok, uint32_t color)
{
    switch (icon) {
    case WAIT_ICON_BLUEBOX:
        return icon_bluebox(parent, WAIT_ICON, ok, color);
    case WAIT_ICON_GITHUB:
        return icon_github(parent, WAIT_ICON, color);
    case WAIT_ICON_ROBOT:
        return icon_robot(parent, WAIT_ICON, color, C_BG);
    }
    return NULL;
}

// Ease in and out (smoothstep) on 0..WAIT_K.
static int32_t wait_ease(int32_t x)
{
    return (int32_t)((int64_t)x * x * (3 * WAIT_K - 2 * x) / ((int64_t)WAIT_K * WAIT_K));
}

// k 0 (gone) .. WAIT_K (in front): the slot's opacity, and its icon's size from WAIT_MORPH_SCALE to
// 1. Only changed values are set, so a slot at rest costs nothing per frame.
static void wait_slot_set(lv_obj_t *slot, int32_t k)
{
    lv_opa_t opa = (lv_opa_t)(LV_OPA_COVER * k / WAIT_K);
    if (lv_obj_get_style_opa(slot, 0) != opa) {
        lv_obj_set_style_opa(slot, opa, 0);
    }
    lv_obj_t *icon = lv_obj_get_child(lv_obj_get_child(slot, 0), 0); // cell -> image
    uint32_t scale = (uint32_t)(WAIT_MORPH_SCALE + (LV_SCALE_NONE - WAIT_MORPH_SCALE) * k / WAIT_K);
    if (icon && lv_image_get_scale(icon) != (int32_t)scale) {
        lv_image_set_scale(icon, scale);
    }
}

// v 0..n * WAIT_SLOT_MS, one value for all slots so they cannot drift apart. At v = 0 the first
// slot is in front; slot i takes over at i * WAIT_SLOT_MS - WAIT_MORPH_MS, growing in while the
// slot before it shrinks out.
static void morph_exec(void *var, int32_t v)
{
    lv_obj_t *holder = var;
    int32_t n = (int32_t)lv_obj_get_child_count(holder);
    int32_t period = n * WAIT_SLOT_MS;
    for (int32_t i = 0; i < n; i++) {
        int32_t t = ((v + WAIT_MORPH_MS - i * WAIT_SLOT_MS) % period + period) % period;
        int32_t k = 0; // gone
        if (t < WAIT_MORPH_MS) { // growing in
            k = wait_ease(t * WAIT_K / WAIT_MORPH_MS);
        } else if (t < WAIT_SLOT_MS) { // in front
            k = WAIT_K;
        } else if (t < WAIT_SLOT_MS + WAIT_MORPH_MS) { // shrinking out
            k = WAIT_K - wait_ease((t - WAIT_SLOT_MS) * WAIT_K / WAIT_MORPH_MS);
        }
        wait_slot_set(lv_obj_get_child(holder, i), k);
    }
}

screen_t screen_waiting(lv_obj_t *parent, const cube_state_t *s)
{
    screen_t sc = base(parent);

    // Radar ping: three rings leave the cube one second apart.
    for (int i = 0; i < WAIT_RINGS; i++) {
        lv_obj_t *ring = theme_box(
            sc.root, WAIT_CX - WAIT_RING_MIN / 2, WAIT_CY - WAIT_RING_MIN / 2, WAIT_RING_MIN, WAIT_RING_MIN);
        lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(ring, 3, 0);
        lv_obj_set_style_border_color(ring, C(C_BLUE), 0);
        lv_obj_set_style_opa(ring, LV_OPA_TRANSP, 0);
        wait_anim(ring, ring_exec, 0, 1000, WAIT_RING_MS, 0, (uint32_t)i * WAIT_RING_GAP_MS);
    }

    lv_obj_t *cube =
        theme_box(sc.root, WAIT_CX - WAIT_CUBE / 2, WAIT_CY - WAIT_CUBE / 2, WAIT_CUBE, WAIT_CUBE);
    lv_obj_set_style_radius(cube, 6, 0);
    lv_obj_set_style_bg_color(cube, C(C_BLUE_FILL_DEEP), 0);
    lv_obj_set_style_bg_opa(cube, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(cube, 3, 0);
    lv_obj_set_style_border_color(cube, C(C_BLUE_PALE), 0);
    lv_obj_t *core = theme_box(cube, 0, 0, 8, 8);
    lv_obj_set_style_radius(core, 4, 0);
    lv_obj_set_style_bg_color(core, C(C_BLUE_PALE), 0);
    lv_obj_set_style_bg_opa(core, LV_OPA_COVER, 0);
    lv_obj_align(core, LV_ALIGN_CENTER, 0, 0);
    wait_anim(cube, cube_exec, WAIT_CUBE, WAIT_CUBE_MAX, WAIT_BREATH_MS, WAIT_BREATH_MS, 0);

    theme_center(sc.root, "Nothing yet", T_TITLE, C_TEXT, WAIT_TITLE_Y);

    // "Waiting for signals" and three dots that blink in turn, centred together.
    static const char WAITING[] = "Waiting for signals";
    int tw = lv_text_get_width(WAITING, sizeof(WAITING) - 1, T_BODY, 0);
    int dw = lv_text_get_width(".", 1, T_BODY, 0);
    int x = (SCREEN_W - tw - 3 * dw) / 2;
    lv_obj_t *waiting = theme_label(sc.root, WAITING, T_BODY, C_MUTED);
    lv_obj_set_pos(waiting, x, WAIT_TEXT_Y);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *dot = theme_label(sc.root, ".", T_BODY, C_MUTED);
        lv_obj_set_pos(dot, x + tw + i * dw, WAIT_TEXT_Y);
        lv_obj_set_style_opa(dot, WAIT_DOT_LOW, 0);
        wait_anim(dot, dot_exec, 0, WAIT_DOTS_MS, WAIT_DOTS_MS, 0, (uint32_t)i * WAIT_DOTS_GAP_MS);
    }

    // Which source answers, the diagnostic of this screen: one source at a time, morphing into the
    // next. All slots share one place, the icon on the left and the name over the status word.
    const struct {
        const char *name;
        wait_icon_t icon;
        uint32_t ok_color;
        wait_src_t state;
    } SRC[] = {
        {"Bluebox", WAIT_ICON_BLUEBOX, C_CTX_BB_DOT, wait_source(s->sources.bluebox.status)},
        {"GitHub", WAIT_ICON_GITHUB, C_CTX_GH_DOT, wait_source(s->sources.github.status)},
        {"Coding agents", WAIT_ICON_ROBOT, C_CTX_AGENT_RING, wait_agents(s)},
    };
    static const char *const STATUS[] = {"ok", "error", "not connected"}; // by wait_src_t
    int n = (int)(sizeof(SRC) / sizeof(SRC[0]));
    int text_w = 0;
    for (int i = 0; i < n; i++) {
        if (SRC[i].state != WAIT_SRC_HIDDEN) {
            const char *status = STATUS[SRC[i].state];
            int w = lv_text_get_width(SRC[i].name, (uint32_t)strlen(SRC[i].name), T_BODY, 0);
            int ws = lv_text_get_width(status, (uint32_t)strlen(status), T_BODY, 0);
            text_w = LV_MAX(text_w, LV_MAX(w, ws));
        }
    }
    int slot_w = WAIT_ICON + WAIT_ICON_GAP + text_w;
    int line_h = lv_font_get_line_height(T_BODY);
    int text_y = (WAIT_ICON - 2 * line_h) / 2;
    lv_obj_t *holder = theme_box(sc.root, (SCREEN_W - slot_w) / 2, WAIT_SRC_Y, slot_w, WAIT_ICON);
    for (int i = 0; i < n; i++) {
        if (SRC[i].state == WAIT_SRC_HIDDEN) {
            continue;
        }
        uint32_t color = SRC[i].state == WAIT_SRC_OK ? SRC[i].ok_color
            : SRC[i].state == WAIT_SRC_ERROR         ? C_RED
                                                     : C_DIM;
        lv_obj_t *slot = theme_box(holder, 0, 0, slot_w, WAIT_ICON);
        lv_obj_t *cell = theme_box(slot, 0, 0, WAIT_ICON, WAIT_ICON);
        lv_obj_t *icon = wait_icon(cell, SRC[i].icon, SRC[i].state == WAIT_SRC_OK, color);
        if (icon) {
            lv_obj_align(icon, LV_ALIGN_CENTER, 0, 0);
        }
        lv_obj_t *name = theme_label(slot, SRC[i].name, T_BODY, C_MUTED);
        lv_obj_set_pos(name, WAIT_ICON + WAIT_ICON_GAP, text_y);
        lv_obj_t *status = theme_label(slot, STATUS[SRC[i].state], T_BODY, color);
        lv_obj_set_pos(status, WAIT_ICON + WAIT_ICON_GAP, text_y + line_h);
    }

    int shown = (int)lv_obj_get_child_count(holder);
    morph_exec(holder, 0); // the first source in front, the others gone, before the first frame
    if (shown > 1) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, holder);
        lv_anim_set_exec_cb(&a, morph_exec);
        lv_anim_set_values(&a, 0, shown * WAIT_SLOT_MS);
        lv_anim_set_duration(&a, (uint32_t)(shown * WAIT_SLOT_MS));
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&a);
    }
    return sc;
}

// ---------------------------------------------------------------- sleep clock

// docs/design SleepClockA: day, HH:MM, date and three counters on black. One LVGL timer every
// SLEEP_STEP_MS moves everything a little: the digits through the colour wheel, day and date in
// lightness, the icons in opacity; once a minute the whole layout shifts a few px against burn-in.
// Every step recolours or fades a few small objects; nothing animates at frame rate.
#define SLEEP_STEP_MS 2500
#define SLEEP_SHIFT_STEPS (60000 / SLEEP_STEP_MS) // one layout shift a minute
#define SLEEP_BOX_Y 104 // the box that shifts: SAFE_W wide, from above the day to below the counters
#define SLEEP_BOX_H 272
// Baselines on the screen, as in the design (day 32 px at y 114, time 112 px (cap 81) at 155, date 28 px at
// 260, counters 32 px at 328, each in its CSS line box).
#define SLEEP_DAY_BASE 140
#define SLEEP_TIME_BASE 236
#define SLEEP_DATE_BASE 288
#define SLEEP_ROW_Y 328
#define SLEEP_ROW_H 40
#define SLEEP_ICON 32
#define SLEEP_ICON_GAP 10 // icon to number
#define SLEEP_CELL_GAP 36 // between the counters
#define SLEEP_SHIMMER_STEPS 20 // day and date: 50 s from dark to light and back
#define SLEEP_BREATH_STEPS 12 // icons: 30 s from 50 % to 100 % and back
#define SLEEP_BREATH_STAGGER 4 // steps between the icons
#define SLEEP_MIN_YEAR 2024 // earlier: SNTP has not set the clock yet

// OKLCH L 0.80 C 0.10, every 10 degrees: one step of the hue per SLEEP_STEP_MS, 90 s around the wheel.
// Constant lightness, so no colour is dimmer than another at the sleep brightness.
static const uint32_t SLEEP_HUE[] = {0xF3A3BB, 0xF6A3AF, 0xF8A4A3, 0xF7A597, 0xF6A88D, 0xF2AB83, 0xEEAE7B,
    0xE7B375, 0xE0B771, 0xD7BB70, 0xCDC072, 0xC1C476, 0xB5C87D, 0xA8CB86, 0x9BCE90, 0x8ED09C, 0x82D2A8,
    0x76D3B4, 0x6DD3C0, 0x67D2CC, 0x64D1D7, 0x66CFE1, 0x6CCDEA, 0x75CAF2, 0x80C7F8, 0x8CC3FC, 0x98BFFE,
    0xA4BBFF, 0xB1B7FD, 0xBCB3FA, 0xC7AFF5, 0xD2ACEE, 0xDBA9E6, 0xE3A6DD, 0xEAA4D2, 0xEFA3C7};
#define SLEEP_HUES ((int)(sizeof(SLEEP_HUE) / sizeof(SLEEP_HUE[0])))

// (1 - cos) / 2 over one period: share of C_SLEEP_SHIMMER_HI, and the icon opacity (128..255).
static const uint8_t SLEEP_SHIMMER[SLEEP_SHIMMER_STEPS] = {
    0, 6, 24, 53, 88, 127, 167, 202, 231, 249, 255, 249, 231, 202, 167, 128, 88, 53, 24, 6};
static const uint8_t SLEEP_BREATH[SLEEP_BREATH_STEPS] = {
    128, 137, 160, 192, 223, 246, 255, 246, 223, 192, 160, 137};

// Eight positions within +-6 px, one a minute: the loop takes 8 minutes.
static const int8_t SLEEP_SHIFT[][2] = {{0, 0}, {4, -3}, {6, 2}, {2, 5}, {-3, 4}, {-6, 0}, {-4, -4}, {1, -6}};
#define SLEEP_SHIFTS ((int)(sizeof(SLEEP_SHIFT) / sizeof(SLEEP_SHIFT[0])))

static const char *const SLEEP_WEEKDAY[] = {
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char *const SLEEP_MONTH[] = {"January", "February", "March", "April", "May", "June", "July",
    "August", "September", "October", "November", "December"};

typedef enum { SLEEP_BLUEBOX, SLEEP_GITHUB, SLEEP_AGENTS, SLEEP_CELLS } sleep_cell_t;

#define SLEEP_SHOWN_NONE -2 // nothing on the clock yet
#define SLEEP_SHOWN_UNKNOWN -1 // "--:--"

// The one sleep screen; ui.c builds it once per sleep and it lives until the cube wakes.
static struct {
    lv_obj_t *root, *box, *day, *time, *date, *row;
    lv_obj_t *icon[SLEEP_CELLS]; // icon holders (breathing); NULL when the cell is hidden
    lv_obj_t *arc[SLEEP_CELLS]; // news arc at the edge under the icon (docs/design SleepNews); NULL = none
    int arc_angle[SLEEP_CELLS]; // its centre at shift 0, degrees clockwise from 3 o'clock
    lv_timer_t *timer;
    uint32_t step;
    int shown; // minute shown (day of year * 1440 + minute of day), or SLEEP_SHOWN_*
    bool counted; // the counters were built once: later news makes its icon hop
} s_sleep;

// News since the owner last looked (docs/design SleepNews, variant A): what the cloud marks new now, minus
// what was already new when the cube was last picked up or touched. Kept across sleeps.
#define SLEEP_NEWS_ARC_DEG 20
#define SLEEP_NEWS_ARC_W 5
#define SLEEP_NEWS_DOT 10
#define SLEEP_HOP_PX 8
#define SLEEP_HOP_MS 200 // up or down; two bounces take 0.8 s
static struct {
    int base[SLEEP_CELLS]; // new items already there when the owner last looked
    int last[SLEEP_CELLS]; // news shown at the last update, for the hop
} s_news;

static void news_counts(const cube_state_t *s, int out[SLEEP_CELLS])
{
    out[SLEEP_BLUEBOX] = (s->investigations.state == CS_SECTION_OK ? s->investigations.fresh : 0) +
        (s->findings.state == CS_SECTION_OK ? s->findings.fresh : 0);
    int g = 0;
    for (int i = 0; i < s->github.pr_count; i++) {
        g += s->github.prs[i].is_new ? 1 : 0;
    }
    for (int i = 0; i < s->github.issue_count; i++) {
        g += s->github.issues[i].is_new ? 1 : 0;
    }
    out[SLEEP_GITHUB] = g;
    out[SLEEP_AGENTS] = s->agents.state == CS_SECTION_OK ? s->agents.waiting : 0;
}

void screen_sleep_mark_seen(const cube_state_t *s)
{
    news_counts(s, s_news.base);
    memset(s_news.last, 0, sizeof(s_news.last));
}

// A label placed so that its baseline sits at `base` (screen y), centred in the box.
static lv_obj_t *sleep_label(const lv_font_t *font, int base, uint32_t color)
{
    lv_obj_t *l = theme_label(s_sleep.box, "", font, color);
    lv_obj_set_width(l, SAFE_W);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(l, 0, base - (lv_font_get_line_height(font) - font->base_line) - SLEEP_BOX_Y);
    return l;
}

// Updates the clock texts when the minute (or whether the time is known) changed.
static void sleep_clock(void)
{
    time_t now = time(NULL);
    struct tm tm;
    // Local time in the cube's zone: ota_start sets TZ from CONFIG_CUBE_UPDATE_TZ for the whole app.
    bool known = localtime_r(&now, &tm) && tm.tm_year + 1900 >= SLEEP_MIN_YEAR;
    int shown = known ? tm.tm_yday * 1440 + tm.tm_hour * 60 + tm.tm_min : SLEEP_SHOWN_UNKNOWN;
    if (shown == s_sleep.shown) {
        return;
    }
    s_sleep.shown = shown;
    if (!known) {
        lv_label_set_text(s_sleep.time, "--:--");
        lv_obj_set_style_text_color(s_sleep.time, C(C_SLEEP_OFF), 0);
        lv_obj_add_flag(s_sleep.day, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_sleep.date, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    char buf[24];
    snprintf(buf, sizeof(buf), "%02d:%02d", tm.tm_hour, tm.tm_min);
    lv_label_set_text(s_sleep.time, buf);
    lv_obj_set_style_text_color(s_sleep.time, C(SLEEP_HUE[s_sleep.step % SLEEP_HUES]), 0);
    lv_label_set_text(s_sleep.day, SLEEP_WEEKDAY[tm.tm_wday % 7]);
    snprintf(buf, sizeof(buf), "%d %s", tm.tm_mday, SLEEP_MONTH[tm.tm_mon % 12]);
    lv_label_set_text(s_sleep.date, buf);
    lv_obj_remove_flag(s_sleep.day, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_sleep.date, LV_OBJ_FLAG_HIDDEN);
}

// The slow colour and opacity drift for the current step. Each call restyles three labels and up to
// three icons; LVGL redraws only their areas.
static void sleep_animate(void)
{
    uint32_t k = s_sleep.step;
    if (s_sleep.shown != SLEEP_SHOWN_UNKNOWN) {
        lv_obj_set_style_text_color(s_sleep.time, C(SLEEP_HUE[k % SLEEP_HUES]), 0);
    }
    // Day and date in opposite phase, so one brightens while the other dims.
    lv_color_t lo = C(C_SLEEP_SHIMMER_LO), hi = C(C_SLEEP_SHIMMER_HI);
    lv_obj_set_style_text_color(s_sleep.day, lv_color_mix(hi, lo, SLEEP_SHIMMER[k % SLEEP_SHIMMER_STEPS]), 0);
    lv_obj_set_style_text_color(s_sleep.date,
        lv_color_mix(hi, lo, SLEEP_SHIMMER[(k + SLEEP_SHIMMER_STEPS / 2) % SLEEP_SHIMMER_STEPS]), 0);
    for (int i = 0; i < SLEEP_CELLS; i++) {
        if (s_sleep.icon[i]) {
            uint32_t b = (k + (uint32_t)i * SLEEP_BREATH_STAGGER) % SLEEP_BREATH_STEPS;
            lv_obj_set_style_opa(s_sleep.icon[i], SLEEP_BREATH[b], 0);
        }
    }
}

// The news arcs cannot move outward with the minute shift, so they slide along the edge: the shift's x
// offset (-6..6 px) becomes as many degrees.
static void sleep_arcs_shift(int dx)
{
    for (int i = 0; i < SLEEP_CELLS; i++) {
        if (s_sleep.arc[i]) {
            int a = s_sleep.arc_angle[i] - dx;
            lv_arc_set_bg_angles(s_sleep.arc[i], (a - SLEEP_NEWS_ARC_DEG / 2 + 360) % 360,
                (a + SLEEP_NEWS_ARC_DEG / 2 + 360) % 360);
        }
    }
}

static void hop_exec(void *var, int32_t v)
{
    lv_obj_set_style_translate_y(var, v, 0);
}

// One hop when news arrives: two SLEEP_HOP_PX bounces, not repeated.
static void sleep_hop(lv_obj_t *o)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_exec_cb(&a, hop_exec);
    lv_anim_set_values(&a, 0, -SLEEP_HOP_PX);
    lv_anim_set_duration(&a, SLEEP_HOP_MS);
    lv_anim_set_reverse_duration(&a, SLEEP_HOP_MS);
    lv_anim_set_repeat_count(&a, 2);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

static void sleep_tick(lv_timer_t *t)
{
    (void)t;
    s_sleep.step++;
    sleep_clock();
    if (s_sleep.step % SLEEP_SHIFT_STEPS == 0) {
        const int8_t *o = SLEEP_SHIFT[(s_sleep.step / SLEEP_SHIFT_STEPS) % SLEEP_SHIFTS];
        lv_obj_set_style_translate_x(s_sleep.box, o[0], 0);
        lv_obj_set_style_translate_y(s_sleep.box, o[1], 0);
        sleep_arcs_shift(o[0]);
    }
    sleep_animate();
}

// One counter: icon and number. `known` false: the source or section is not ok, icon and "-" grey. Without
// news the icon is grey too; with news it takes `accent`, wears a dot, and "+N" follows the number.
static void sleep_cell(
    sleep_cell_t kind, bool known, int n, uint32_t on_color, int news, uint32_t accent, bool hop)
{
    bool lit = known && news > 0;
    lv_obj_t *cell = theme_box(s_sleep.row, 0, 0, LV_SIZE_CONTENT, SLEEP_ROW_H);
    lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(cell, SLEEP_ICON_GAP, 0);

    int w = kind == SLEEP_BLUEBOX ? logo_width_for(SLEEP_ICON) : SLEEP_ICON;
    lv_obj_t *holder = theme_box(cell, 0, 0, w, SLEEP_ICON);
    lv_obj_t *icon = NULL;
    switch (kind) {
    case SLEEP_BLUEBOX: {
        const uint32_t off[4] = {C_SLEEP_OFF, C_SLEEP_OFF, C_SLEEP_OFF, C_SLEEP_OFF};
        icon = logo_create(holder, SLEEP_ICON, lit ? LOGO_SLEEP : off);
        break;
    }
    case SLEEP_GITHUB:
        icon = icon_github(holder, SLEEP_ICON, lit ? accent : C_SLEEP_OFF);
        break;
    default:
        icon = icon_robot(holder, SLEEP_ICON, lit ? accent : C_SLEEP_OFF, C_SLEEP_BG);
        break;
    }
    if (icon) {
        lv_obj_center(icon);
    }
    s_sleep.icon[kind] = holder;
    if (lit) {
        lv_obj_t *dot = theme_box(holder, w - SLEEP_NEWS_DOT, 0, SLEEP_NEWS_DOT, SLEEP_NEWS_DOT);
        lv_obj_set_style_radius(dot, SLEEP_NEWS_DOT / 2, 0);
        lv_obj_set_style_bg_color(dot, C(accent), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        if (hop) {
            sleep_hop(holder);
        }
    }

    char buf[12] = "-";
    if (known) {
        snprintf(buf, sizeof(buf), "%d", n);
    }
    uint32_t color = !known ? C_SLEEP_OFF : n > 0 ? on_color : C_SLEEP_ZERO;
    theme_label(cell, buf, F_32, color);
    if (lit) {
        snprintf(buf, sizeof(buf), "+%d", news);
        theme_label(cell, buf, F_24, accent);
    }
}

// A 20 degree arc at the bottom edge, under the icon of a counter with news, readable across the room.
static void sleep_news_arc(sleep_cell_t kind, uint32_t accent)
{
    lv_area_t a;
    lv_obj_get_coords(s_sleep.icon[kind], &a);
    // Without the minute shift of the box: sleep_arcs_shift adds it as an angle.
    int shift = (int)lv_obj_get_style_translate_x(s_sleep.box, LV_PART_MAIN);
    float dx = (float)((a.x1 + a.x2) / 2 - shift - SCREEN_W / 2);
    float r = (float)(SCREEN_W - SLEEP_NEWS_ARC_W) / 2.0f;
    dx = dx > r ? r : dx < -r ? -r : dx;
    // LVGL angles run clockwise from 3 o'clock; the bottom is 90, to its right is less.
    s_sleep.arc_angle[kind] = 90 - (int)lroundf(asinf(dx / r) * 180.0f / (float)M_PI);
    lv_obj_t *arc = lv_arc_create(s_sleep.root);
    lv_obj_remove_style_all(arc);
    lv_obj_set_size(arc, SCREEN_W, SCREEN_H);
    lv_obj_set_pos(arc, 0, 0);
    lv_arc_set_range(arc, 0, 1);
    lv_arc_set_value(arc, 1);
    lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, SLEEP_NEWS_ARC_W, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, C(accent), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(arc, LV_OPA_80, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    s_sleep.arc[kind] = arc;
}

// Rebuilds the counter row from the twin. A row of flex cells, so a hidden cell recentres the others.
static void sleep_counters(const cube_state_t *s)
{
    lv_obj_clean(s_sleep.row);
    for (int i = 0; i < SLEEP_CELLS; i++) {
        s_sleep.icon[i] = NULL;
        if (s_sleep.arc[i]) {
            lv_obj_delete(s_sleep.arc[i]);
            s_sleep.arc[i] = NULL;
        }
    }
    int cur[SLEEP_CELLS], news[SLEEP_CELLS];
    bool hop[SLEEP_CELLS];
    news_counts(s, cur);
    for (int i = 0; i < SLEEP_CELLS; i++) {
        if (cur[i] < s_news.base[i]) {
            s_news.base[i] = cur[i]; // the cloud cleared them (seen elsewhere, or the away period moved)
        }
        news[i] = cur[i] - s_news.base[i];
        hop[i] = s_sleep.counted && news[i] > s_news.last[i];
        s_news.last[i] = news[i];
    }
    const uint32_t accent[SLEEP_CELLS] = {
        C_BLUE, C_TEXT, s->agents.waiting > 0 ? C_SLEEP_WAITING : C_SLEEP_ROBOT};
    sleep_cell(SLEEP_BLUEBOX,
        s->investigations.state == CS_SECTION_OK && s->sources.bluebox.status == CS_SOURCE_OK,
        s->investigations.total, C_SLEEP_VALUE, news[SLEEP_BLUEBOX], accent[SLEEP_BLUEBOX],
        hop[SLEEP_BLUEBOX]);
    // Open PRs from the history block; the PR list when the twin has no history.
    sleep_cell(SLEEP_GITHUB, s->sources.github.status == CS_SOURCE_OK,
        s->history.count > 0 ? s->history.prs_open : s->github.pr_count, C_SLEEP_VALUE, news[SLEEP_GITHUB],
        accent[SLEEP_GITHUB], hop[SLEEP_GITHUB]);
    // No agent source at all: no cell. Sessions waiting for the owner show in amber.
    if (s->agents.state != CS_SECTION_MISSING) {
        sleep_cell(SLEEP_AGENTS, s->agents.state == CS_SECTION_OK, s->agents.waiting, C_SLEEP_WAITING,
            news[SLEEP_AGENTS], accent[SLEEP_AGENTS], hop[SLEEP_AGENTS]);
    }
    // The arcs need the icons' places, so after the row's layout; then they take the current shift.
    lv_obj_update_layout(s_sleep.row);
    for (int i = 0; i < SLEEP_CELLS; i++) {
        if (s_sleep.icon[i] && news[i] > 0) {
            sleep_news_arc((sleep_cell_t)i, accent[i]);
        }
    }
    sleep_arcs_shift(SLEEP_SHIFT[(s_sleep.step / SLEEP_SHIFT_STEPS) % SLEEP_SHIFTS][0]);
    s_sleep.counted = true;
    sleep_animate(); // the new icons take the current breathing step at once
}

static void sleep_deleted(lv_event_t *e)
{
    if (lv_event_get_target(e) != s_sleep.root) {
        return; // an older sleep screen leaving after a new one was built
    }
    if (s_sleep.timer) {
        lv_timer_delete(s_sleep.timer);
    }
    memset(&s_sleep, 0, sizeof(s_sleep));
}

screen_t screen_sleep(lv_obj_t *parent, const cube_state_t *s)
{
    screen_t sc = base(parent);
    lv_obj_set_style_bg_color(sc.root, C(C_SLEEP_BG), 0);
    if (s_sleep.timer) {
        lv_timer_delete(s_sleep.timer); // an earlier sleep screen still on its way out
    }
    memset(&s_sleep, 0, sizeof(s_sleep));
    s_sleep.root = sc.root;
    lv_obj_add_event_cb(sc.root, sleep_deleted, LV_EVENT_DELETE, NULL);
    s_sleep.shown = SLEEP_SHOWN_NONE;
    // Everything sits in one box that the minute shift moves; the box is just big enough, so a shift
    // redraws the content, not the whole screen.
    s_sleep.box = theme_box(sc.root, SAFE_X, SLEEP_BOX_Y, SAFE_W, SLEEP_BOX_H);
    s_sleep.day = sleep_label(F_32, SLEEP_DAY_BASE, C_SLEEP_SHIMMER_HI);
    s_sleep.time = sleep_label(F_CLOCK, SLEEP_TIME_BASE, SLEEP_HUE[0]);
    lv_obj_set_style_text_letter_space(s_sleep.time, 1, 0);
    s_sleep.date = sleep_label(F_28, SLEEP_DATE_BASE, C_SLEEP_SHIMMER_LO);
    s_sleep.row = theme_box(s_sleep.box, 0, SLEEP_ROW_Y - SLEEP_BOX_Y, SAFE_W, SLEEP_ROW_H);
    lv_obj_set_flex_flow(s_sleep.row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_sleep.row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_sleep.row, SLEEP_CELL_GAP, 0);
    sleep_clock();
    sleep_counters(s); // also applies the first animation step
    s_sleep.timer = lv_timer_create(sleep_tick, SLEEP_STEP_MS, NULL);
    return sc;
}

void screen_sleep_set_state(const cube_state_t *s)
{
    if (s_sleep.row) {
        sleep_counters(s);
    }
}

// ---------------------------------------------------------------- rotation

// A section the source failed to deliver stays as its error screen ("No answer yet, retrying");
// one the contract or the tier does not provide leaves the rotation.
static bool section_shown(cs_section_state_t state, cs_reason_t reason)
{
    return state == CS_SECTION_OK || (state == CS_SECTION_UNAVAILABLE && reason == CS_REASON_SOURCE_ERROR);
}

bool screen_has_data_investigations(const cube_state_t *s)
{
    return section_shown(s->investigations.state, s->investigations.reason);
}

bool screen_has_data_findings(const cube_state_t *s)
{
    return section_shown(s->findings.state, s->findings.reason);
}

// Environment is Dynatrace's screen: hidden when Dynatrace is not connected (Findings then leads Bluebox);
// connected but failing, it stays with "-" and the reason.
bool screen_has_data_environment(const cube_state_t *s)
{
    return dynatrace_connected(s);
}

// GitHub screens: shown once GitHub has answered at least once (an outage then shows the error).
static bool github_seen(const cube_state_t *s)
{
    return s->sources.github.ok || s->sources.github.last_ok_at != 0;
}

bool screen_has_data_prs(const cube_state_t *s)
{
    return github_seen(s) || s->github.pr_count > 0;
}

bool screen_has_data_issues(const cube_state_t *s)
{
    return github_seen(s) || s->github.issue_count > 0;
}

// Hidden when no agent source is connected (section missing), when it is unavailable, and when there was
// no session in the last 24 h (ADR 0007).
bool screen_has_data_agents(const cube_state_t *s)
{
    return s->agents.state == CS_SECTION_OK && s->agents.total > 0 && s->agents.count > 0;
}
