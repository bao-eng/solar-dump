#include "heat_settings.h"

#include "esp_err.h"
#include "nvs.h"

#define NVS_NS "heat"

static int32_t t_on_mc      = HEAT_T_ON_DEFAULT_MILLI_C;
static int32_t t_off_mc     = HEAT_T_OFF_DEFAULT_MILLI_C;
static int32_t forced_min   = HEAT_FORCED_MINUTES_DEFAULT;
static int32_t forced_tgt   = HEAT_FORCED_TARGET_DEFAULT_MC;
static int32_t min_batt_mv  = HEAT_MIN_BATT_MV_DEFAULT;
static int32_t mosfet_off   = HEAT_MOSFET_OFF_DEFAULT_MC;
static int32_t mosfet_on    = HEAT_MOSFET_ON_DEFAULT_MC;
static int32_t sched_en     = HEAT_SCHED_ENABLED_DEFAULT;
static int32_t sched_hour   = HEAT_SCHED_HOUR_DEFAULT;
static int32_t sched_min    = HEAT_SCHED_MIN_DEFAULT;

static int save_i32(const char *key, int32_t v)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);

    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_i32(h, key, v);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

int heat_settings_init(void)
{
    nvs_handle_t h;

    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return ESP_OK; /* defaults */
    }
    int32_t v;

    if (nvs_get_i32(h, "t_on", &v) == ESP_OK) {
        t_on_mc = v;
    }
    if (nvs_get_i32(h, "t_off", &v) == ESP_OK) {
        t_off_mc = v;
    }
    if (nvs_get_i32(h, "f_min", &v) == ESP_OK) {
        forced_min = v;
    }
    if (nvs_get_i32(h, "f_tgt", &v) == ESP_OK) {
        forced_tgt = v;
    }
    if (nvs_get_i32(h, "min_mv", &v) == ESP_OK) {
        min_batt_mv = v;
    }
    if (nvs_get_i32(h, "m_off", &v) == ESP_OK) {
        mosfet_off = v;
    }
    if (nvs_get_i32(h, "m_on", &v) == ESP_OK) {
        mosfet_on = v;
    }
    if (nvs_get_i32(h, "sch_en", &v) == ESP_OK) {
        sched_en = v;
    }
    if (nvs_get_i32(h, "sch_h", &v) == ESP_OK) {
        sched_hour = v;
    }
    if (nvs_get_i32(h, "sch_m", &v) == ESP_OK) {
        sched_min = v;
    }
    nvs_close(h);
    return ESP_OK;
}

int32_t heat_settings_get_t_on(void)
{
    return t_on_mc;
}
int32_t heat_settings_get_t_off(void)
{
    return t_off_mc;
}
int32_t heat_settings_get_forced_minutes(void)
{
    return forced_min;
}
int32_t heat_settings_get_forced_target_mc(void)
{
    return forced_tgt;
}
int32_t heat_settings_get_min_batt_mv(void)
{
    return min_batt_mv;
}
int32_t heat_settings_get_mosfet_off_mc(void)
{
    return mosfet_off;
}
int32_t heat_settings_get_mosfet_on_mc(void)
{
    return mosfet_on;
}
int32_t heat_settings_get_sched_enabled(void)
{
    return sched_en;
}
int32_t heat_settings_get_sched_hour(void)
{
    return sched_hour;
}
int32_t heat_settings_get_sched_min(void)
{
    return sched_min;
}

int heat_settings_set_t_on(int32_t milli_c)
{
    if (milli_c < 0 || milli_c > 90000) {
        return ESP_ERR_INVALID_ARG;
    }
    if (t_off_mc <= milli_c + HEAT_T_GAP_MIN_MILLI_C) {
        return ESP_ERR_INVALID_ARG;
    }
    t_on_mc = milli_c;
    return save_i32("t_on", t_on_mc);
}

int heat_settings_set_t_off(int32_t milli_c)
{
    if (milli_c < 0 || milli_c > 90000) {
        return ESP_ERR_INVALID_ARG;
    }
    if (milli_c <= t_on_mc + HEAT_T_GAP_MIN_MILLI_C) {
        return ESP_ERR_INVALID_ARG;
    }
    t_off_mc = milli_c;
    return save_i32("t_off", t_off_mc);
}

int heat_settings_set_forced_minutes(int32_t minutes)
{
    if (minutes < 1 || minutes > 1440) {
        return ESP_ERR_INVALID_ARG;
    }
    forced_min = minutes;
    return save_i32("f_min", forced_min);
}

int heat_settings_set_forced_target_mc(int32_t milli_c)
{
    if (milli_c < 0 || milli_c > 90000) {
        return ESP_ERR_INVALID_ARG;
    }
    forced_tgt = milli_c;
    return save_i32("f_tgt", forced_tgt);
}

int heat_settings_set_min_batt_mv(int32_t mv)
{
    if (mv < 0 || mv > 60000) {
        return ESP_ERR_INVALID_ARG;
    }
    min_batt_mv = mv;
    return save_i32("min_mv", min_batt_mv);
}

int heat_settings_set_mosfet_off_mc(int32_t milli_c)
{
    if (milli_c < 30000 || milli_c > 120000) {
        return ESP_ERR_INVALID_ARG;
    }
    if (milli_c <= mosfet_on) {
        return ESP_ERR_INVALID_ARG;
    }
    mosfet_off = milli_c;
    return save_i32("m_off", mosfet_off);
}

int heat_settings_set_mosfet_on_mc(int32_t milli_c)
{
    if (milli_c < 20000 || milli_c > 110000) {
        return ESP_ERR_INVALID_ARG;
    }
    if (milli_c >= mosfet_off) {
        return ESP_ERR_INVALID_ARG;
    }
    mosfet_on = milli_c;
    return save_i32("m_on", mosfet_on);
}

int heat_settings_set_sched_enabled(int32_t on)
{
    sched_en = on ? 1 : 0;
    return save_i32("sch_en", sched_en);
}

int heat_settings_set_sched_time(int32_t hour, int32_t minute)
{
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return ESP_ERR_INVALID_ARG;
    }
    sched_hour = hour;
    sched_min = minute;
    int err = save_i32("sch_h", sched_hour);

    if (err == ESP_OK) {
        err = save_i32("sch_m", sched_min);
    }
    return err;
}
