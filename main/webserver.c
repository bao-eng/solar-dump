#include "webserver.h"
#include "victron_ble.h"
#include "victron_settings.h"
#include "temperature.h"
#include "heat_ctrl.h"
#include "heat_settings.h"
#include "analog.h"
#include "rtc.h"
#include "sdcard.h"
#include "wifi.h"
#include "ota.h"
#include "logger.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "cJSON.h"

static const char *TAG = "web";
static httpd_handle_t server;

extern const char dashboard_html[];   /* defined at bottom of file */

/* --- helpers ------------------------------------------------------------ */

static bool query_int(httpd_req_t *req, const char *key, int *out)
{
    size_t qlen = httpd_req_get_url_query_len(req) + 1;

    if (qlen <= 1) {
        return false;
    }
    char *q = malloc(qlen);

    if (!q) {
        return false;
    }
    bool found = false;

    if (httpd_req_get_url_query_str(req, q, qlen) == ESP_OK) {
        char val[32];

        if (httpd_query_key_value(q, key, val, sizeof(val)) == ESP_OK) {
            *out = atoi(val);
            found = true;
        }
    }
    free(q);
    return found;
}

static bool query_str(httpd_req_t *req, const char *key, char *out, size_t n)
{
    size_t qlen = httpd_req_get_url_query_len(req) + 1;

    if (qlen <= 1) {
        return false;
    }
    char *q = malloc(qlen);

    if (!q) {
        return false;
    }
    bool found = false;

    if (httpd_req_get_url_query_str(req, q, qlen) == ESP_OK) {
        if (httpd_query_key_value(q, key, out, n) == ESP_OK) {
            found = true;
        }
    }
    free(q);
    return found;
}

static int hex_to_bytes(const char *hex, uint8_t *out, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        char buf[3] = { hex[i * 2], hex[i * 2 + 1], '\0' };
        char *end;
        unsigned long v = strtoul(buf, &end, 16);

        if (*end != '\0') {
            return -1;
        }
        out[i] = (uint8_t)v;
    }
    return 0;
}

/* --- GET / --------------------------------------------------------------- */

static esp_err_t root_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_sendstr(req, dashboard_html);
}

/* --- GET /api/status ----------------------------------------------------- */

static esp_err_t status_get(httpd_req_t *req)
{
    struct heat_ctrl_status s;

    heat_ctrl_get_status(&s);

    const struct victron_solar *sol = victron_get_solar();
    const struct victron_battery *bat = victron_get_battery();

    cJSON *root = cJSON_CreateObject();
    char ts[24];

    rtc_now_str(ts, sizeof(ts));
    cJSON_AddStringToObject(root, "time", ts);
    cJSON_AddStringToObject(root, "fw_version", esp_app_get_description()->version);
    cJSON_AddStringToObject(root, "mode", s.mode == HC_FORCED ? "forced" : "auto");
    cJSON_AddNumberToObject(root, "heater_pct", s.pct);
    cJSON_AddBoolToObject(root, "overtemp", s.overtemp);
    cJSON_AddNumberToObject(root, "forced_remaining_s", s.forced_remaining_s);
    cJSON_AddNumberToObject(root, "forced_target_c", s.forced_target_mc / 1000.0);

    cJSON_AddBoolToObject(root, "tank_valid", s.tank_valid);
    cJSON_AddNumberToObject(root, "tank_c", s.tank_mc / 1000.0);
    cJSON_AddBoolToObject(root, "mosfet_valid", s.mosfet_valid);
    cJSON_AddNumberToObject(root, "mosfet_c", s.mosfet_mc / 1000.0);

    cJSON_AddNumberToObject(root, "vbat_mv", s.vbat_mv == INT32_MIN ? 0 : s.vbat_mv);
    int32_t cur = analog_current_ma();

    cJSON_AddNumberToObject(root, "current_ma", cur == INT32_MIN ? 0 : cur);

    cJSON *mppt = cJSON_AddObjectToObject(root, "mppt");

    cJSON_AddBoolToObject(mppt, "valid", sol->valid);
    cJSON_AddStringToObject(mppt, "state", victron_solar_state_str(sol->state));
    cJSON_AddNumberToObject(mppt, "pv_w", sol->pv_power);
    cJSON_AddNumberToObject(mppt, "bat_v", sol->bat_voltage / 100.0);
    cJSON_AddNumberToObject(mppt, "yield_wh", sol->yield_today);

    cJSON *shunt = cJSON_AddObjectToObject(root, "shunt");

    cJSON_AddBoolToObject(shunt, "valid", bat->valid);
    cJSON_AddNumberToObject(shunt, "v", bat->voltage / 100.0);
    cJSON_AddNumberToObject(shunt, "a", bat->current / 1000.0);
    cJSON_AddNumberToObject(shunt, "soc", bat->soc / 10.0);
    cJSON_AddNumberToObject(shunt, "consumed_ah", bat->consumed_ah / 10.0);

    cJSON *wf = cJSON_AddObjectToObject(root, "wifi");
    char ip[16], ssid[33];

    wifi_get_ip(ip, sizeof(ip));
    wifi_get_ssid(ssid, sizeof(ssid));
    cJSON_AddBoolToObject(wf, "connected", wifi_is_connected());
    cJSON_AddStringToObject(wf, "ip", ip);
    cJSON_AddStringToObject(wf, "ssid", ssid);

    cJSON *sd = cJSON_AddObjectToObject(root, "sd");
    uint32_t total = 0, freemb = 0;

    sdcard_usage(&total, &freemb);
    cJSON_AddBoolToObject(sd, "mounted", sdcard_mounted());
    cJSON_AddNumberToObject(sd, "free_mb", freemb);
    cJSON_AddNumberToObject(sd, "total_mb", total);

    char *out = cJSON_PrintUnformatted(root);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, out);

    cJSON_free(out);
    cJSON_Delete(root);
    return ESP_OK;
}

/* --- GET /api/settings --------------------------------------------------- */

static esp_err_t settings_get(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();

    cJSON_AddNumberToObject(root, "t_on", heat_settings_get_t_on() / 1000.0);
    cJSON_AddNumberToObject(root, "t_off", heat_settings_get_t_off() / 1000.0);
    cJSON_AddNumberToObject(root, "forced_minutes",
                            heat_settings_get_forced_minutes());
    cJSON_AddNumberToObject(root, "forced_target_c",
                            heat_settings_get_forced_target_mc() / 1000.0);
    cJSON_AddNumberToObject(root, "min_batt_mv",
                            heat_settings_get_min_batt_mv());
    cJSON_AddNumberToObject(root, "mosfet_off_c",
                            heat_settings_get_mosfet_off_mc() / 1000.0);
    cJSON_AddNumberToObject(root, "mosfet_on_c",
                            heat_settings_get_mosfet_on_mc() / 1000.0);
    cJSON_AddBoolToObject(root, "sched_enabled",
                          heat_settings_get_sched_enabled());
    char sched_at[6];

    snprintf(sched_at, sizeof(sched_at), "%02d:%02d",
             (int)heat_settings_get_sched_hour(),
             (int)heat_settings_get_sched_min());
    cJSON_AddStringToObject(root, "sched_at", sched_at);

    for (int i = 0; i < VICTRON_DEV_COUNT; i++) {
        const struct victron_dev_cfg *cfg = victron_settings_get(i);
        char k[24];

        snprintf(k, sizeof(k), "%s_key_set", victron_dev_name(i));
        cJSON_AddBoolToObject(root, k, cfg->key_set);
        snprintf(k, sizeof(k), "%s_mac_set", victron_dev_name(i));
        cJSON_AddBoolToObject(root, k, cfg->addr_set);
    }

    char *out = cJSON_PrintUnformatted(root);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, out);
    cJSON_free(out);
    cJSON_Delete(root);
    return ESP_OK;
}

/* --- POST /api/settings (query params) ----------------------------------- */

static esp_err_t settings_post(httpd_req_t *req)
{
    int v;
    char buf[40];

    if (query_int(req, "t_on", &v)) {
        heat_settings_set_t_on(v * 1000);
    }
    if (query_int(req, "t_off", &v)) {
        heat_settings_set_t_off(v * 1000);
    }
    if (query_int(req, "forced_minutes", &v)) {
        heat_settings_set_forced_minutes(v);
    }
    if (query_int(req, "forced_target_c", &v)) {
        heat_settings_set_forced_target_mc(v * 1000);
    }
    if (query_int(req, "min_batt_mv", &v)) {
        heat_settings_set_min_batt_mv(v);
    }
    if (query_int(req, "mosfet_off_c", &v)) {
        heat_settings_set_mosfet_off_mc(v * 1000);
    }
    if (query_int(req, "mosfet_on_c", &v)) {
        heat_settings_set_mosfet_on_mc(v * 1000);
    }
    if (query_int(req, "sched_enabled", &v)) {
        heat_settings_set_sched_enabled(v);
    }
    if (query_str(req, "sched_at", buf, sizeof(buf))) {
        int hh, mm;

        if (sscanf(buf, "%d:%d", &hh, &mm) == 2) {
            heat_settings_set_sched_time(hh, mm);
        }
    }

    /* Victron MAC/key: ?dev=mppt&mac=aabb..&key=00.. */
    if (query_str(req, "dev", buf, sizeof(buf))) {
        enum victron_dev dev = strcmp(buf, "shunt") == 0
                               ? VICTRON_DEV_SHUNT
                               : VICTRON_DEV_MPPT;

        if (query_str(req, "mac", buf, sizeof(buf)) && strlen(buf) == 12) {
            uint8_t mac[6];

            if (hex_to_bytes(buf, mac, 6) == 0) {
                victron_settings_save_addr(dev, mac);
            }
        }
        if (query_str(req, "key", buf, sizeof(buf)) && strlen(buf) == 32) {
            uint8_t key[VICTRON_KEY_LEN];

            if (hex_to_bytes(buf, key, VICTRON_KEY_LEN) == 0) {
                victron_settings_save_key(dev, key);
            }
        }
    }

    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

/* --- POST /api/time (set the RTC from the browser) ----------------------- */
/* Wall-clock components are sent as separate integer params (no URL-encoded
 * separators) and stored as-is, matching the `rtc set` console semantics. */

static esp_err_t time_post(httpd_req_t *req)
{
    int y, mo, d, h, mi, s = 0;

    if (!query_int(req, "y", &y) || !query_int(req, "mo", &mo) ||
            !query_int(req, "d", &d) || !query_int(req, "h", &h) ||
            !query_int(req, "mi", &mi)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing y/mo/d/h/mi");
        return ESP_FAIL;
    }
    query_int(req, "s", &s);   /* seconds optional */

    struct tm tm = {
        .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d,
        .tm_hour = h, .tm_min = mi, .tm_sec = s, .tm_isdst = -1,
    };
    time_t t = mktime(&tm);

    localtime_r(&t, &tm);      /* normalise (weekday etc.) */
    rtc_set(&tm);              /* sets system clock; chip persistence best-effort */
    logger_event("clock set via web: %04d-%02d-%02d %02d:%02d:%02d",
                 y, mo, d, h, mi, s);
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

/* --- POST /api/force/start , /api/force/stop ----------------------------- */

static esp_err_t force_start_post(httpd_req_t *req)
{
    int minutes = 0, temp_c = 0;

    query_int(req, "minutes", &minutes);
    query_int(req, "temp", &temp_c);
    heat_ctrl_force_start(minutes, temp_c * 1000);
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

static esp_err_t force_stop_post(httpd_req_t *req)
{
    heat_ctrl_force_stop();
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

/* --- POST /api/firmware (raw body = .bin) -------------------------------- */

static void reboot_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
}

static esp_err_t firmware_post(httpd_req_t *req)
{
    /* Drop the heater load for the duration of the flash: avoids a 25 A draw
     * sagging the rail during flash writes, and never reboots with the MOSFET
     * driven. Re-enabled on any failure path (those don't reboot). */
    heat_ctrl_set_inhibit(true);

    if (ota_begin() != 0) {
        heat_ctrl_set_inhibit(false);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                            "OTA begin failed");
        return ESP_FAIL;
    }

    char buf[1024];
    int remaining = req->content_len;

    while (remaining > 0) {
        int got = httpd_req_recv(req, buf,
                                 remaining < sizeof(buf) ? remaining
                                 : sizeof(buf));

        if (got <= 0) {
            if (got == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            ota_abort();
            heat_ctrl_set_inhibit(false);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                "recv failed");
            return ESP_FAIL;
        }
        if (ota_write(buf, got) != 0) {
            heat_ctrl_set_inhibit(false);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                "write failed");
            return ESP_FAIL;
        }
        remaining -= got;
    }

    if (ota_end() != 0) {
        heat_ctrl_set_inhibit(false);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                            "OTA finalize failed");
        return ESP_FAIL;
    }

    httpd_resp_sendstr(req, "{\"ok\":true,\"reboot\":true}");
    xTaskCreate(reboot_task, "reboot", 2048, NULL, 5, NULL);
    return ESP_OK;
}

/* --- GET /api/logs/list -------------------------------------------------- */

static esp_err_t logs_list_get(httpd_req_t *req)
{
    cJSON *arr = cJSON_CreateArray();
    DIR *dir = opendir(SD_MOUNT_POINT);

    if (dir) {
        struct dirent *de;

        while ((de = readdir(dir)) != NULL) {
            if (de->d_name[0] == '.') {
                continue;
            }
            char path[300];

            snprintf(path, sizeof(path), "%s/%s", SD_MOUNT_POINT,
                     de->d_name);
            struct stat st;
            cJSON *o = cJSON_CreateObject();

            cJSON_AddStringToObject(o, "name", de->d_name);
            cJSON_AddNumberToObject(o, "size",
                                    stat(path, &st) == 0 ? st.st_size : 0);
            cJSON_AddItemToArray(arr, o);
        }
        closedir(dir);
    }

    char *out = cJSON_PrintUnformatted(arr);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, out);
    cJSON_free(out);
    cJSON_Delete(arr);
    return ESP_OK;
}

/* --- GET /api/logs?file=NAME --------------------------------------------- */

static esp_err_t logs_get(httpd_req_t *req)
{
    char name[64];

    if (!query_str(req, "file", name, sizeof(name)) ||
            strchr(name, '/') || strstr(name, "..")) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad file");
        return ESP_FAIL;
    }

    char path[128];

    snprintf(path, sizeof(path), "%s/%s", SD_MOUNT_POINT, name);

    FILE *f = fopen(path, "r");

    if (!f) {
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "not found");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "text/plain");
    char disp[96];

    snprintf(disp, sizeof(disp), "attachment; filename=\"%s\"", name);
    httpd_resp_set_hdr(req, "Content-Disposition", disp);

    char buf[1024];
    size_t n;

    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        if (httpd_resp_send_chunk(req, buf, n) != ESP_OK) {
            fclose(f);
            return ESP_FAIL;
        }
    }
    fclose(f);
    httpd_resp_send_chunk(req, NULL, 0);
    return ESP_OK;
}

/* --- registration -------------------------------------------------------- */

static void add(const char *uri, httpd_method_t method,
                esp_err_t (*h)(httpd_req_t *))
{
    httpd_uri_t u = { .uri = uri, .method = method, .handler = h };

    httpd_register_uri_handler(server, &u);
}

int webserver_start(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();

    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.max_uri_handlers = 16;
    cfg.stack_size = 8192;
    /* The dashboard fires several fetches at once on load; recycle the oldest
     * socket instead of refusing new connections when they pile up. */
    cfg.lru_purge_enable = true;

    if (httpd_start(&server, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed");
        return -1;
    }

    add("/", HTTP_GET, root_get);
    add("/api/status", HTTP_GET, status_get);
    add("/api/settings", HTTP_GET, settings_get);
    add("/api/settings", HTTP_POST, settings_post);
    add("/api/time", HTTP_POST, time_post);
    add("/api/force/start", HTTP_POST, force_start_post);
    add("/api/force/stop", HTTP_POST, force_stop_post);
    add("/api/firmware", HTTP_POST, firmware_post);
    add("/api/logs/list", HTTP_GET, logs_list_get);
    add("/api/logs", HTTP_GET, logs_get);

    ESP_LOGI(TAG, "HTTP server started");
    return 0;
}
