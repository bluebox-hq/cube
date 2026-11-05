#include "net/portal.h"

#include <string.h>

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

#include "app_config.h"

static const char *TAG = "portal";

static httpd_handle_t s_httpd;
static TaskHandle_t s_dns_task;
static int s_dns_sock = -1;

static const char PAGE[] =
    "<!doctype html><html><head><meta charset=utf-8><meta name=viewport content='width=device-width'>"
    "<title>Bluebox Cube setup</title><style>body{font-family:system-ui;background:#000020;color:#EEF0F5;"
    "margin:0;padding:24px}h1{font-size:20px}label{display:block;margin:14px 0 "
    "4px;color:#8B90A0;font-size:13px}"
    "input{width:100%;box-sizing:border-box;padding:10px;border:1px solid #1E2236;border-radius:8px;"
    "background:#12152A;color:#EEF0F5;font-size:16px}button{margin-top:20px;width:100%;padding:12px;border:0;"
    "border-radius:8px;background:#2E7BFF;color:#fff;font-size:16px}p{color:#8B90A0;font-size:13px}</style></"
    "head>"
    "<body><h1>Bluebox Cube</h1><p>Step 1 of 3 &middot; Wi-Fi and device identity. Tokens for Bluebox or "
    "GitHub "
    "are never entered here; they stay in your Azure stack.</p><form method=post action=/save>"
    "<label>Wi-Fi name (SSID)</label><input name=ssid maxlength=32 required>"
    "<label>Wi-Fi password</label><input name=pass type=password maxlength=64>"
    "<label>DPS ID scope</label><input name=scope maxlength=15 placeholder='0ne00XXXXXX' required>"
    "<label>Device id (registration id)</label><input name=regid maxlength=120 required>"
    "<label>Enrollment key (base64)</label><input name=key type=password maxlength=120 required>"
    "<label>Pairing start URL (optional, with function key)</label><input name=pair maxlength=250 "
    "placeholder='https://&lt;functions&gt;/api/pair/start?code=&lt;key&gt;'>"
    "<button>Save and restart</button></form></body></html>";

static const char DONE[] =
    "<!doctype html><html><head><meta charset=utf-8><style>body{font-family:system-ui;"
    "background:#000020;color:#EEF0F5;padding:24px}</style></head><body><h1>Saved</h1>"
    "<p>The cube restarts and joins your Wi-Fi. Continue on its screen.</p></body></html>";

static int from_hex(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static void url_decode(char *s)
{
    char *o = s;
    for (; *s; s++, o++) {
        if (*s == '+') {
            *o = ' ';
        } else if (*s == '%' && from_hex(s[1]) >= 0 && from_hex(s[2]) >= 0) {
            *o = (char)(from_hex(s[1]) * 16 + from_hex(s[2]));
            s += 2;
        } else {
            *o = *s;
        }
    }
    *o = '\0';
}

static bool form_value(const char *body, const char *key, char *out, size_t cap)
{
    size_t klen = strlen(key);
    const char *p = body;
    while (p && *p) {
        if (!strncmp(p, key, klen) && p[klen] == '=') {
            const char *v = p + klen + 1;
            const char *end = strchr(v, '&');
            size_t n = end ? (size_t)(end - v) : strlen(v);
            if (n >= cap) {
                n = cap - 1;
            }
            memcpy(out, v, n);
            out[n] = '\0';
            url_decode(out);
            return true;
        }
        p = strchr(p, '&');
        if (p) {
            p++;
        }
    }
    out[0] = '\0';
    return false;
}

static esp_err_t root_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t any_get(httpd_req_t *req)
{
    // Captive-portal probes (Android, iOS, Windows) all land here and get redirected.
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, NULL, 0);
}

static void restart_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
}

static esp_err_t save_post(httpd_req_t *req)
{
    char body[1200];
    int total = 0;
    while (total < req->content_len && total < (int)sizeof(body) - 1) {
        int n = httpd_req_recv(req, body + total, sizeof(body) - 1 - total);
        if (n <= 0) {
            break;
        }
        total += n;
    }
    body[total] = '\0';

    char ssid[33], pass[65], scope[16], regid[APP_CFG_STR], key[APP_CFG_STR], pair[256];
    form_value(body, "ssid", ssid, sizeof(ssid));
    form_value(body, "pass", pass, sizeof(pass));
    form_value(body, "scope", scope, sizeof(scope));
    form_value(body, "regid", regid, sizeof(regid));
    form_value(body, "key", key, sizeof(key));
    form_value(body, "pair", pair, sizeof(pair));
    if (!ssid[0] || !scope[0] || !regid[0] || !key[0]) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, "missing fields", HTTPD_RESP_USE_STRLEN);
    }
    app_config_set_wifi(ssid, pass);
    app_config_set_identity(scope, regid, key);
    app_config_set_pairing_url(pair);
    ESP_LOGI(TAG, "saved wifi=%s regid=%s", ssid, regid);

    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, DONE, HTTPD_RESP_USE_STRLEN);
    xTaskCreate(restart_task, "restart", 2048, NULL, 5, NULL);
    return ESP_OK;
}

// Minimal DNS responder: answers every A query with 192.168.4.1.
static void dns_task(void *arg)
{
    (void)arg;
    uint8_t buf[512];
    struct sockaddr_in from;
    socklen_t from_len;
    while (s_dns_sock >= 0) {
        from_len = sizeof(from);
        int n = recvfrom(s_dns_sock, buf, sizeof(buf) - 16, 0, (struct sockaddr *)&from, &from_len);
        if (n < 12) {
            continue;
        }
        // Locate the end of the question section (QNAME + QTYPE + QCLASS).
        int q = 12;
        while (q < n && buf[q] != 0) {
            q += buf[q] + 1;
        }
        q += 5;
        if (q > n) {
            continue;
        }
        buf[2] = 0x81; // response, recursion desired
        buf[3] = 0x80; // recursion available, no error
        buf[6] = 0;
        buf[7] = 1; // one answer
        buf[8] = buf[9] = buf[10] = buf[11] = 0;
        int a = q;
        buf[a++] = 0xC0;
        buf[a++] = 0x0C; // pointer to the question name
        buf[a++] = 0;
        buf[a++] = 1; // type A
        buf[a++] = 0;
        buf[a++] = 1; // class IN
        buf[a++] = 0;
        buf[a++] = 0;
        buf[a++] = 0;
        buf[a++] = 30; // ttl
        buf[a++] = 0;
        buf[a++] = 4;
        buf[a++] = 192;
        buf[a++] = 168;
        buf[a++] = 4;
        buf[a++] = 1;
        sendto(s_dns_sock, buf, a, 0, (struct sockaddr *)&from, from_len);
    }
    vTaskDelete(NULL);
}

esp_err_t portal_start(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.lru_purge_enable = true;
    esp_err_t err = httpd_start(&s_httpd, &cfg);
    if (err != ESP_OK) {
        return err;
    }
    const httpd_uri_t root = {.uri = "/", .method = HTTP_GET, .handler = root_get};
    const httpd_uri_t save = {.uri = "/save", .method = HTTP_POST, .handler = save_post};
    const httpd_uri_t any = {.uri = "/*", .method = HTTP_GET, .handler = any_get};
    httpd_register_uri_handler(s_httpd, &root);
    httpd_register_uri_handler(s_httpd, &save);
    httpd_register_uri_handler(s_httpd, &any);

    s_dns_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_dns_sock >= 0) {
        struct sockaddr_in addr = {
            .sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(INADDR_ANY)};
        if (bind(s_dns_sock, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
            xTaskCreate(dns_task, "dns", 3072, NULL, 4, &s_dns_task);
        } else {
            close(s_dns_sock);
            s_dns_sock = -1;
        }
    }
    ESP_LOGI(TAG, "portal up at http://192.168.4.1/");
    return ESP_OK;
}

void portal_stop(void)
{
    if (s_dns_sock >= 0) {
        int sock = s_dns_sock;
        s_dns_sock = -1;
        close(sock);
    }
    if (s_httpd) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
}
