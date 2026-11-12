#include "cube_state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"

static void str(const cJSON *obj, const char *key, char *dst, int cap)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(v) && v->valuestring) {
        strlcpy(dst, v->valuestring, cap);
    } else {
        dst[0] = '\0';
    }
}

static int num(const cJSON *obj, const char *key, int dflt)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsNumber(v) ? (int)v->valuedouble : dflt;
}

static float numf(const cJSON *obj, const char *key, float dflt)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsNumber(v) ? (float)v->valuedouble : dflt;
}

static bool boolean(const cJSON *obj, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsTrue(v);
}

static time_t tim(const cJSON *obj, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    return (cJSON_IsString(v) && v->valuestring) ? cube_state_parse_time(v->valuestring) : 0;
}

static void counter(const cJSON *obj, const char *key, int *n, int *of)
{
    const cJSON *c = cJSON_GetObjectItemCaseSensitive(obj, key);
    *n = cJSON_IsObject(c) ? num(c, "n", 0) : 0;
    *of = cJSON_IsObject(c) ? num(c, "of", 0) : 0;
}

static cs_reason_t reason(const cJSON *obj)
{
    char r[CS_SHORT];
    str(obj, "reason", r, sizeof(r));
    if (!strcmp(r, "not_supported_by_source")) {
        return CS_REASON_NOT_SUPPORTED;
    }
    if (!strcmp(r, "dynatrace_not_connected")) {
        return CS_REASON_DYNATRACE_NOT_CONNECTED;
    }
    if (!strcmp(r, "source_error")) {
        return CS_REASON_SOURCE_ERROR;
    }
    return CS_REASON_NONE;
}

// Returns the section state and fills reason; CS_SECTION_MISSING when absent.
static cs_section_state_t section(const cJSON *obj, cs_reason_t *out_reason)
{
    *out_reason = CS_REASON_NONE;
    if (!cJSON_IsObject(obj)) {
        return CS_SECTION_MISSING;
    }
    char s[CS_SHORT];
    str(obj, "state", s, sizeof(s));
    if (!strcmp(s, "ok")) {
        return CS_SECTION_OK;
    }
    *out_reason = reason(obj);
    return CS_SECTION_UNAVAILABLE;
}

static void spark(const cJSON *obj, const char *key, float *dst, int cap)
{
    memset(dst, 0, sizeof(float) * cap);
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cJSON_IsArray(arr)) {
        return;
    }
    int i = 0;
    const cJSON *v;
    cJSON_ArrayForEach(v, arr)
    {
        if (i >= cap) {
            break;
        }
        dst[i++] = cJSON_IsNumber(v) ? (float)v->valuedouble : 0.f;
    }
}

static int ints(const cJSON *obj, const char *key, int *dst, int cap)
{
    memset(dst, 0, sizeof(int) * cap);
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cJSON_IsArray(arr)) {
        return 0;
    }
    int i = 0;
    const cJSON *v;
    cJSON_ArrayForEach(v, arr)
    {
        if (i >= cap) {
            break;
        }
        dst[i++] = cJSON_IsNumber(v) ? (int)v->valuedouble : 0;
    }
    return i;
}

static cs_led_color_t led_color(const char *s)
{
    if (!strcmp(s, "blue")) {
        return CS_LED_BLUE;
    }
    if (!strcmp(s, "white")) {
        return CS_LED_WHITE;
    }
    if (!strcmp(s, "green")) {
        return CS_LED_GREEN;
    }
    if (!strcmp(s, "amber")) {
        return CS_LED_AMBER;
    }
    if (!strcmp(s, "red")) {
        return CS_LED_RED;
    }
    if (!strcmp(s, "grey")) {
        return CS_LED_GREY;
    }
    return CS_LED_OFF;
}

static cs_led_pattern_t led_pattern(const char *s)
{
    if (!strcmp(s, "breathe")) {
        return CS_PAT_BREATHE;
    }
    if (!strcmp(s, "pulse")) {
        return CS_PAT_PULSE;
    }
    if (!strcmp(s, "spin")) {
        return CS_PAT_SPIN;
    }
    return CS_PAT_SOLID;
}

static void source(const cJSON *obj, const char *key, cs_source_t *dst, bool *present)
{
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(obj, key);
    dst->ok = false;
    dst->status = CS_SOURCE_ERROR;
    dst->last_ok_at = 0;
    if (present) {
        *present = cJSON_IsObject(s);
    }
    if (!cJSON_IsObject(s)) {
        return;
    }
    char st[CS_SHORT];
    str(s, "status", st, sizeof(st));
    dst->ok = !strcmp(st, "ok");
    dst->status = dst->ok              ? CS_SOURCE_OK
        : !strcmp(st, "not_connected") ? CS_SOURCE_NOT_CONNECTED
                                       : CS_SOURCE_ERROR;
    dst->last_ok_at = tim(s, "lastOkAt");
}

static void investigation(const cJSON *o, cs_investigation_t *d)
{
    str(o, "id", d->id, sizeof(d->id));
    str(o, "title", d->title, sizeof(d->title));
    str(o, "entity", d->entity, sizeof(d->entity));
    str(o, "status", d->status, sizeof(d->status));
    char sev[CS_SHORT];
    str(o, "severity", sev, sizeof(sev));
    d->severity = cube_state_parse_severity(sev);
    d->updated_at = tim(o, "updatedAt");
    d->is_new = boolean(o, "isNew");
}

static void finding(const cJSON *o, cs_finding_t *d)
{
    str(o, "id", d->id, sizeof(d->id));
    str(o, "title", d->title, sizeof(d->title));
    str(o, "entity", d->entity, sizeof(d->entity));
    str(o, "category", d->category, sizeof(d->category));
    str(o, "status", d->status, sizeof(d->status));
    str(o, "investigationId", d->investigation_id, sizeof(d->investigation_id));
    char sev[CS_SHORT];
    str(o, "severity", sev, sizeof(sev));
    d->severity = cube_state_parse_severity(sev);
    d->started_at = tim(o, "startedAt");
}

static void pull_request(const cJSON *o, cs_pr_t *d)
{
    str(o, "repo", d->repo, sizeof(d->repo));
    d->number = num(o, "number", 0);
    str(o, "title", d->title, sizeof(d->title));
    str(o, "status", d->status, sizeof(d->status));
    str(o, "sha", d->sha, sizeof(d->sha));
    str(o, "risk", d->risk, sizeof(d->risk));
    counter(o, "approvals", &d->approvals_n, &d->approvals_of);
    counter(o, "checks", &d->checks_n, &d->checks_of);
    str(o, "checksState", d->checks_state, sizeof(d->checks_state));
    d->comments = num(o, "comments", 0);
    d->additions = num(o, "additions", 0);
    d->deletions = num(o, "deletions", 0);
    d->files = num(o, "files", 0);
    d->by_bluebox = boolean(o, "byBluebox");
    d->is_new = boolean(o, "isNew");
    d->updated_at = tim(o, "updatedAt");
}

static void issue(const cJSON *o, cs_issue_t *d)
{
    str(o, "repo", d->repo, sizeof(d->repo));
    d->number = num(o, "number", 0);
    str(o, "title", d->title, sizeof(d->title));
    str(o, "kind", d->kind, sizeof(d->kind));
    str(o, "type", d->type, sizeof(d->type));
    char sev[CS_SHORT];
    str(o, "severity", sev, sizeof(sev));
    d->severity = cube_state_parse_severity(sev);
    d->by_bluebox = boolean(o, "byBluebox");
    d->is_new = boolean(o, "isNew");
    d->updated_at = tim(o, "updatedAt");
}

static void agent(const cJSON *o, cs_agent_t *d)
{
    str(o, "id", d->id, sizeof(d->id));
    str(o, "source", d->source, sizeof(d->source));
    str(o, "project", d->project, sizeof(d->project));
    str(o, "title", d->title, sizeof(d->title));
    str(o, "state", d->state, sizeof(d->state));
    str(o, "detail", d->detail, sizeof(d->detail));
    d->since = tim(o, "since");
    d->updated_at = tim(o, "updatedAt");
}

bool cube_state_agent_needs_owner(const cs_agent_t *a)
{
    return !strncmp(a->state, "needs_", 6);
}

bool cube_state_parse(const char *json, int len, cube_state_t *out)
{
    cJSON *root = cJSON_ParseWithLength(json, len);
    bool ok = cube_state_parse_obj(root, out);
    cJSON_Delete(root);
    return ok;
}

bool cube_state_parse_obj(const cJSON *root, cube_state_t *out)
{
    if (!cJSON_IsObject(root)) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->v = num(root, "v", 1);
    if (out->v != 1) {
        return false;
    }
    out->updated_at = tim(root, "updatedAt");
    char mode[CS_SHORT];
    str(root, "mode", mode, sizeof(mode));
    out->incident_mode = !strcmp(mode, "incident");
    out->auto_merge_paused = boolean(root, "autoMergePaused");

    const cJSON *leds = cJSON_GetObjectItemCaseSensitive(root, "leds");
    static const char *faces[4] = {"front", "back", "left", "right"};
    for (int i = 0; i < 4; i++) {
        const cJSON *l = cJSON_IsObject(leds) ? cJSON_GetObjectItemCaseSensitive(leds, faces[i]) : NULL;
        char c[CS_SHORT] = "", p[CS_SHORT] = "";
        if (cJSON_IsObject(l)) {
            str(l, "color", c, sizeof(c));
            str(l, "pattern", p, sizeof(p));
        }
        out->leds[i].color = led_color(c);
        out->leds[i].pattern = led_pattern(p);
    }
    // Optional (ADR 0010): absent in twins from a cloud that predates the top fields.
    const cJSON *fields = cJSON_IsObject(leds) ? cJSON_GetObjectItemCaseSensitive(leds, "fields") : NULL;
    out->fields_present = cJSON_IsObject(fields);
    static const char *field_names[CS_FIELD_COUNT] = {"observe", "repo", "coding"};
    for (int i = 0; i < CS_FIELD_COUNT; i++) {
        const cJSON *l =
            out->fields_present ? cJSON_GetObjectItemCaseSensitive(fields, field_names[i]) : NULL;
        char c[CS_SHORT] = "", p[CS_SHORT] = "", a[CS_SHORT] = "";
        if (cJSON_IsObject(l)) {
            str(l, "color", c, sizeof(c));
            str(l, "pattern", p, sizeof(p));
            str(l, "alt", a, sizeof(a));
        }
        out->fields[i].color = led_color(c);
        out->fields[i].pattern = led_pattern(p);
        out->fields[i].alt = led_color(a);
    }

    const cJSON *src = cJSON_GetObjectItemCaseSensitive(root, "sources");
    if (cJSON_IsObject(src)) {
        source(src, "bluebox", &out->sources.bluebox, NULL);
        source(src, "github", &out->sources.github, NULL);
        source(src, "dynatrace", &out->sources.dynatrace, &out->sources.dynatrace_present);
        str(src, "workspace", out->sources.workspace, sizeof(out->sources.workspace));
    }

    const cJSON *pk = cJSON_GetObjectItemCaseSensitive(root, "pickup");
    if (cJSON_IsObject(pk)) {
        out->pickup.autonomy = numf(pk, "autonomy", 0.f);
        out->pickup.merged = num(pk, "merged", 0);
        out->pickup.total = num(pk, "total", 0);
        out->pickup.reverted = num(pk, "reverted", 0);
        const cJSON *away = cJSON_GetObjectItemCaseSensitive(pk, "away");
        if (cJSON_IsObject(away)) {
            out->pickup.away_since = tim(away, "since");
            out->pickup.away_findings = num(away, "findings", 0);
            out->pickup.away_reports = num(away, "reports", 0);
            out->pickup.away_prs = num(away, "prs", 0);
        }
    }

    const cJSON *inv = cJSON_GetObjectItemCaseSensitive(root, "investigations");
    out->investigations.state = section(inv, &out->investigations.reason);
    if (out->investigations.state == CS_SECTION_OK) {
        out->investigations.total = num(inv, "total", 0);
        out->investigations.fresh = num(inv, "new", 0);
        const cJSON *items = cJSON_GetObjectItemCaseSensitive(inv, "items");
        const cJSON *it;
        cJSON_ArrayForEach(it, items)
        {
            if (out->investigations.count >= CS_MAX_ITEMS) {
                break;
            }
            investigation(it, &out->investigations.items[out->investigations.count++]);
        }
    }

    const cJSON *fd = cJSON_GetObjectItemCaseSensitive(root, "findings");
    out->findings.state = section(fd, &out->findings.reason);
    if (out->findings.state == CS_SECTION_OK) {
        str(fd, "basis", out->findings.basis, sizeof(out->findings.basis));
        out->findings.total = num(fd, "total", 0);
        out->findings.fresh = num(fd, "new", 0);
        out->findings.auto_investigations = boolean(fd, "autoInvestigations");
        const cJSON *feat = cJSON_GetObjectItemCaseSensitive(fd, "featured");
        if (cJSON_IsObject(feat)) {
            out->findings.has_featured = true;
            finding(feat, &out->findings.featured);
        }
        const cJSON *items = cJSON_GetObjectItemCaseSensitive(fd, "items");
        const cJSON *it;
        cJSON_ArrayForEach(it, items)
        {
            if (out->findings.count >= CS_MAX_FINDINGS) {
                break;
            }
            finding(it, &out->findings.items[out->findings.count++]);
        }
    }

    out->routines.state = section(cJSON_GetObjectItemCaseSensitive(root, "routines"), &out->routines.reason);

    const cJSON *env = cJSON_GetObjectItemCaseSensitive(root, "environment");
    if (cJSON_IsObject(env)) {
        const cJSON *att = cJSON_GetObjectItemCaseSensitive(env, "attention");
        cs_reason_t r;
        cs_section_state_t st = section(att, &r);
        out->environment.attention_services.state = st;
        out->environment.attention_services.reason = r;
        out->environment.attention_entities.state = st;
        out->environment.attention_entities.reason = r;
        if (st == CS_SECTION_OK) {
            counter(att, "services", &out->environment.attention_services.n,
                &out->environment.attention_services.of);
            // The Bluebox-only tier (basis `bluebox_services`) has services but no entities.
            if (cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(att, "entities"))) {
                counter(att, "entities", &out->environment.attention_entities.n,
                    &out->environment.attention_entities.of);
            } else {
                out->environment.attention_entities.state = CS_SECTION_MISSING;
            }
            out->environment.kubernetes = num(att, "kubernetes", -1);
        }
        const cJSON *tr = cJSON_GetObjectItemCaseSensitive(env, "traffic");
        out->environment.traffic.state = section(tr, &r);
        if (out->environment.traffic.state == CS_SECTION_OK) {
            out->environment.traffic.requests_per_min = num(tr, "requestsPerMin", 0);
            spark(tr, "sparkline", out->environment.traffic.spark, CS_SPARK);
        }
        const cJSON *te = cJSON_GetObjectItemCaseSensitive(env, "telemetry");
        out->environment.telemetry.state = section(te, &r);
        if (out->environment.telemetry.state == CS_SECTION_OK) {
            out->environment.telemetry.events_per_min = num(te, "eventsPerMin", 0);
            out->environment.telemetry.last_event_at = tim(te, "lastEventAt");
            counter(
                te, "sources", &out->environment.telemetry.sources_n, &out->environment.telemetry.sources_of);
            spark(te, "sparkline", out->environment.telemetry.spark, CS_SPARK);
        }
        const cJSON *sv = cJSON_GetObjectItemCaseSensitive(env, "services");
        out->environment.services.state = section(sv, &out->environment.services.reason);
        if (out->environment.services.state == CS_SECTION_OK) {
            out->environment.services.healthy = num(sv, "healthy", 0);
            const cJSON *it;
            int n = 0;
            cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(sv, "items"))
            {
                if (n >= CS_MAX_SERVICES) {
                    break;
                }
                typeof(out->environment.services.items[0]) *d = &out->environment.services.items[n++];
                str(it, "name", d->name, sizeof(d->name));
                char st[CS_SHORT];
                str(it, "status", st, sizeof(st));
                d->status = !strcmp(st, "failing") ? CS_SERVICE_FAILING
                    : !strcmp(st, "slow")          ? CS_SERVICE_SLOW
                                                   : CS_SERVICE_OK;
                d->requests_per_min = num(it, "requestsPerMin", 0);
                d->error_rate = numf(it, "errorRate", 0);
                d->p95_ms = num(it, "p95Ms", -1);
                float f[CS_SPARK];
                spark(it, "sparkline", f, CS_SPARK);
                for (int i = 0; i < CS_SPARK; i++) {
                    float v = f[i] < 0 ? 0 : f[i] > 1 ? 1 : f[i];
                    d->spark[i] = (uint8_t)(v * 255.0f + 0.5f);
                }
            }
            out->environment.services.count = n;
        }
    } else {
        out->environment.attention_services.state = CS_SECTION_MISSING;
        out->environment.attention_entities.state = CS_SECTION_MISSING;
        out->environment.traffic.state = CS_SECTION_MISSING;
        out->environment.telemetry.state = CS_SECTION_MISSING;
        out->environment.services.state = CS_SECTION_MISSING;
    }

    const cJSON *hist = cJSON_GetObjectItemCaseSensitive(root, "history");
    if (cJSON_IsObject(hist)) {
        out->history.days = num(hist, "days", 30);
        out->history.issues_opened = num(hist, "issuesOpened", 0);
        out->history.issues_closed = num(hist, "issuesClosed", 0);
        out->history.prs_merged = num(hist, "prsMerged", 0);
        out->history.prs_open = num(hist, "prsOpen", 0);
        out->history.count = ints(hist, "issuesPerDay", out->history.issues_per_day, CS_HISTORY);
        ints(hist, "prsPerDay", out->history.prs_per_day, CS_HISTORY);
    }

    const cJSON *gh = cJSON_GetObjectItemCaseSensitive(root, "github");
    if (cJSON_IsObject(gh)) {
        const cJSON *it;
        cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(gh, "prs"))
        {
            if (out->github.pr_count >= CS_MAX_ITEMS) {
                break;
            }
            pull_request(it, &out->github.prs[out->github.pr_count++]);
        }
        cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(gh, "issues"))
        {
            if (out->github.issue_count >= CS_MAX_ITEMS) {
                break;
            }
            issue(it, &out->github.issues[out->github.issue_count++]);
        }
    }

    const cJSON *ag = cJSON_GetObjectItemCaseSensitive(root, "agents");
    out->agents.state = section(ag, &out->agents.reason);
    if (out->agents.state == CS_SECTION_OK) {
        str(ag, "hero", out->agents.hero, sizeof(out->agents.hero));
        out->agents.waiting = num(ag, "waiting", 0);
        out->agents.failed = num(ag, "failed", 0);
        out->agents.working = num(ag, "working", 0);
        out->agents.total = num(ag, "total", 0);
        const cJSON *it;
        cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(ag, "sessions"))
        {
            if (out->agents.count >= CS_MAX_AGENTS) {
                break;
            }
            agent(it, &out->agents.items[out->agents.count++]);
        }
    }

    const cJSON *inc = cJSON_GetObjectItemCaseSensitive(root, "incident");
    if (cJSON_IsObject(inc)) {
        out->incident.present = true;
        str(inc, "investigationId", out->incident.investigation_id, sizeof(out->incident.investigation_id));
        str(inc, "entity", out->incident.entity, sizeof(out->incident.entity));
        str(inc, "title", out->incident.title, sizeof(out->incident.title));
        str(inc, "detail", out->incident.detail, sizeof(out->incident.detail));
        out->incident.since = tim(inc, "since");
    }
    return true;
}

bool cube_report_parse(const char *json, int len, cube_report_t *out)
{
    cJSON *root = cJSON_ParseWithLength(json, len);
    bool ok = cube_report_parse_obj(root, out);
    cJSON_Delete(root);
    return ok;
}

bool cube_report_parse_obj(const cJSON *root, cube_report_t *out)
{
    if (!cJSON_IsObject(root)) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    str(root, "requestId", out->request_id, sizeof(out->request_id));
    str(root, "investigationId", out->investigation_id, sizeof(out->investigation_id));
    str(root, "title", out->title, sizeof(out->title));
    str(root, "entity", out->entity, sizeof(out->entity));
    str(root, "summary", out->summary, sizeof(out->summary));
    str(root, "rootCause", out->root_cause, sizeof(out->root_cause));
    str(root, "recommendation", out->recommendation, sizeof(out->recommendation));
    out->truncated = boolean(root, "truncated");
    const cJSON *tr = cJSON_GetObjectItemCaseSensitive(root, "trackingIssue");
    if (cJSON_IsObject(tr)) {
        str(tr, "repo", out->tracking_repo, sizeof(out->tracking_repo));
        out->tracking_number = num(tr, "number", 0);
    }
    return true;
}

// Parses "YYYY-MM-DDTHH:MM:SS(.fff)Z" as UTC without relying on timegm().
time_t cube_state_parse_time(const char *s)
{
    int Y, M, D, h, m, sec;
    if (!s || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d", &Y, &M, &D, &h, &m, &sec) != 6) {
        return 0;
    }
    // days from civil (Howard Hinnant's algorithm)
    int y = Y - (M <= 2);
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (M + (M > 2 ? -3 : 9)) + 2) / 5 + D - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long days = era * 146097L + (long)doe - 719468L;
    return (time_t)(days * 86400L + h * 3600L + m * 60L + sec);
}

cs_severity_t cube_state_parse_severity(const char *s)
{
    if (!strcmp(s, "critical")) {
        return CS_SEV_CRITICAL;
    }
    if (!strcmp(s, "high")) {
        return CS_SEV_HIGH;
    }
    if (!strcmp(s, "medium")) {
        return CS_SEV_MEDIUM;
    }
    if (!strcmp(s, "low")) {
        return CS_SEV_LOW;
    }
    return CS_SEV_NONE;
}

const char *cube_state_severity_label(cs_severity_t s)
{
    switch (s) {
    case CS_SEV_CRITICAL:
        return "CRITICAL";
    case CS_SEV_HIGH:
        return "HIGH";
    case CS_SEV_MEDIUM:
        return "MEDIUM";
    case CS_SEV_LOW:
        return "LOW";
    default:
        return "";
    }
}

void cube_state_age(time_t at, time_t now, char *buf, int cap)
{
    if (at <= 0 || now <= 0 || cap < 2) {
        if (cap > 0) {
            buf[0] = '\0';
        }
        return;
    }
    long d = (long)(now - at);
    if (d < 0) {
        d = 0;
    }
    if (d < 60) {
        snprintf(buf, cap, "now");
    } else if (d < 3600) {
        snprintf(buf, cap, "%ld min", d / 60);
    } else if (d < 86400) {
        snprintf(buf, cap, "%ld h", d / 3600);
    } else {
        snprintf(buf, cap, "%ld d", d / 86400);
    }
}
