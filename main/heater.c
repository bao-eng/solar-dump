#include "heater.h"
#include "board.h"

#include "driver/ledc.h"
#include "esp_log.h"

#define LEDC_MODE       LEDC_LOW_SPEED_MODE
#define LEDC_TIMER      LEDC_TIMER_0
#define LEDC_CHANNEL    LEDC_CHANNEL_0
#define LEDC_RES        LEDC_TIMER_13_BIT      /* 0..8192 -> 8192 = 100 % */
#define LEDC_FULL       8192
#define LEDC_FREQ_HZ    1000                   /* 1 kHz */

static const char *TAG = "heater";
static uint8_t current_pct;

uint8_t heater_get_percent(void)
{
    return current_pct;
}

int heater_set_percent(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }

    uint32_t duty = ((uint32_t)LEDC_FULL * percent) / 100;
    esp_err_t err = ledc_set_duty(LEDC_MODE, LEDC_CHANNEL, duty);

    if (err == ESP_OK) {
        err = ledc_update_duty(LEDC_MODE, LEDC_CHANNEL);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "set_duty failed: %s", esp_err_to_name(err));
        return err;
    }

    current_pct = percent;
    return ESP_OK;
}

int heater_init(void)
{
    ledc_timer_config_t tcfg = {
        .speed_mode      = LEDC_MODE,
        .timer_num       = LEDC_TIMER,
        .duty_resolution = LEDC_RES,
        .freq_hz         = LEDC_FREQ_HZ,
        .clk_cfg         = LEDC_AUTO_CLK,
    };
    esp_err_t err = ledc_timer_config(&tcfg);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "timer_config: %s", esp_err_to_name(err));
        return err;
    }

    ledc_channel_config_t ccfg = {
        .gpio_num   = BOARD_HEATER_GPIO,
        .speed_mode = LEDC_MODE,
        .channel    = LEDC_CHANNEL,
        .timer_sel  = LEDC_TIMER,
        .duty       = 0,            /* off at boot */
        .hpoint     = 0,
    };

    err = ledc_channel_config(&ccfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "channel_config: %s", esp_err_to_name(err));
        return err;
    }

    return heater_set_percent(0);
}
