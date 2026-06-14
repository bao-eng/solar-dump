#include "esp_log.h"
#include "nvs_flash.h"

#include "analog.h"
#include "console.h"
#include "heat_ctrl.h"
#include "heat_settings.h"
#include "heater.h"
#include "logger.h"
#include "rtc.h"
#include "sdcard.h"
#include "status_led.h"
#include "temperature.h"
#include "victron_ble.h"
#include "victron_settings.h"
#include "webserver.h"
#include "wifi.h"

static const char *TAG = "main";

void app_main(void)
{
    ESP_LOGI(TAG, "Solar dump controller starting (Arduino Nano ESP32)");

    /* MOSFET off as early as possible. */
    heater_init();

    /* Status LED up front so it shows a green heartbeat through boot. */
    status_led_init();

    /* NVS first — every settings module depends on it. */
    esp_err_t err = nvs_flash_init();

    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
            err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    victron_settings_init();
    heat_settings_init();
    analog_init();

    /* RTC: seeds the system clock so logs have real timestamps. */
    if (rtc_begin() != 0) {
        ESP_LOGW(TAG, "RTC unavailable; timestamps start at epoch");
    }

    /* microSD + logging. */
    bool sd_ok = (sdcard_init() == ESP_OK);

    logger_init();
    if (sd_ok) {
        logger_event("boot: firmware up");
    } else {
        logger_event("boot: SD card mount FAILED (sensor failure)");
    }

    /* Victron BLE observer. */
    victron_ble_init();

    /* WiFi (STA from stored creds) + web UI. */
    wifi_init();
    webserver_start();

    /* Sensors + control loop. */
    temperature_init();
    heat_ctrl_init();

    /* Interactive console over USB Serial/JTAG. */
    console_init();

    ESP_LOGI(TAG, "init complete");
}
