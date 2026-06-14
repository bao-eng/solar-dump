#include "heat_ctrl.h"
#include "heat_settings.h"
#include "heater.h"
#include "temperature.h"
#include "victron_ble.h"
#include "analog.h"
#include "logger.h"
#include "status_led.h"

#include <inttypes.h>
#include <stdlib.h>
#include <time.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "heat_ctrl";

#define HC_TICK_MS            1000
#define HC_FIRST_DELAY_MS     5000
#define HC_STALE_MS           30000
#define HC_TANK_HARD_MAX_MC   85000
#define HC_HEADROOM_MA        100
#define HC_STEP               1
#define HC_LOG_EVERY_N        5
/* A wall-clock year below this means the RTC/system clock was never set (it
 * defaults to the 1970 epoch). The firmware is built in 2026, so a real clock
 * can't read earlier than that. */
#define HC_CLOCK_SET_MIN_YEAR 2026

/* --- shared state (guarded by `lock`) ----------------------------------- */
static SemaphoreHandle_t lock;

static enum hc_mode mode = HC_AUTO;
static uint8_t  pct;
static bool     overtemp;          /* MOSFET over-temp latch */
static bool     thermostat_on;     /* auto-mode bang-bang latch */

static int64_t  forced_end_ms;
static int32_t  forced_target_mc;

/* cached last sensor snapshot for status reporting */
static struct heat_ctrl_status snap;

static bool     periodic_log_enabled;
static uint32_t log_counter;
static int64_t  last_shunt_consumed_ts = -1;
static int      last_sched_yday = -1;   /* day-of-year of last schedule trigger */
static volatile bool inhibited;          /* hold heater off (e.g. during OTA) */

static inline int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static uint8_t step_down(uint8_t cur, uint8_t s)
{
    return (cur > s) ? (cur - s) : 0;
}

static uint8_t step_up(uint8_t cur, uint8_t s)
{
    uint16_t v = (uint16_t)cur + s;

    return (v > 100) ? 100 : (uint8_t)v;
}

/* Battery voltage in mV: prefer fresh SmartShunt reading, fall back to ADC. */
static int32_t resolve_vbat_mv(const struct victron_battery *batt, int64_t now)
{
    if (batt->valid && (now - batt->timestamp_ms) <= HC_STALE_MS &&
            batt->voltage != 0) {
        return batt->voltage * 10;   /* 0.01 V -> mV */
    }
    return analog_vbat_mv();
}

/* Solar-surplus regulator + thermostat. Returns the duty the auto controller
 * wants this tick. */
static uint8_t auto_tick(const struct temperature_reading *tank,
                         const struct victron_battery *batt, int64_t now)
{
    bool tank_fresh = tank->valid && (now - tank->timestamp_ms) <= HC_STALE_MS;
    bool shunt_fresh = batt->valid && (now - batt->timestamp_ms) <= HC_STALE_MS;

    if (!tank_fresh) {
        return 0;
    }
    if (tank->milli_c >= HC_TANK_HARD_MAX_MC) {
        return 0;
    }
    if (!shunt_fresh) {
        return 0;
    }

    int32_t t_on = heat_settings_get_t_on();
    int32_t t_off = heat_settings_get_t_off();

    if (thermostat_on && tank->milli_c >= t_off) {
        thermostat_on = false;
    } else if (!thermostat_on && tank->milli_c < t_on) {
        thermostat_on = true;
    }

    if (!thermostat_on) {
        return 0;
    }

    int32_t i_ma = batt->current;
    bool shunt_is_new = (batt->timestamp_ms != last_shunt_consumed_ts);
    uint8_t next;

    if (i_ma < HC_HEADROOM_MA) {
        next = step_down(pct, HC_STEP);
    } else if (shunt_is_new) {
        next = step_up(pct, HC_STEP);
    } else {
        next = pct;
    }
    last_shunt_consumed_ts = batt->timestamp_ms;
    return next;
}

static void stop_forced_locked(const char *reason)
{
    if (mode == HC_FORCED) {
        mode = HC_AUTO;
        pct = 0;            /* let the auto regulator ramp from zero */
        logger_event("forced heating stopped: %s", reason);
    }
}

static void tick(void)
{
    const struct temperature_reading *tank = temperature_get_tank();
    const struct temperature_reading *mosf = temperature_get_mosfet();
    const struct victron_battery     *batt = victron_get_battery();
    int64_t now = now_ms();

    xSemaphoreTake(lock, portMAX_DELAY);

    /* --- MOSFET over-temp latch (highest priority) --- */
    bool mosf_fresh = mosf->valid && (now - mosf->timestamp_ms) <= HC_STALE_MS;

    if (mosf_fresh) {
        int32_t off = heat_settings_get_mosfet_off_mc();
        int32_t on = heat_settings_get_mosfet_on_mc();

        if (!overtemp && mosf->milli_c >= off) {
            overtemp = true;
            logger_event("MOSFET overheat %" PRId32 ".%03d C -> off",
                         mosf->milli_c / 1000, abs(mosf->milli_c) % 1000);
        } else if (overtemp && mosf->milli_c <= on) {
            overtemp = false;
            logger_event("MOSFET cooled %" PRId32 ".%03d C -> resume",
                         mosf->milli_c / 1000, abs(mosf->milli_c) % 1000);
        }
    }

    int32_t vbat_mv = resolve_vbat_mv(batt, now);
    uint8_t desired;

    if (mode == HC_FORCED) {
        int32_t min_mv = heat_settings_get_min_batt_mv();
        bool tank_fresh = tank->valid &&
                          (now - tank->timestamp_ms) <= HC_STALE_MS;

        if (vbat_mv != INT32_MIN && vbat_mv < min_mv) {
            stop_forced_locked("battery below minimum");
        } else if (tank_fresh && tank->milli_c >= forced_target_mc) {
            stop_forced_locked("target temperature reached");
        } else if (now >= forced_end_ms) {
            stop_forced_locked("time elapsed");
        }
    }

    if (mode == HC_FORCED) {
        desired = 100;
    } else {
        desired = auto_tick(tank, batt, now);
    }

    if (overtemp || inhibited) {
        desired = 0;
    }

    pct = desired;

    /* refresh status snapshot */
    snap.mode = mode;
    snap.pct = pct;
    snap.overtemp = overtemp;
    snap.tank_valid = tank->valid;
    snap.tank_mc = tank->milli_c;
    snap.tank_age_ms = tank->valid ? (now - tank->timestamp_ms) : -1;
    snap.mosfet_valid = mosf->valid;
    snap.mosfet_mc = mosf->milli_c;
    snap.mosfet_age_ms = mosf->valid ? (now - mosf->timestamp_ms) : -1;
    snap.shunt_valid = batt->valid;
    snap.shunt_ma = batt->current;
    snap.shunt_age_ms = batt->valid ? (now - batt->timestamp_ms) : -1;
    snap.vbat_mv = vbat_mv;
    snap.forced_target_mc = forced_target_mc;
    snap.forced_remaining_s = (mode == HC_FORCED && forced_end_ms > now)
                              ? (int32_t)((forced_end_ms - now) / 1000)
                              : 0;

    xSemaphoreGive(lock);

    heater_set_percent(pct);

    /* Drive the onboard status LED: red on a safety/sensor fault, yellow
     * while heating, green otherwise. */
    bool tank_fresh = tank->valid && (now - tank->timestamp_ms) <= HC_STALE_MS;

    if (overtemp || !tank_fresh) {
        status_led_set_state(LED_ERROR);
    } else if (pct > 0) {
        status_led_set_state(LED_HEATING);
    } else {
        status_led_set_state(LED_HEALTHY);
    }

    /* Daily forced-heating schedule: when enabled, kick off a forced cycle
     * (stored defaults, 30 min / 45 C whichever first) once when the wall clock
     * reaches the configured HH:MM. The yday guard ensures one trigger per day. */
    if (heat_settings_get_sched_enabled() && mode != HC_FORCED && !inhibited) {
        time_t t = time(NULL);
        struct tm lt;

        localtime_r(&t, &lt);
        if (lt.tm_year + 1900 >= HC_CLOCK_SET_MIN_YEAR &&
                lt.tm_hour == heat_settings_get_sched_hour() &&
                lt.tm_min == heat_settings_get_sched_min() &&
                lt.tm_yday != last_sched_yday) {
            last_sched_yday = lt.tm_yday;
            logger_event("scheduled forced heating (%02d:%02d)",
                         lt.tm_hour, lt.tm_min);
            heat_ctrl_force_start(0, 0);   /* 0,0 -> stored defaults */
        }
    }

    if (periodic_log_enabled && ++log_counter >= HC_LOG_EVERY_N) {
        log_counter = 0;
        const struct victron_solar *sol = victron_get_solar();

        printf("mode=%s pct=%u%% tank=%" PRId32 ".%03dC mosfet=%" PRId32
               ".%03dC shunt=%" PRId32 "mA pv=%uW\n",
               mode == HC_FORCED ? "forced" : "auto", pct,
               tank->milli_c / 1000, abs(tank->milli_c) % 1000,
               mosf->milli_c / 1000, abs(mosf->milli_c) % 1000,
               batt->valid ? batt->current : 0,
               sol->valid ? sol->pv_power : 0);
    }
}

static void ctrl_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(HC_FIRST_DELAY_MS));
    for (;;) {
        tick();
        vTaskDelay(pdMS_TO_TICKS(HC_TICK_MS));
    }
}

int heat_ctrl_force_start(int32_t minutes, int32_t target_mc)
{
    if (minutes <= 0) {
        minutes = heat_settings_get_forced_minutes();
    }
    if (target_mc <= 0) {
        target_mc = heat_settings_get_forced_target_mc();
    }

    xSemaphoreTake(lock, portMAX_DELAY);
    mode = HC_FORCED;
    forced_target_mc = target_mc;
    forced_end_ms = now_ms() + (int64_t)minutes * 60000;
    xSemaphoreGive(lock);

    logger_event("forced heating started: %d min, target %" PRId32 ".%01d C",
                 (int)minutes, target_mc / 1000, abs(target_mc) % 1000 / 100);
    return 0;
}

void heat_ctrl_force_stop(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    stop_forced_locked("manual stop");
    xSemaphoreGive(lock);
}

void heat_ctrl_set_inhibit(bool on)
{
    inhibited = on;
    if (on) {
        heater_set_percent(0);   /* off immediately, don't wait for next tick */
        logger_event("heating inhibited (OTA)");
    }
}

void heat_ctrl_get_status(struct heat_ctrl_status *out)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    *out = snap;
    xSemaphoreGive(lock);
}

void heat_ctrl_log_set(bool on)
{
    periodic_log_enabled = on;
    log_counter = 0;
}

bool heat_ctrl_log_get(void)
{
    return periodic_log_enabled;
}

int heat_ctrl_init(void)
{
    lock = xSemaphoreCreateMutex();
    if (!lock) {
        return -1;
    }

    mode = HC_AUTO;
    pct = 0;
    forced_target_mc = heat_settings_get_forced_target_mc();
    heater_set_percent(0);

    /* Priority 6: above the web server (5), logging (4) and LED (3) so the
     * safety loop and PWM update always run on time, even during OTA/downloads.
     * Well below the networking stacks (18+) so the radio is unaffected. */
    xTaskCreate(ctrl_task, "heat_ctrl", 4096, NULL, 6, NULL);
    ESP_LOGI(TAG, "control task started");
    return 0;
}
