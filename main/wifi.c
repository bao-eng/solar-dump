#include "wifi.h"
#include "logger.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "nvs.h"

#define NVS_NS          "wifi"
#define WIFI_MAX_RETRY  5

static const char *TAG = "wifi";

static esp_netif_t *sta_netif;
static bool connected;
static bool started;
static int retry_count;
static char cur_ip[16] = "0.0.0.0";
static char cur_ssid[33];

static void on_wifi_event(void *arg, esp_event_base_t base, int32_t id,
                          void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        connected = false;
        strcpy(cur_ip, "0.0.0.0");
        if (retry_count < WIFI_MAX_RETRY) {
            retry_count++;
            esp_wifi_connect();
        } else {
            ESP_LOGW(TAG, "connect failed after %d retries",
                     WIFI_MAX_RETRY);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *evt = data;

        retry_count = 0;
        connected = true;
        esp_ip4addr_ntoa(&evt->ip_info.ip, cur_ip, sizeof(cur_ip));
        ESP_LOGI(TAG, "got IP %s", cur_ip);
        logger_event("wifi connected: %s (%s)", cur_ssid, cur_ip);
    }
}

bool wifi_is_connected(void)
{
    return connected;
}

void wifi_get_ip(char *buf, size_t len)
{
    strlcpy(buf, cur_ip, len);
}

void wifi_get_ssid(char *buf, size_t len)
{
    strlcpy(buf, cur_ssid, len);
}

static int load_credentials(char *ssid, size_t ssid_n, char *pass, size_t pass_n)
{
    nvs_handle_t h;

    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return -1;
    }
    int rc = -1;
    size_t sn = ssid_n;
    size_t pn = pass_n;

    if (nvs_get_str(h, "ssid", ssid, &sn) == ESP_OK &&
            nvs_get_str(h, "pass", pass, &pn) == ESP_OK && ssid[0]) {
        rc = 0;
    }
    nvs_close(h);
    return rc;
}

static int apply_and_connect(const char *ssid, const char *pass)
{
    wifi_config_t cfg = {0};

    strlcpy((char *)cfg.sta.ssid, ssid, sizeof(cfg.sta.ssid));
    strlcpy((char *)cfg.sta.password, pass, sizeof(cfg.sta.password));
    cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;

    strlcpy(cur_ssid, ssid, sizeof(cur_ssid));
    retry_count = 0;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &cfg));

    if (!started) {
        started = true;
        return esp_wifi_start();   /* STA_START handler calls connect */
    }

    /* Already running: re-associate with the new config. */
    esp_wifi_disconnect();
    return esp_wifi_connect();
}

int wifi_set_credentials(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);

    if (err != ESP_OK) {
        return err;
    }
    nvs_set_str(h, "ssid", ssid);
    nvs_set_str(h, "pass", pass);
    err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) {
        return err;
    }
    return apply_and_connect(ssid, pass);
}

int wifi_connect(void)
{
    char ssid[33];
    char pass[65];

    if (load_credentials(ssid, sizeof(ssid), pass, sizeof(pass)) != 0) {
        return -1;
    }
    return apply_and_connect(ssid, pass);
}

int wifi_init(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    sta_netif = esp_netif_create_default_wifi_sta();

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();

    ESP_ERROR_CHECK(esp_wifi_init(&init_cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
                        WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi_event, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
                        IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi_event, NULL, NULL));

    /* Storage in RAM; we persist credentials ourselves in the wifi NVS ns. */
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    char ssid[33];
    char pass[65];

    if (load_credentials(ssid, sizeof(ssid), pass, sizeof(pass)) == 0) {
        ESP_LOGI(TAG, "connecting to stored SSID '%s'", ssid);
        apply_and_connect(ssid, pass);
    } else {
        ESP_LOGI(TAG, "no stored credentials; use 'wifi set' on console");
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_start());
        started = true;
    }
    return 0;
}
