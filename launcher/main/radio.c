#include "radio.h"
#include <string.h>
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"

static const char *TAG = "wifi";
static void (*tell)(int);
static volatile int reason;
static volatile bool wanted;

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == WIFI_EVENT_STA_DISCONNECTED) {
        reason = ((wifi_event_sta_disconnected_t *)data)->reason;
        ESP_LOGI(TAG, "disconnected, reason %d", reason);
        if (wanted && reason != WIFI_REASON_ASSOC_LEAVE) tell(RADIO_DOWN); // that one is ourselves leaving another network
    }
    if (id == WIFI_EVENT_SCAN_DONE) tell(RADIO_SCANNED);
}
static void on_ip(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == IP_EVENT_STA_GOT_IP && wanted) tell(RADIO_UP);
    if (id == IP_EVENT_STA_LOST_IP && wanted) { reason = 0; tell(RADIO_DOWN); }
}
esp_err_t radio_init(void (*on_event)(int))
{
    tell = on_event;
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "events");
    esp_netif_t *netif = esp_netif_create_default_wifi_sta();
    if (!netif) return ESP_ERR_NO_MEM;
    esp_netif_set_hostname(netif, "glass-launcher");
    const wifi_init_config_t c = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&c), TAG, "driver");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "storage");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, 0), TAG, "handler");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, on_ip, 0), TAG, "handler");
    return esp_wifi_set_mode(WIFI_MODE_STA);
}
esp_err_t radio_power(bool on)
{
    wanted = false;
    if (!on) return esp_wifi_stop();
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");
    return esp_wifi_set_ps(WIFI_PS_MIN_MODEM); // the radio sleeps between beacons
}
esp_err_t radio_join(const char *ssid, const char *password)
{
    wifi_config_t c = { .sta = { .scan_method = WIFI_ALL_CHANNEL_SCAN, .sort_method = WIFI_CONNECT_AP_BY_SIGNAL, .sae_pwe_h2e = WPA3_SAE_PWE_BOTH, .pmf_cfg.capable = true } };
    c.sta.threshold.authmode = password[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    memcpy(c.sta.ssid, ssid, strnlen(ssid, 32));
    memcpy(c.sta.password, password, strnlen(password, 64));
    wanted = false;
    esp_wifi_disconnect();
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &c), TAG, "config");
    wanted = true;
    reason = 0;
    return esp_wifi_connect();
}
void radio_leave(void) { wanted = false; esp_wifi_disconnect(); }
esp_err_t radio_scan(void) { return esp_wifi_scan_start(&(wifi_scan_config_t){ .show_hidden = false }, false); }
int radio_networks(ap_t *out, int max)
{
    int n = 0;
    wifi_ap_record_t r;
    while (esp_wifi_scan_get_ap_record(&r) == ESP_OK) { // one at a time, strongest first
        if (!r.ssid[0]) continue;
        bool have = false;
        for (int i = 0; i < n; i++) have |= !strcmp(out[i].ssid, (const char *)r.ssid);
        if (have || n == max) continue;
        strlcpy(out[n].ssid, (const char *)r.ssid, sizeof out[n].ssid);
        out[n].rssi = r.rssi;
        out[n++].open = r.authmode == WIFI_AUTH_OPEN || r.authmode == WIFI_AUTH_OWE;
    }
    esp_wifi_clear_ap_list();
    return n;
}
int radio_problem(void)
{
    switch (reason) {
    case WIFI_REASON_AUTH_FAIL: case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT: case WIFI_REASON_HANDSHAKE_TIMEOUT: case WIFI_REASON_MIC_FAILURE: return NET_BAD_PASSWORD;
    case WIFI_REASON_NO_AP_FOUND: case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY: case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD: case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD: return NET_NOT_FOUND;
    }
    return NET_FAILED;
}
