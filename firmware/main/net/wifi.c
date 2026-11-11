#include "net/wifi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "wifi";

static wifi_status_cb_t s_cb;
static volatile bool s_connected;
static bool s_want_sta;
static bool s_sntp_started;
static esp_netif_t *s_sta_netif;
static esp_netif_t *s_ap_netif;

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START:
            if (s_want_sta) {
                esp_wifi_connect();
            }
            break;
        case WIFI_EVENT_STA_DISCONNECTED:
            if (s_connected) {
                ESP_LOGW(TAG, "disconnected");
            }
            s_connected = false;
            if (s_cb) {
                s_cb(false);
            }
            if (s_want_sta) {
                vTaskDelay(pdMS_TO_TICKS(1000));
                esp_wifi_connect();
            }
            break;
        default:
            break;
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ev = data;
        ESP_LOGI(TAG, "ip " IPSTR, IP2STR(&ev->ip_info.ip));
        s_connected = true;
        if (s_cb) {
            s_cb(true);
        }
    }
}

esp_err_t wifi_init(wifi_status_cb_t cb)
{
    s_cb = cb;
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_sta_netif = esp_netif_create_default_wifi_sta();
    // How the cube shows up in the router's client list and DHCP leases (default: "espressif").
    esp_netif_set_hostname(s_sta_netif, "bluebox-cube");
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL));
    return ESP_OK;
}

esp_err_t wifi_connect(const char *ssid, const char *pass)
{
    wifi_config_t wc = {0};
    strlcpy((char *)wc.sta.ssid, ssid, sizeof(wc.sta.ssid));
    strlcpy((char *)wc.sta.password, pass, sizeof(wc.sta.password));
    wc.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    s_want_sta = true;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "connecting to %s", ssid);
    return ESP_OK;
}

esp_err_t wifi_start_ap(const char *ssid)
{
    if (!s_ap_netif) {
        s_ap_netif = esp_netif_create_default_wifi_ap();
    }
    wifi_config_t wc = {0};
    strlcpy((char *)wc.ap.ssid, ssid, sizeof(wc.ap.ssid));
    wc.ap.ssid_len = strlen(ssid);
    wc.ap.channel = 1;
    wc.ap.max_connection = 2;
    wc.ap.authmode = WIFI_AUTH_OPEN;
    s_want_sta = false;
    // AP + STA so the setup page can list nearby networks.
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "setup network %s", ssid);
    return ESP_OK;
}

static int by_rssi(const void *a, const void *b)
{
    return ((const wifi_ap_record_t *)b)->rssi - ((const wifi_ap_record_t *)a)->rssi;
}

int wifi_scan(char *out, int cap)
{
    uint16_t n = 24;
    static wifi_ap_record_t recs[24];
    wifi_scan_config_t sc = {.show_hidden = false};
    if (esp_wifi_scan_start(&sc, true) != ESP_OK || esp_wifi_scan_get_ap_records(&n, recs) != ESP_OK) {
        snprintf(out, cap, "[]");
        return 0;
    }
    qsort(recs, n, sizeof(recs[0]), by_rssi);
    cJSON *arr = cJSON_CreateArray();
    int count = 0;
    for (int i = 0; i < n; i++) {
        const char *ssid = (const char *)recs[i].ssid;
        if (!ssid[0]) {
            continue;
        }
        bool dup = false;
        for (int j = 0; j < i && !dup; j++) {
            dup = strcmp(ssid, (const char *)recs[j].ssid) == 0;
        }
        if (dup) {
            continue;
        }
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "ssid", ssid);
        cJSON_AddNumberToObject(o, "rssi", recs[i].rssi);
        cJSON_AddBoolToObject(o, "open", recs[i].authmode == WIFI_AUTH_OPEN);
        cJSON_AddItemToArray(arr, o);
        count++;
    }
    if (!cJSON_PrintPreallocated(arr, out, cap, false)) {
        snprintf(out, cap, "[]");
    }
    cJSON_Delete(arr);
    ESP_LOGI(TAG, "scan: %d networks", count);
    return count;
}

bool wifi_is_connected(void)
{
    return s_connected;
}

void wifi_ip(char *out, size_t cap)
{
    esp_netif_ip_info_t info;
    if (s_connected && s_sta_netif && esp_netif_get_ip_info(s_sta_netif, &info) == ESP_OK) {
        snprintf(out, cap, IPSTR, IP2STR(&info.ip));
    } else if (cap) {
        out[0] = '\0';
    }
}

int wifi_rssi(void)
{
    wifi_ap_record_t ap;
    return s_connected && esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
}

void wifi_stop(void)
{
    s_want_sta = false;
    esp_wifi_stop();
}

bool wifi_sync_time(int timeout_ms)
{
    if (!s_sntp_started) {
        esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        if (esp_netif_sntp_init(&cfg) != ESP_OK) {
            return false;
        }
        s_sntp_started = true;
    }
    esp_err_t err = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(timeout_ms));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "time not synced yet");
        return false;
    }
    return true;
}
