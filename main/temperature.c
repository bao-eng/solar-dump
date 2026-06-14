#include "temperature.h"
#include "board.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "onewire_bus.h"
#include "onewire_crc.h"

#define DS18B20_CMD_SKIP_ROM      0xCC
#define DS18B20_CMD_CONVERT_T     0x44
#define DS18B20_CMD_READ_SCRATCH  0xBE
#define DS18B20_CONVERT_MS        800   /* >750 ms for 12-bit conversion */
#define TEMP_POLL_MS              5000

static const char *TAG = "temp";

struct ds18b20 {
    onewire_bus_handle_t bus;
    struct temperature_reading reading;
};

static struct ds18b20 tank;
static struct ds18b20 mosfet;

static inline int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

const struct temperature_reading *temperature_get_tank(void)
{
    return &tank.reading;
}

const struct temperature_reading *temperature_get_mosfet(void)
{
    return &mosfet.reading;
}

static int bus_new(int gpio, onewire_bus_handle_t *out)
{
    onewire_bus_config_t bus_cfg = { .bus_gpio_num = gpio };
    onewire_bus_rmt_config_t rmt_cfg = { .max_rx_bytes = 10 };

    return onewire_new_bus_rmt(&bus_cfg, &rmt_cfg, out);
}

static void start_convert(struct ds18b20 *s)
{
    if (!s->bus) {
        return;
    }
    if (onewire_bus_reset(s->bus) != ESP_OK) {
        return;
    }
    uint8_t cmd[2] = { DS18B20_CMD_SKIP_ROM, DS18B20_CMD_CONVERT_T };

    onewire_bus_write_bytes(s->bus, cmd, sizeof(cmd));
}

static void read_result(struct ds18b20 *s)
{
    if (!s->bus) {
        s->reading.valid = false;
        return;
    }
    if (onewire_bus_reset(s->bus) != ESP_OK) {
        s->reading.valid = false;
        return;
    }

    uint8_t cmd[2] = { DS18B20_CMD_SKIP_ROM, DS18B20_CMD_READ_SCRATCH };

    if (onewire_bus_write_bytes(s->bus, cmd, sizeof(cmd)) != ESP_OK) {
        s->reading.valid = false;
        return;
    }

    uint8_t scratch[9];

    if (onewire_bus_read_bytes(s->bus, scratch, sizeof(scratch)) != ESP_OK) {
        s->reading.valid = false;
        return;
    }

    if (onewire_crc8(0, scratch, 8) != scratch[8]) {
        s->reading.valid = false;
        return;
    }

    int16_t raw = (int16_t)((scratch[1] << 8) | scratch[0]);

    s->reading.milli_c = ((int32_t)raw * 1000) / 16;
    s->reading.timestamp_ms = now_ms();
    s->reading.valid = true;
}

static void poll_task(void *arg)
{
    for (;;) {
        start_convert(&tank);
        start_convert(&mosfet);

        vTaskDelay(pdMS_TO_TICKS(DS18B20_CONVERT_MS));

        read_result(&tank);
        read_result(&mosfet);

        vTaskDelay(pdMS_TO_TICKS(TEMP_POLL_MS));
    }
}

int temperature_init(void)
{
    if (bus_new(BOARD_DS18B20_TANK_GPIO, &tank.bus) != ESP_OK) {
        ESP_LOGE(TAG, "tank 1-Wire bus init failed");
        tank.bus = NULL;
    }
    if (bus_new(BOARD_DS18B20_MOSFET_GPIO, &mosfet.bus) != ESP_OK) {
        ESP_LOGE(TAG, "mosfet 1-Wire bus init failed");
        mosfet.bus = NULL;
    }

    /* Priority 6 (matches heat_ctrl): keeps the MOSFET temperature fresh even
     * under heavy web/OTA/download load, so the over-temp latch isn't starved. */
    xTaskCreate(poll_task, "temp_poll", 4096, NULL, 6, NULL);
    return ESP_OK;
}
