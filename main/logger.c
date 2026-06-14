#include "logger.h"
#include "sdcard.h"
#include "rtc.h"
#include "victron_ble.h"
#include "temperature.h"
#include "analog.h"
#include "heat_ctrl.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"

#define CSV_PERIOD_MS  10000
#define EVENTS_PATH    SD_MOUNT_POINT "/events.txt"

static const char *TAG = "logger";

static const char *CSV_HEADER =
    "timestamp,mppt_state,pv_w,mppt_vbat_v,mppt_ibat_a,yield_wh,"
    "shunt_v,shunt_a,soc_pct,consumed_ah,tank_c,mosfet_c,"
    "vbat_mv,current_ma,heater_pct,mode\n";

static SemaphoreHandle_t io_lock;

/* fsync + close so both data and the FAT directory entry hit the card before
 * we return — bounds data loss on sudden power-off to the in-flight record. */
static void commit_and_close(FILE *f)
{
    fflush(f);
    fsync(fileno(f));
    fclose(f);
}

static void csv_write_row(void)
{
    if (!sdcard_mounted()) {
        return;
    }

    char month[8];

    rtc_month_str(month, sizeof(month));

    char path[48];

    snprintf(path, sizeof(path), SD_MOUNT_POINT "/%s.csv", month);

    /* Header only when the monthly file is first created. */
    bool exists = (access(path, F_OK) == 0);

    xSemaphoreTake(io_lock, portMAX_DELAY);

    FILE *f = fopen(path, "a");

    if (!f) {
        xSemaphoreGive(io_lock);
        ESP_LOGW(TAG, "open %s failed", path);
        return;
    }
    if (!exists) {
        fputs(CSV_HEADER, f);
    }

    char ts[24];

    rtc_now_str(ts, sizeof(ts));

    const struct victron_solar   *sol = victron_get_solar();
    const struct victron_battery *bat = victron_get_battery();
    const struct temperature_reading *tank = temperature_get_tank();
    const struct temperature_reading *mosf = temperature_get_mosfet();

    struct heat_ctrl_status st;

    heat_ctrl_get_status(&st);

    int32_t cur_ma = analog_current_ma();

    fprintf(f,
            "%s,%s,%u,%d.%02d,%d.%01d,%u,"
            "%d.%02d,%" PRId32 ".%03d,%u.%01u,%" PRIu32 ".%01" PRIu32 ",",
            ts,
            sol->valid ? victron_solar_state_str(sol->state) : "",
            sol->valid ? sol->pv_power : 0,
            sol->bat_voltage / 100, abs(sol->bat_voltage) % 100,
            sol->bat_current / 10, abs(sol->bat_current) % 10,
            sol->valid ? sol->yield_today : 0,
            bat->voltage / 100, abs(bat->voltage) % 100,
            bat->current / 1000, abs(bat->current) % 1000,
            bat->soc / 10, bat->soc % 10,
            bat->consumed_ah / 10, bat->consumed_ah % 10);

    fprintf(f,
            "%" PRId32 ".%03d,%" PRId32 ".%03d,%" PRId32 ",%" PRId32 ",%u,%s\n",
            tank->valid ? tank->milli_c / 1000 : 0,
            tank->valid ? abs(tank->milli_c) % 1000 : 0,
            mosf->valid ? mosf->milli_c / 1000 : 0,
            mosf->valid ? abs(mosf->milli_c) % 1000 : 0,
            st.vbat_mv == INT32_MIN ? 0 : st.vbat_mv,
            cur_ma == INT32_MIN ? 0 : cur_ma,
            st.pct,
            st.mode == HC_FORCED ? "forced" : "auto");

    commit_and_close(f);
    xSemaphoreGive(io_lock);
}

void logger_event(const char *fmt, ...)
{
    char msg[160];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    char ts[24];

    rtc_now_str(ts, sizeof(ts));

    printf("[event %s] %s\n", ts, msg);

    if (!sdcard_mounted() || !io_lock) {
        return;
    }

    xSemaphoreTake(io_lock, portMAX_DELAY);

    FILE *f = fopen(EVENTS_PATH, "a");

    if (f) {
        fprintf(f, "%s  %s\n", ts, msg);
        commit_and_close(f);
    }
    xSemaphoreGive(io_lock);
}

static void csv_task(void *arg)
{
    for (;;) {
        csv_write_row();
        vTaskDelay(pdMS_TO_TICKS(CSV_PERIOD_MS));
    }
}

int logger_init(void)
{
    io_lock = xSemaphoreCreateMutex();
    if (!io_lock) {
        return -1;
    }
    xTaskCreate(csv_task, "csv_log", 4096, NULL, 4, NULL);
    return 0;
}
