#include "analog.h"
#include "board.h"

#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"
#include "nvs.h"

#define NVS_NS         "cal"
#define ADC_SAMPLES    16

/*
 * HLSR 50-P/SP33: 3.3 V single supply, bidirectional, ratiometric. Output sits
 * at Vref = Vdd/2 = 1650 mV at 0 A and swings 9.2 mV/A (datasheet), so ±50 A is
 * only ±0.46 V around Vref — comfortably inside the 3.3 V ADC range, no divider
 * needed. The sensor is ±1 % accurate and the reading is logging-only (the heat
 * control loop uses the Victron SmartShunt), so the datasheet constants are used
 * directly with no calibration.
 */
#define CURRENT_OFFSET_MV     1650
#define CURRENT_MV_PER_A_X10  92

/* VBAT divider depends on the resistor values, so it stays calibratable.
 * Default matches a 47k (top) / 10k (bottom) divider: ratio 10/57 = 0.1754,
 * so V_bat = V_adc * 5.7 (full-scale ~17 V at the 3.0 V ADC ceiling). */
#define DEF_VBAT_SCALE_X1000  5700

static const char *TAG = "analog";

static adc_oneshot_unit_handle_t adc;
static adc_cali_handle_t cali;
static bool cali_ok;

static int32_t vbat_scale_x1000 = DEF_VBAT_SCALE_X1000;

static int32_t read_mv(adc_channel_t ch)
{
    if (!cali_ok) {
        return INT32_MIN;
    }

    int64_t acc = 0;

    for (int i = 0; i < ADC_SAMPLES; i++) {
        int raw;

        if (adc_oneshot_read(adc, ch, &raw) != ESP_OK) {
            return INT32_MIN;
        }
        int mv;

        if (adc_cali_raw_to_voltage(cali, raw, &mv) != ESP_OK) {
            return INT32_MIN;
        }
        acc += mv;
    }
    return (int32_t)(acc / ADC_SAMPLES);
}

int32_t analog_vbat_raw_mv(void)
{
    return read_mv(BOARD_ADC_VBAT_CHANNEL);
}

int32_t analog_vbat_mv(void)
{
    int32_t mv = read_mv(BOARD_ADC_VBAT_CHANNEL);

    if (mv == INT32_MIN) {
        return INT32_MIN;
    }
    return (int32_t)(((int64_t)mv * vbat_scale_x1000) / 1000);
}

int32_t analog_current_ma(void)
{
    int32_t mv = read_mv(BOARD_ADC_CURRENT_CHANNEL);

    if (mv == INT32_MIN) {
        return INT32_MIN;
    }
    /* mA = (mv - offset) / (mv_per_a) ; mv_per_a stored x10 */
    int64_t delta_mv_x10 = (int64_t)(mv - CURRENT_OFFSET_MV) * 10;

    return (int32_t)((delta_mv_x10 * 1000) / CURRENT_MV_PER_A_X10) / 10;
}

/* --- VBAT scale persistence ---------------------------------------------- */

int32_t analog_get_vbat_scale_x1000(void)
{
    return vbat_scale_x1000;
}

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

int analog_set_vbat_scale_x1000(int32_t v)
{
    if (v <= 0) {
        return ESP_ERR_INVALID_ARG;
    }
    vbat_scale_x1000 = v;
    return save_i32("vbat_sc", v);
}

static void load_cal(void)
{
    nvs_handle_t h;

    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    int32_t v;

    if (nvs_get_i32(h, "vbat_sc", &v) == ESP_OK) {
        vbat_scale_x1000 = v;
    }
    nvs_close(h);
}

int analog_init(void)
{
    load_cal();

    adc_oneshot_unit_init_cfg_t unit_cfg = { .unit_id = ADC_UNIT_1 };

    if (adc_oneshot_new_unit(&unit_cfg, &adc) != ESP_OK) {
        ESP_LOGE(TAG, "adc unit init failed");
        return -1;
    }

    adc_oneshot_chan_cfg_t ch_cfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };

    adc_oneshot_config_channel(adc, BOARD_ADC_CURRENT_CHANNEL, &ch_cfg);
    adc_oneshot_config_channel(adc, BOARD_ADC_VBAT_CHANNEL, &ch_cfg);

    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id = ADC_UNIT_1,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };

    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &cali) == ESP_OK) {
        cali_ok = true;
    } else {
        ESP_LOGW(TAG, "ADC calibration unavailable");
    }

    return 0;
}
