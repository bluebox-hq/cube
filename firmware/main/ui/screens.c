#include "ui/screens.h"

#include <stdio.h>
#include <string.h>

#include "ui/logo.h"
#include "ui/theme.h"
#include "ui/widgets.h"

#define BB_DOTS 6
#define GH_DOTS 2

static screen_t base(lv_obj_t *parent)
{
    screen_t s = {0};
    s.root = theme_screen(parent);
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
    if (!strcmp(status, "changes_requested") || !strcmp(status, "failed") || !strcmp(status, "escalated")) {
        *color = C_RED;
        return LV_SYMBOL_CLOSE;
    }
    if (!strcmp(status, "draft")) {
        *color = C_DIM;
        return LV_SYMBOL_EDIT;
    }
    if (!strcmp(status, "review")) {
        *color = C_AMBER;
        return LV_SYMBOL_EYE_OPEN;
    }
    *color = C_MUTED;
    return LV_SYMBOL_MINUS;
}

static void unavailable(lv_obj_t *root, cs_reason_t reason, const char *what)
{
    lv_obj_t *ic = theme_center(root, LV_SYMBOL_WARNING, F_40, C_DIM, 150);
    (void)ic;
    theme_center(root, "Not available yet", F_20, C_MUTED, 206);
    const char *why;
    switch (reason) {
    case CS_REASON_DYNATRACE_NOT_CONNECTED:
        why = "Connect your Dynatrace environment\nto see this.";
        break;
    case CS_REASON_SOURCE_ERROR:
        why = "The source did not answer.\nLast good state is kept.";
        break;
    default:
        why = what;
    }
    theme_paragraph(root, why, F_14, C_DIM, 240, 300);
}

// ---------------------------------------------------------------- phase screens

static void boot_scale(void *var, int32_t v)
{
    lv_obj_set_style_transform_scale(var, v, 0);
}

screen_t screen_boot(lv_obj_t *parent)
{
    screen_t s = base(parent);
    lv_obj_t *logo = logo_create(s.root, 150, NULL);
    if (logo) {
        lv_obj_align(logo, LV_ALIGN_CENTER, 0, -42);
        lv_obj_set_style_transform_pivot_x(logo, logo_width_for(150) / 2, 0);
        lv_obj_set_style_transform_pivot_y(logo, 75, 0);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, logo);
        lv_anim_set_exec_cb(&a, boot_scale);
        lv_anim_set_values(&a, 160, LV_SCALE_NONE);
        lv_anim_set_duration(&a, 900);
        lv_anim_set_path_cb(&a, lv_anim_path_overshoot);
        lv_anim_start(&a);
        widget_fade_in(logo, 700, 0);
    }
    lv_obj_t *word = theme_center(s.root, "bluebox", F_32, C_TEXT, 300);
    widget_fade_in(word, 600, 700);
    lv_obj_t *tag = theme_center(s.root, "Your observability Agent.", F_16, C_MUTED, 342);
    widget_fade_in(tag, 600, 1100);
    lv_obj_t *ring = widget_spinner(s.root, SCREEN_W - 12, C_BLUE);
    lv_obj_center(ring);
    lv_obj_set_style_arc_opa(ring, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_width(ring, 4, LV_PART_INDICATOR);
    s.status = theme_center(s.root, "", F_14, C_DIM, 392);
    return s;
}

screen_t screen_setup_wifi(lv_obj_t *parent, const char *ap_ssid, lv_event_cb_t on_demo)
{
    screen_t s = base(parent);
    lv_obj_t *lg = logo_create(s.root, 22, NULL);
    if (lg) {
        lv_obj_set_pos(lg, 143, 50);
    }
    lv_obj_t *h = theme_label(s.root, "STEP 1 / 3  -  WI-FI", F_14, C_TEXT);
    lv_obj_set_style_text_letter_space(h, 2, 0);
    lv_obj_set_pos(h, 172, 54);

    lv_obj_t *qr = lv_qrcode_create(s.root);
    lv_qrcode_set_size(qr, 168);
    lv_qrcode_set_dark_color(qr, C(C_BG));
    lv_qrcode_set_light_color(qr, C(C_TEXT));
    char payload[96];
    snprintf(payload, sizeof(payload), "WIFI:T:nopass;S:%s;;", ap_ssid);
    lv_qrcode_update(qr, payload, (uint32_t)strlen(payload));
    lv_obj_set_style_border_color(qr, C(C_TEXT), 0);
    lv_obj_set_style_border_width(qr, 10, 0);
    lv_obj_set_style_radius(qr, 10, 0);
    lv_obj_align(qr, LV_ALIGN_TOP_MID, 0, 88);

    theme_center(s.root, "Scan with your phone camera", F_18, C_TEXT, 278);
    char line[160];
    snprintf(line, sizeof(line), "joins %s and opens the setup page:\npick your Wi-Fi, type its password",
        ap_ssid);
    theme_paragraph(s.root, line, F_14, C_MUTED, 306, 320);
    lv_obj_t *demo =
        theme_button(s.root, LV_SYMBOL_PLAY "  Try demo", C_SURFACE, C_TEXT, (SCREEN_W - 200) / 2, 352, 200);
    lv_obj_set_style_border_color(demo, C(C_LINE2), 0);
    lv_obj_set_style_border_width(demo, 1, 0);
    if (on_demo) {
        lv_obj_add_event_cb(demo, on_demo, LV_EVENT_CLICKED, NULL);
    }
    return s;
}

screen_t screen_connecting(lv_obj_t *parent, const char *status)
{
    screen_t s = base(parent);
    lv_obj_t *lg = logo_create(s.root, 96, NULL);
    if (lg) {
        lv_obj_align(lg, LV_ALIGN_CENTER, 0, -70);
    }
    lv_obj_t *sp = widget_spinner(s.root, 36, C_BLUE);
    lv_obj_align(sp, LV_ALIGN_CENTER, 0, 60);
    s.status = theme_center(s.root, status, F_16, C_MUTED, 312);
    return s;
}

// Same alphabet as scripts/deploy.sh: no i, l, o, 0, 1.
static const char *const CODE_KEYS[] = {"A", "B", "C", "D", "E", "F", "\n", "G", "H", "J", "K", "M", "N",
    "\n", "P", "Q", "R", "S", "T", "U", "\n", "V", "W", "X", "Y", "Z", "2", "\n", "3", "4", "5", "6", "7",
    "8", "\n", "9", LV_SYMBOL_BACKSPACE, "OK", ""};

screen_t screen_cloud_code(lv_obj_t *parent, const char *typed, const char *note, lv_event_cb_t on_key)
{
    screen_t s = base(parent);
    lv_obj_t *h = theme_label(s.root, "YOUR CLOUD CODE", F_14, C_TEXT);
    lv_obj_set_style_text_letter_space(h, 2, 0);
    lv_obj_align(h, LV_ALIGN_TOP_MID, 0, 44);

    size_t n = typed ? strlen(typed) : 0;
    for (int i = 0; i < 3; i++) {
        lv_obj_t *box = lv_obj_create(s.root);
        lv_obj_remove_style_all(box);
        lv_obj_set_size(box, 52, 60);
        lv_obj_set_pos(box, SCREEN_W / 2 - 88 + i * 62, 68);
        lv_obj_set_style_radius(box, 10, 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(box, C(C_SURFACE), 0);
        lv_obj_set_style_border_width(box, 2, 0);
        lv_obj_set_style_border_color(box, C((size_t)i == n ? C_BLUE : C_LINE2), 0);
        lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        char c[2] = {(size_t)i < n ? typed[i] : '\0', '\0'};
        s.slots[i] = theme_label(box, c, F_32, C_TEXT);
        lv_obj_center(s.slots[i]);
    }
    s.status = theme_center(s.root, note && note[0] ? note : "from the cloud deployment", F_12, C_MUTED, 134);
    lv_obj_set_width(s.status, 300);
    lv_obj_set_x(s.status, (SCREEN_W - 300) / 2);

    lv_obj_t *kb = lv_buttonmatrix_create(s.root);
    lv_buttonmatrix_set_map(kb, CODE_KEYS);
    lv_buttonmatrix_set_button_width(kb, 32, 2); // last row: 9, backspace, wide OK
    lv_obj_set_size(kb, 300, 252);
    lv_obj_set_pos(kb, (SCREEN_W - 300) / 2, 156);
    lv_obj_set_style_bg_opa(kb, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(kb, 0, 0);
    lv_obj_set_style_pad_all(kb, 0, 0);
    lv_obj_set_style_pad_gap(kb, 6, 0);
    lv_obj_set_style_bg_color(kb, C(C_SURFACE), LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(kb, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, C(C_BLUE_BTN), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_radius(kb, 10, LV_PART_ITEMS);
    lv_obj_set_style_border_width(kb, 1, LV_PART_ITEMS);
    lv_obj_set_style_border_color(kb, C(C_LINE2), LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(kb, 0, LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, C(C_TEXT), LV_PART_ITEMS);
    lv_obj_set_style_text_font(kb, F_20, LV_PART_ITEMS);
    if (on_key) {
        lv_obj_add_event_cb(kb, on_key, LV_EVENT_VALUE_CHANGED, NULL);
    }
    return s;
}

screen_t screen_pairing(lv_obj_t *parent, const char *url, const char *code, int seconds_left)
{
    screen_t s = base(parent);
    lv_obj_t *lg = logo_create(s.root, 22, NULL);
    if (lg) {
        lv_obj_set_pos(lg, 130, 50);
    }
    lv_obj_t *h = theme_label(s.root, "STEP 2 / 3  -  PAIRING", F_14, C_TEXT);
    lv_obj_set_style_text_letter_space(h, 2, 0);
    lv_obj_set_pos(h, 159, 54);

    if (url && url[0]) {
        lv_obj_t *qr = lv_qrcode_create(s.root);
        lv_qrcode_set_size(qr, 160);
        lv_qrcode_set_dark_color(qr, C(C_BG));
        lv_qrcode_set_light_color(qr, C(C_TEXT));
        char payload[320];
        snprintf(
            payload, sizeof(payload), "%s%scode=%s", url, strchr(url, '?') ? "&" : "?", code ? code : "");
        lv_qrcode_update(qr, payload, (uint32_t)strlen(payload));
        lv_obj_set_style_border_color(qr, C(C_TEXT), 0);
        lv_obj_set_style_border_width(qr, 10, 0);
        lv_obj_set_style_radius(qr, 10, 0);
        lv_obj_align(qr, LV_ALIGN_TOP_MID, 0, 88);
    } else {
        lv_obj_t *sp = widget_spinner(s.root, 48, C_BLUE);
        lv_obj_align(sp, LV_ALIGN_TOP_MID, 0, 150);
    }

    s.code = theme_center(s.root, code && code[0] ? code : "waiting for a code...", F_28, C_TEXT, 268);
    lv_obj_set_style_text_letter_space(s.code, 3, 0);
    char line[200];
    const char *host =
        url && url[0] ? (strstr(url, "://") ? strstr(url, "://") + 3 : url) : "the pairing page";
    snprintf(line, sizeof(line), "%s - sign in\nGitHub App - Bluebox token - workspace", host);
    theme_paragraph(s.root, line, F_14, C_MUTED, 310, 320);
    if (seconds_left > 0) {
        snprintf(line, sizeof(line), "code valid %d:%02d", seconds_left / 60, seconds_left % 60);
    } else {
        strlcpy(line, "ask the cube for a new code by restarting it", sizeof(line));
    }
    s.footer = theme_footer(s.root, line, 52, C_MUTED);
    return s;
}

static void ok_row(lv_obj_t *parent, int y, bool ok, const char *title, const char *sub)
{
    lv_obj_t *ic = theme_label(parent, ok ? LV_SYMBOL_OK : LV_SYMBOL_MINUS, F_18, ok ? C_GREEN : C_DIM);
    lv_obj_set_pos(ic, 103, y + 8);
    lv_obj_t *t = theme_label(parent, title, F_16, ok ? C_TEXT : C_MUTED);
    lv_obj_set_pos(t, 139, y);
    lv_obj_t *s = theme_label(parent, sub, F_12, ok ? C_MUTED : C_DIM);
    lv_obj_set_pos(s, 139, y + 21);
}

screen_t screen_paired(
    lv_obj_t *parent, const cube_state_t *state, const char *wifi_ssid, const char *device_id)
{
    screen_t s = base(parent);
    theme_center(s.root, "This cube is yours", F_28, C_TEXT, 72);
    theme_center(s.root, "paired with your Azure stack", F_14, C_MUTED, 110);
    char sub[96];
    ok_row(s.root, 150, true, "Wi-Fi", wifi_ssid);
    snprintf(sub, sizeof(sub), "%s - connected", device_id);
    ok_row(s.root, 194, true, "Azure IoT Hub", sub);
    bool gh = state && state->sources.github.ok;
    ok_row(s.root, 238, gh, "GitHub", gh ? "App connected" : "waiting for the first sync");
    bool bb = state && state->sources.bluebox.ok;
    if (bb && state->sources.workspace[0]) {
        snprintf(sub, sizeof(sub), "workspace %s", state->sources.workspace);
    } else {
        strlcpy(sub, "waiting for the first sync", sizeof(sub));
    }
    ok_row(s.root, 282, bb, "Bluebox", sub);
    bool dt = state && state->sources.dynatrace_present && state->sources.dynatrace.ok;
    ok_row(s.root, 326, dt, "Dynatrace", dt ? "connected" : "not connected - optional");
    s.status = theme_footer(s.root, "first sync...", 50, C_MUTED);
    return s;
}

// ---------------------------------------------------------------- Bluebox context

screen_t screen_pickup(lv_obj_t *parent, const cube_state_t *s, time_t now, int dots_on)
{
    screen_t sc = base(parent);
    int autonomy = (int)(s->pickup.autonomy * 1000.f + 0.5f);
    lv_obj_t *ring = widget_ring(sc.root, 428, 14, C_BLUE, C_LINE, autonomy);
    widget_pulse(ring, 2400);
    if (s->pickup.total > 0 && s->pickup.reverted > 0) {
        int esc = s->pickup.reverted * 1000 / s->pickup.total;
        widget_ring(sc.root, 388, 5, C_RED, 0, esc > 1000 ? 1000 : esc);
    }

    lv_obj_t *lg = logo_create(sc.root, 24, NULL);
    int ws_w = 0;
    if (s->sources.workspace[0]) {
        lv_obj_t *ws = theme_label(sc.root, s->sources.workspace, F_16, C_TEXT);
        lv_obj_update_layout(ws);
        ws_w = lv_obj_get_width(ws);
        lv_obj_set_pos(ws, (SCREEN_W - ws_w + 30) / 2, 62);
    }
    if (lg) {
        lv_obj_set_pos(lg, (SCREEN_W - ws_w - 30) / 2, 58);
    }

    char buf[96];
    snprintf(buf, sizeof(buf), "%d", autonomy / 10);
    lv_obj_t *pct = theme_label(sc.root, buf, F_48, C_TEXT);
    lv_obj_update_layout(pct);
    int pw = lv_obj_get_width(pct);
    lv_obj_set_pos(pct, (SCREEN_W - pw - 28) / 2, 116);
    lv_obj_t *sign = theme_label(sc.root, "%", F_28, C_MUTED);
    lv_obj_set_pos(sign, (SCREEN_W - pw - 28) / 2 + pw + 4, 134);
    theme_center(sc.root, "PRs with no human - 30 days", F_16, C_MUTED, 186);
    if (s->pickup.reverted > 0) {
        snprintf(
            buf, sizeof(buf), "%d / %d - %d reverted", s->pickup.merged, s->pickup.total, s->pickup.reverted);
    } else {
        snprintf(buf, sizeof(buf), "%d / %d", s->pickup.merged, s->pickup.total);
    }
    theme_center(sc.root, buf, F_16, C_TEXT2, 212);

    lv_obj_t *card = widget_card(sc.root, 83, 290, 300, 74);
    lv_obj_set_style_border_width(card, 0, 0);
    char away[24] = "";
    age(s->pickup.away_since, now, away, sizeof(away));
    snprintf(buf, sizeof(buf), away[0] ? "WHILE YOU WERE AWAY - %s" : "WHILE YOU WERE AWAY", away);
    lv_obj_t *h = theme_label(card, buf, F_12, C_MUTED);
    lv_obj_set_style_text_letter_space(h, 1, 0);
    lv_obj_set_pos(h, 14, 10);
    snprintf(buf, sizeof(buf), "%d findings", s->pickup.away_findings);
    lv_obj_t *a = theme_label(card, buf, F_16, C_TEXT);
    lv_obj_set_pos(a, 14, 36);
    snprintf(buf, sizeof(buf), "%d reports", s->pickup.away_reports);
    lv_obj_t *b = theme_label(card, buf, F_16, C_BLUE_TEXT);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 36);
    snprintf(buf, sizeof(buf), "%d PR%s", s->pickup.away_prs, s->pickup.away_prs == 1 ? "" : "s");
    lv_obj_t *c = theme_label(card, buf, F_16, C_AMBER);
    lv_obj_align(c, LV_ALIGN_TOP_RIGHT, -14, 36);

    theme_dots(sc.root, BB_DOTS, dots_on);
    return sc;
}

static void header_with_count(
    lv_obj_t *root, const char *title, int total, int fresh, const char *total_suffix)
{
    char buf[64];
    lv_obj_t *h = theme_label(root, title, F_14, C_MUTED);
    lv_obj_set_style_text_letter_space(h, 2, 0);
    lv_obj_t *cnt = NULL, *nw = NULL;
    int w = 0;
    lv_obj_update_layout(h);
    w = lv_obj_get_width(h);
    if (total > 0) {
        snprintf(buf, sizeof(buf), total_suffix ? "%d %s" : "%d", total, total_suffix);
        cnt = theme_chip(root, buf, C_TEXT, C_SURFACE2);
        lv_obj_update_layout(cnt);
        w += 8 + lv_obj_get_width(cnt);
    }
    if (fresh > 0) {
        snprintf(buf, sizeof(buf), "%d new", fresh);
        nw = theme_chip(root, buf, C_BLUE_TEXT, C_BLUE_FILL);
        lv_obj_update_layout(nw);
        w += 8 + lv_obj_get_width(nw);
    }
    int x = (SCREEN_W - w) / 2;
    lv_obj_set_pos(h, x, 50);
    x += lv_obj_get_width(h) + 8;
    if (cnt) {
        lv_obj_set_pos(cnt, x, 46);
        x += lv_obj_get_width(cnt) + 8;
    }
    if (nw) {
        lv_obj_set_pos(nw, x, 46);
    }
}

screen_t screen_investigations(lv_obj_t *parent, const cube_state_t *s, time_t now, lv_event_cb_t on_row)
{
    screen_t sc = base(parent);
    const typeof(s->investigations) *inv = &s->investigations;
    header_with_count(
        sc.root, "INVESTIGATIONS", inv->state == CS_SECTION_OK ? inv->total : 0, inv->fresh, "total");
    if (inv->state != CS_SECTION_OK) {
        unavailable(sc.root, inv->reason, "Bluebox did not return investigations.");
    } else if (inv->count == 0) {
        theme_center(sc.root, "Quiet day - nothing under investigation", F_16, C_MUTED, 220);
    } else {
        lv_obj_t *list = widget_list(sc.root, 104);
        int rows = widget_list_rows(104);
        for (int i = 0; i < inv->count && i < rows; i++) {
            const cs_investigation_t *it = &inv->items[i];
            char sub[96], ag[16];
            age(it->updated_at, now, ag, sizeof(ag));
            snprintf(sub, sizeof(sub), "%s%s%s", it->entity, ag[0] ? " - " : "", ag);
            widget_row_t r = {.title = it->title, .sub = sub, .is_new = it->is_new};
            r.icon = status_icon(it->status, &r.icon_color, &r.spin);
            if (!strcmp(it->status, "investigating")) {
                r.chip = "Investigating";
                r.chip_fg = C_BLUE_TEXT;
                r.chip_bg = C_BLUE_FILL;
            } else if (!strcmp(it->status, "resolved")) {
                r.chip = "Resolved";
                r.chip_fg = C_GREEN_TEXT;
                r.chip_bg = C_GREEN_FILL;
            } else if (!strcmp(it->status, "escalated")) {
                r.chip = "Escalated";
                r.chip_fg = C_RED;
                r.chip_bg = C_RED_FILL;
            }
            widget_row(list, &r, on_row, (void *)(intptr_t)i);
        }
        theme_footer(sc.root, "tap > report", 58, C_MUTED);
    }
    theme_dots(sc.root, BB_DOTS, 1);
    return sc;
}

screen_t screen_routines(lv_obj_t *parent, const cube_state_t *s)
{
    screen_t sc = base(parent);
    theme_header(sc.root, "ROUTINES", 50, C_MUTED);
    if (s->routines.state != CS_SECTION_OK) {
        unavailable(sc.root, s->routines.reason,
            "Bluebox doesn't expose routines yet.\nEverything else keeps working.");
        theme_footer(sc.root, "tracked as issue L1", 58, C_DIM);
    } else {
        theme_center(sc.root, "Routines arrive with the next contract", F_16, C_MUTED, 220);
    }
    theme_dots(sc.root, BB_DOTS, 2);
    return sc;
}

screen_t screen_findings(lv_obj_t *parent, const cube_state_t *s, time_t now)
{
    screen_t sc = base(parent);
    const typeof(s->findings) *f = &s->findings;
    header_with_count(sc.root, "FINDINGS", f->state == CS_SECTION_OK ? f->total : 0, f->fresh, NULL);
    if (f->state != CS_SECTION_OK) {
        unavailable(sc.root, f->reason, "Findings need Dynatrace problems\nor investigation severities.");
        theme_dots(sc.root, BB_DOTS, 3);
        return sc;
    }
    int y = 84;
    if (f->has_featured) {
        lv_obj_t *card = widget_card(sc.root, 68, y, 330, 150);
        lv_obj_t *h = theme_label(card, "FINDING", F_12, C_MUTED);
        lv_obj_set_style_text_letter_space(h, 1, 0);
        lv_obj_set_pos(h, 14, 12);
        const char *sev = cube_state_severity_label(f->featured.severity);
        if (sev[0]) {
            lv_obj_t *chip = theme_chip(card, sev, C_AMBER, C_AMBER_FILL);
            lv_obj_align(chip, LV_ALIGN_TOP_RIGHT, -12, 8);
        }
        lv_obj_t *t = theme_label(card, f->featured.title, F_16, C_TEXT);
        lv_obj_set_width(t, 300);
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_pos(t, 14, 38);
        lv_obj_set_height(t, 66);
        lv_obj_t *cat = theme_label(
            card, f->featured.category[0] ? f->featured.category : f->featured.entity, F_12, C_MUTED);
        lv_obj_set_pos(cat, 14, 118);
        char ag[16];
        age(f->featured.started_at, now, ag, sizeof(ag));
        if (ag[0]) {
            char txt[24];
            snprintf(txt, sizeof(txt), "%s ago", ag);
            lv_obj_t *a = theme_label(card, txt, F_12, C_MUTED);
            lv_obj_align(a, LV_ALIGN_BOTTOM_RIGHT, -14, -12);
        }
        y = 246;
    } else if (f->count == 0) {
        theme_center(sc.root, "No open findings", F_16, C_MUTED, 220);
    }
    lv_obj_t *list = widget_list(sc.root, y);
    int rows = f->has_featured ? 2 : 4;
    for (int i = 0; i < f->count && i < rows; i++) {
        const cs_finding_t *it = &f->items[i];
        char sub[96], ag[16];
        age(it->started_at, now, ag, sizeof(ag));
        snprintf(sub, sizeof(sub), "%s%s%s", it->entity, ag[0] ? " - " : "", ag);
        widget_row_t r = {.title = it->title, .sub = sub};
        if (!strcmp(it->status, "resolved")) {
            r.icon = LV_SYMBOL_OK;
            r.icon_color = C_GREEN;
            r.chip = "Resolved";
            r.chip_fg = C_GREEN_TEXT;
            r.chip_bg = C_GREEN_FILL;
        } else {
            r.icon = LV_SYMBOL_WARNING;
            r.icon_color = it->severity == CS_SEV_HIGH ? C_RED : C_AMBER;
            r.chip = cube_state_severity_label(it->severity);
            r.chip_fg = C_AMBER;
            r.chip_bg = C_AMBER_FILL;
            if (!r.chip[0]) {
                r.chip = NULL;
            }
        }
        widget_row(list, &r, NULL, NULL);
    }
    theme_footer(sc.root, f->auto_investigations ? "auto investigations: on" : "auto investigations: off", 58,
        f->auto_investigations ? C_GREEN : C_MUTED);
    theme_dots(sc.root, BB_DOTS, 3);
    return sc;
}

static void kv(lv_obj_t *root, int y, const char *k, const char *v, uint32_t color)
{
    lv_obj_t *a = theme_label(root, k, F_14, C_MUTED);
    lv_obj_set_pos(a, 98, y);
    lv_obj_t *b = theme_label(root, v, F_14, color);
    lv_obj_update_layout(b);
    lv_obj_set_pos(b, 368 - lv_obj_get_width(b), y);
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

screen_t screen_environment(lv_obj_t *parent, const cube_state_t *s, time_t now)
{
    screen_t sc = base(parent);
    const typeof(s->environment) *e = &s->environment;
    char buf[96], k[16];
    bool att_ok = e->attention_services.state == CS_SECTION_OK;
    lv_obj_t *h = theme_label(sc.root, "ENVIRONMENT", F_14, C_MUTED);
    lv_obj_set_style_text_letter_space(h, 2, 0);
    lv_obj_update_layout(h);
    int w = lv_obj_get_width(h);
    lv_obj_t *chip = NULL;
    if (att_ok && e->attention_services.n > 0) {
        snprintf(buf, sizeof(buf), "%d need attention", e->attention_services.n);
        chip = theme_chip(sc.root, buf, C_AMBER, C_AMBER_FILL);
        lv_obj_update_layout(chip);
        w += 8 + lv_obj_get_width(chip);
    }
    lv_obj_set_pos(h, (SCREEN_W - w) / 2, 50);
    if (chip) {
        lv_obj_set_pos(chip, (SCREEN_W - w) / 2 + lv_obj_get_width(h) + 8, 46);
    }

    if (e->traffic.state == CS_SECTION_OK) {
        fmt_k(e->traffic.requests_per_min, k, sizeof(k));
        lv_obj_t *big = theme_label(sc.root, k, F_40, C_TEXT);
        lv_obj_update_layout(big);
        int bw = lv_obj_get_width(big);
        lv_obj_set_pos(big, (SCREEN_W - bw - 70) / 2, 78);
        lv_obj_t *unit = theme_label(sc.root, "req/min", F_16, C_MUTED);
        lv_obj_set_pos(unit, (SCREEN_W - bw - 70) / 2 + bw + 6, 98);
    } else {
        theme_center(sc.root, "traffic needs Dynatrace", F_16, C_DIM, 92);
    }

    if (att_ok) {
        if (e->attention_entities.state == CS_SECTION_OK) {
            snprintf(buf, sizeof(buf), "%d of %d need attention", e->attention_entities.n,
                e->attention_entities.of);
            kv(sc.root, 150, "Entities", buf, e->attention_entities.n ? C_AMBER : C_TEXT);
        }
        snprintf(buf, sizeof(buf), "%d of %d", e->attention_services.n, e->attention_services.of);
        kv(sc.root, 176, "Services", buf, e->attention_services.n ? C_AMBER : C_TEXT);
        if (e->kubernetes >= 0) {
            snprintf(buf, sizeof(buf), "%d", e->kubernetes);
            kv(sc.root, 202, "Kubernetes", buf, C_TEXT);
        }
    } else {
        kv(sc.root, 176, "Entities", "needs Dynatrace", C_DIM);
    }

    if (e->telemetry.state == CS_SECTION_OK) {
        lv_obj_t *t = theme_label(sc.root, "TELEMETRY", F_12, C_MUTED);
        lv_obj_set_style_text_letter_space(t, 1, 0);
        lv_obj_set_pos(t, 83, 248);
        fmt_k(e->telemetry.events_per_min, k, sizeof(k));
        snprintf(buf, sizeof(buf), "%s events/min", k);
        lv_obj_t *v = theme_label(sc.root, buf, F_14, C_TEXT);
        lv_obj_update_layout(v);
        lv_obj_set_pos(v, 383 - lv_obj_get_width(v), 246);
        widget_sparkline(sc.root, 83, 268, 300, 40, e->telemetry.spark, CS_SPARK, C_BLUE);
        char ag[16];
        age(e->telemetry.last_event_at, now, ag, sizeof(ag));
        snprintf(buf, sizeof(buf), "last event: %s", ag[0] ? ag : "-");
        lv_obj_t *l = theme_label(sc.root, buf, F_12, C_MUTED);
        lv_obj_set_pos(l, 83, 312);
        snprintf(buf, sizeof(buf), "sources %d / %d", e->telemetry.sources_n, e->telemetry.sources_of);
        lv_obj_t *r = theme_label(sc.root, buf, F_12, C_MUTED);
        lv_obj_update_layout(r);
        lv_obj_set_pos(r, 383 - lv_obj_get_width(r), 312);
    } else if (e->traffic.state == CS_SECTION_OK) {
        widget_sparkline(sc.root, 83, 268, 300, 40, e->traffic.spark, CS_SPARK, C_BLUE);
    }
    theme_dots(sc.root, BB_DOTS, 4);
    return sc;
}

screen_t screen_history(lv_obj_t *parent, const cube_state_t *s)
{
    screen_t sc = base(parent);
    char buf[64];
    snprintf(buf, sizeof(buf), "LAST %d DAYS", s->history.days > 0 ? s->history.days : 30);
    theme_header(sc.root, buf, 50, C_MUTED);
    int n = s->history.count > 0 ? s->history.count : CS_HISTORY;

    lv_obj_t *a = theme_label(sc.root, "Issues by Bluebox", F_14, C_MUTED);
    lv_obj_set_pos(a, 83, 86);
    snprintf(buf, sizeof(buf), "%d", s->history.issues_opened);
    lv_obj_t *av = theme_label(sc.root, buf, F_24, C_TEXT);
    lv_obj_update_layout(av);
    lv_obj_set_pos(av, 383 - lv_obj_get_width(av), 76);
    widget_bars(sc.root, 83, 112, 300, 60, s->history.issues_per_day, n, C_BLUE);

    lv_obj_t *b = theme_label(sc.root, "PRs merged", F_14, C_MUTED);
    lv_obj_set_pos(b, 83, 200);
    snprintf(buf, sizeof(buf), "%d", s->history.prs_merged);
    lv_obj_t *bv = theme_label(sc.root, buf, F_24, C_TEXT);
    lv_obj_update_layout(bv);
    lv_obj_set_pos(bv, 383 - lv_obj_get_width(bv), 190);
    widget_bars(sc.root, 83, 226, 300, 50, s->history.prs_per_day, n, C_GREEN);

    int today_i = n > 0 ? n - 1 : 0;
    snprintf(buf, sizeof(buf), "today - %d issues - %d PR%s", s->history.issues_per_day[today_i],
        s->history.prs_per_day[today_i], s->history.prs_per_day[today_i] == 1 ? "" : "s");
    theme_center(sc.root, buf, F_14, C_TEXT, 300);
    snprintf(buf, sizeof(buf), "%d open - %d closed", s->history.prs_open, s->history.issues_closed);
    theme_center(sc.root, buf, F_14, C_MUTED, 322);
    theme_dots(sc.root, BB_DOTS, 5);
    return sc;
}

// ---------------------------------------------------------------- GitHub context

screen_t screen_prs(lv_obj_t *parent, const cube_state_t *s, lv_event_cb_t on_row)
{
    screen_t sc = base(parent);
    header_with_count(sc.root, "PULL REQUESTS", s->github.pr_count, 0, NULL);
    if (!s->sources.github.ok && s->github.pr_count == 0) {
        unavailable(sc.root, CS_REASON_SOURCE_ERROR, "");
    } else if (s->github.pr_count == 0) {
        theme_center(sc.root, "No open pull requests", F_16, C_MUTED, 220);
    } else {
        lv_obj_t *list = widget_list(sc.root, 96);
        int rows = widget_list_rows(96);
        bool any_ready = false;
        for (int i = 0; i < s->github.pr_count && i < rows; i++) {
            const cs_pr_t *pr = &s->github.prs[i];
            char repo[CS_SHORT], sub[128];
            short_repo(pr->repo, repo, sizeof(repo));
            if (!strcmp(pr->status, "ready")) {
                snprintf(sub, sizeof(sub), "%s #%d - %d/%d - %d/%d", repo, pr->number, pr->approvals_n,
                    pr->approvals_of, pr->checks_n, pr->checks_of);
                any_ready = true;
            } else if (!strcmp(pr->status, "running")) {
                snprintf(
                    sub, sizeof(sub), "%s #%d - CI %d/%d", repo, pr->number, pr->checks_n, pr->checks_of);
            } else if (!strcmp(pr->status, "changes_requested")) {
                snprintf(sub, sizeof(sub), "%s #%d - changes requested", repo, pr->number);
            } else if (!strcmp(pr->status, "review")) {
                snprintf(sub, sizeof(sub), "%s #%d - awaiting review", repo, pr->number);
            } else {
                snprintf(sub, sizeof(sub), "%s #%d - %s", repo, pr->number, pr->status);
            }
            widget_row_t r = {.title = pr->title, .sub = sub, .is_new = pr->is_new};
            r.icon = status_icon(pr->status, &r.icon_color, &r.spin);
            if (!strcmp(pr->status, "ready")) {
                r.chip = "ready";
                r.chip_fg = C_GREEN_TEXT;
                r.chip_bg = C_GREEN_FILL;
            } else if (!strcmp(pr->status, "review")) {
                r.chip = "review";
                r.chip_fg = C_AMBER;
                r.chip_bg = C_AMBER_FILL;
            }
            widget_row(list, &r, on_row, (void *)(intptr_t)i);
        }
        theme_footer(sc.root, any_ready ? "green > hold to merge" : "tap > details", 58, C_MUTED);
    }
    theme_dots(sc.root, GH_DOTS, 0);
    return sc;
}

static void check_line(lv_obj_t *root, int y, bool ok, const char *text, const char *right)
{
    lv_obj_t *ic = theme_label(root, ok ? LV_SYMBOL_OK : LV_SYMBOL_MINUS, F_18, ok ? C_GREEN : C_DIM);
    lv_obj_set_pos(ic, 113, y);
    lv_obj_t *t = theme_label(root, text, F_16, ok ? C_TEXT : C_MUTED);
    lv_obj_set_pos(t, 145, y + 1);
    if (right) {
        lv_obj_t *r = theme_label(root, right, F_12, C_MUTED);
        lv_obj_update_layout(r);
        lv_obj_set_pos(r, 353 - lv_obj_get_width(r), y + 4);
    }
}

screen_t screen_merge(lv_obj_t *parent, const cs_pr_t *pr, bool paused)
{
    screen_t sc = base(parent);
    bool ready = !strcmp(pr->status, "ready") && !paused;
    sc.ring = widget_ring(sc.root, 438, 14, ready ? C_GREEN : C_LINE, C_LINE, 0);

    const char *title = ready ? "READY TO MERGE" : paused ? "AUTO-MERGE PAUSED" : "NOT READY";
    uint32_t color = ready ? C_GREEN : paused ? C_AMBER : C_MUTED;
    lv_obj_t *h = theme_header(sc.root, title, 58, color);
    (void)h;

    char repo[CS_SHORT], buf[128];
    short_repo(pr->repo, repo, sizeof(repo));
    snprintf(buf, sizeof(buf), "%s - #%d", repo, pr->number);
    theme_center(sc.root, buf, F_14, C_MUTED, 96);
    lv_obj_t *t = theme_paragraph(sc.root, pr->title, F_24, C_TEXT, 118, 340);
    lv_obj_set_height(t, 64);
    if (pr->files > 0 || pr->additions > 0 || pr->deletions > 0) {
        snprintf(buf, sizeof(buf), "+%d  -%d - %d file%s%s%s", pr->additions, pr->deletions, pr->files,
            pr->files == 1 ? "" : "s", pr->risk[0] ? " - risk: " : "", pr->risk);
        theme_center(sc.root, buf, F_14, C_MUTED, 186);
    }

    bool approvals_ok = pr->approvals_of > 0 && pr->approvals_n >= pr->approvals_of;
    bool checks_ok = pr->checks_of > 0 && pr->checks_n >= pr->checks_of;
    snprintf(buf, sizeof(buf), "%d/%d approvals", pr->approvals_n, pr->approvals_of);
    check_line(sc.root, 214, approvals_ok, buf, NULL);
    snprintf(buf, sizeof(buf), "%d/%d checks", pr->checks_n, pr->checks_of);
    check_line(sc.root, 244, checks_ok || !strcmp(pr->status, "ready"), buf, NULL);
    check_line(sc.root, 274, ready, ready ? "no conflicts" : pr->status, pr->sha);

    if (ready) {
        theme_center(sc.root, "hold 1.5 s > squash & merge", F_16, C_TEXT, 340);
        sc.footer = theme_center(sc.root, "lift the finger to cancel", F_14, C_MUTED, 364);
    } else if (paused) {
        theme_center(sc.root, "stand the cube up to resume", F_16, C_TEXT, 340);
        sc.footer = theme_center(sc.root, "", F_14, C_MUTED, 364);
    } else {
        theme_center(sc.root, "waits for CI or review", F_16, C_TEXT, 340);
        sc.footer = theme_center(sc.root, "swipe > back", F_14, C_MUTED, 364);
    }
    return sc;
}

screen_t screen_issues(lv_obj_t *parent, const cube_state_t *s, time_t now)
{
    screen_t sc = base(parent);
    header_with_count(sc.root, "ASSIGNED TO ME", s->github.issue_count, 0, NULL);
    if (s->github.issue_count == 0) {
        theme_center(sc.root, "Nothing assigned to you", F_16, C_MUTED, 220);
    } else {
        lv_obj_t *list = widget_list(sc.root, 96);
        int rows = widget_list_rows(96);
        for (int i = 0; i < s->github.issue_count && i < rows; i++) {
            const cs_issue_t *it = &s->github.issues[i];
            char repo[CS_SHORT], sub[128], ag[16];
            short_repo(it->repo, repo, sizeof(repo));
            age(it->updated_at, now, ag, sizeof(ag));
            snprintf(sub, sizeof(sub), "%s #%d%s%s%s", repo, it->number,
                it->by_bluebox                              ? " - by Bluebox"
                    : !strcmp(it->kind, "review_requested") ? " - review"
                                                            : "",
                ag[0] ? " - " : "", ag);
            widget_row_t r = {.title = it->title, .sub = sub, .is_new = it->is_new};
            if (it->severity == CS_SEV_HIGH) {
                r.icon = LV_SYMBOL_WARNING;
                r.icon_color = C_RED;
                r.chip = "HIGH";
                r.chip_fg = C_AMBER;
                r.chip_bg = C_AMBER_FILL;
            } else {
                r.icon = LV_SYMBOL_FILE;
                r.icon_color = !strcmp(it->kind, "review_requested") ? C_AMBER : C_MUTED;
            }
            widget_row(list, &r, NULL, NULL);
        }
        theme_footer(sc.root, "read-only - reply on GitHub", 58, C_MUTED);
    }
    theme_dots(sc.root, GH_DOTS, 1);
    return sc;
}

// ---------------------------------------------------------------- details

screen_t screen_report_loading(lv_obj_t *parent, const cs_investigation_t *inv)
{
    screen_t sc = base(parent);
    theme_center(sc.root, inv->entity, F_14, C_MUTED, 56);
    lv_obj_t *t = theme_paragraph(sc.root, inv->title, F_24, C_TEXT, 84, 320);
    lv_obj_set_height(t, 64);
    lv_obj_t *sp = widget_spinner(sc.root, 48, C_BLUE);
    lv_obj_align(sp, LV_ALIGN_CENTER, 0, 10);
    sc.status = theme_center(sc.root, "fetching the report...", F_14, C_MUTED, 300);
    theme_footer(sc.root, "swipe > back", 46, C_MUTED);
    return sc;
}

static int section(lv_obj_t *root, int y, const char *title, const char *text, int max_h)
{
    if (!text || !text[0]) {
        return y;
    }
    lv_obj_t *h = theme_label(root, title, F_12, C_MUTED);
    lv_obj_set_style_text_letter_space(h, 1, 0);
    lv_obj_set_pos(h, 78, y);
    lv_obj_t *t = theme_label(root, text, F_14, C_TEXT);
    lv_obj_set_width(t, 310);
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(t, max_h);
    lv_obj_set_pos(t, 78, y + 18);
    return y + 18 + max_h + 8;
}

screen_t screen_report(lv_obj_t *parent, const cube_report_t *r, lv_event_cb_t on_button)
{
    screen_t sc = base(parent);
    lv_obj_t *chip = theme_chip(sc.root, "Report", C_GREEN_TEXT, C_GREEN_FILL);
    lv_obj_t *ent = theme_label(sc.root, r->entity, F_14, C_MUTED);
    lv_obj_update_layout(chip);
    lv_obj_update_layout(ent);
    int w = lv_obj_get_width(chip) + 8 + lv_obj_get_width(ent);
    lv_obj_set_pos(chip, (SCREEN_W - w) / 2, 50);
    lv_obj_set_pos(ent, (SCREEN_W - w) / 2 + lv_obj_get_width(chip) + 8, 52);
    lv_obj_t *t = theme_paragraph(sc.root, r->title, F_20, C_TEXT, 84, 320);
    lv_obj_set_height(t, 52);

    int y = 146;
    y = section(sc.root, y, "SUMMARY", r->summary, 54);
    y = section(sc.root, y, "ROOT CAUSE", r->root_cause, 54);
    if (r->tracking_number > 0) {
        char repo[CS_SHORT], buf[80];
        short_repo(r->tracking_repo, repo, sizeof(repo));
        snprintf(buf, sizeof(buf), "%s #%d", repo, r->tracking_number);
        lv_obj_t *h = theme_label(sc.root, "TRACKING ISSUE", F_12, C_MUTED);
        lv_obj_set_style_text_letter_space(h, 1, 0);
        lv_obj_set_pos(h, 78, y);
        lv_obj_t *l = theme_label(sc.root, buf, F_14, C_LINK);
        lv_obj_set_pos(l, 78, y + 18);
    }

    lv_obj_t *read = theme_button(sc.root, LV_SYMBOL_VOLUME_MAX "  Read aloud", C_TEXT, C_BG, 83, 326, 144);
    lv_obj_add_event_cb(read, on_button, LV_EVENT_CLICKED, (void *)(intptr_t)1);
    lv_obj_t *reply = theme_button(sc.root, LV_SYMBOL_AUDIO "  Reply", C_BLUE_BTN, C_TEXT, 239, 326, 144);
    lv_obj_add_event_cb(reply, on_button, LV_EVENT_CLICKED, (void *)(intptr_t)2);
    sc.footer = theme_footer(
        sc.root, r->truncated ? "shortened for the cube - swipe > back" : "swipe > back", 42, C_MUTED);
    return sc;
}

screen_t screen_message(
    lv_obj_t *parent, const char *symbol, uint32_t color, const char *title, const char *text)
{
    screen_t sc = base(parent);
    theme_center(sc.root, symbol, F_48, color, 140);
    theme_center(sc.root, title, F_24, C_TEXT, 212);
    theme_paragraph(sc.root, text, F_16, C_MUTED, 252, 300);
    return sc;
}

// ---------------------------------------------------------------- overlays

screen_t screen_incident(lv_obj_t *parent, const cube_state_t *s, lv_event_cb_t on_button)
{
    screen_t sc = base(parent);
    lv_obj_t *ring = widget_ring(sc.root, 456, 10, C_RED, 0, 1000);
    widget_pulse(ring, 2000);
    theme_header(sc.root, "PROBLEM - NOBODY ON IT", 62, C_RED);
    theme_center(sc.root, s->incident.entity, F_14, C_MUTED, 104);
    lv_obj_t *t = theme_paragraph(sc.root, s->incident.title, F_28, C_TEXT, 126, 340);
    lv_obj_set_height(t, 70);
    lv_obj_t *d = theme_paragraph(sc.root, s->incident.detail, F_16, C_TEXT2, 204, 320);
    lv_obj_set_height(d, 88);
    lv_obj_t *rep = theme_button(sc.root, LV_SYMBOL_FILE "  Report", C_TEXT, C_BG, 83, 300, 144);
    lv_obj_add_event_cb(rep, on_button, LV_EVENT_CLICKED, (void *)(intptr_t)1);
    lv_obj_t *ask = theme_button(sc.root, LV_SYMBOL_AUDIO "  Ask", C_RED_BTN, C_TEXT, 239, 300, 144);
    lv_obj_add_event_cb(ask, on_button, LV_EVENT_CLICKED, (void *)(intptr_t)2);
    char ag[16], buf[48];
    age(s->incident.since, time(NULL), ag, sizeof(ag));
    snprintf(buf, sizeof(buf), ag[0] ? "since %s - LED windows: red" : "LED windows: red", ag);
    theme_footer(sc.root, buf, 52, C_MUTED);
    return sc;
}

screen_t screen_paused(lv_obj_t *parent, int prs_waiting)
{
    screen_t sc = base(parent);
    lv_obj_t *ring = widget_ring(sc.root, 72, 3, C_AMBER, 0, 1000);
    lv_obj_align(ring, LV_ALIGN_CENTER, 0, -92);
    lv_obj_t *ic = theme_label(sc.root, LV_SYMBOL_PAUSE, F_28, C_AMBER);
    lv_obj_align(ic, LV_ALIGN_CENTER, 0, -92);
    theme_center(sc.root, "Auto-merge paused", F_24, C_AMBER, 192);
    theme_paragraph(sc.root,
        "Bluebox still opens PRs, but each one waits for you.\nStand the cube up to resume.", F_16, C_TEXT2,
        232, 300);
    char buf[48];
    snprintf(buf, sizeof(buf), "%d PR%s waiting", prs_waiting, prs_waiting == 1 ? "" : "s");
    theme_center(sc.root, buf, F_14, C_MUTED, 318);
    return sc;
}

screen_t screen_offline(lv_obj_t *parent, time_t last_update, time_t now, const char *ssid)
{
    screen_t sc = base(parent);
    theme_center(sc.root, LV_SYMBOL_WIFI, F_40, C_DIM, 128);
    theme_center(sc.root, "No connection", F_24, C_TEXT, 192);
    char ag[16], buf[128];
    age(last_update, now, ag, sizeof(ag));
    if (ag[0]) {
        snprintf(buf, sizeof(buf), "Last known state from %s ago - may be stale.\nRetrying...", ag);
    } else {
        strlcpy(buf, "No state received yet.\nRetrying...", sizeof(buf));
    }
    theme_paragraph(sc.root, buf, F_16, C_MUTED, 232, 300);
    lv_obj_t *sp = widget_spinner(sc.root, 16, C_MUTED);
    snprintf(buf, sizeof(buf), "Wi-Fi: %s - IoT Hub", ssid && ssid[0] ? ssid : "-");
    lv_obj_t *l = theme_label(sc.root, buf, F_14, C_MUTED);
    lv_obj_update_layout(l);
    int w = 16 + 8 + lv_obj_get_width(l);
    lv_obj_set_pos(sp, (SCREEN_W - w) / 2, 312);
    lv_obj_set_pos(l, (SCREEN_W - w) / 2 + 24, 311);
    return sc;
}
