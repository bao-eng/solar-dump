#include "status_led.h"
#include "board.h"

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static volatile enum led_state state = LED_HEALTHY;

/* Active-low: a logical "on" drives the pin LOW. */
static inline int lvl(int on)
{
    return BOARD_LED_ACTIVE_LOW ? (on ? 0 : 1) : (on ? 1 : 0);
}

static void set_rgb(int r, int g, int b)
{
    gpio_set_level(BOARD_LED_RED_GPIO, lvl(r));
    gpio_set_level(BOARD_LED_GREEN_GPIO, lvl(g));
    gpio_set_level(BOARD_LED_BLUE_GPIO, lvl(b));
}

static void off(void)
{
    set_rgb(0, 0, 0);
}

/* Two short pulses then a long gap — a ~1 s "heartbeat" in the given color. */
static void heartbeat(int r, int g, int b)
{
    set_rgb(r, g, b); vTaskDelay(pdMS_TO_TICKS(80));
    off();            vTaskDelay(pdMS_TO_TICKS(120));
    set_rgb(r, g, b); vTaskDelay(pdMS_TO_TICKS(80));
    off();            vTaskDelay(pdMS_TO_TICKS(720));
}

void status_led_set_state(enum led_state s)
{
    state = s;
}

static void led_task(void *arg)
{
    for (;;) {
        switch (state) {
        case LED_ERROR:
            /* fast red flash, ~5 Hz */
            set_rgb(1, 0, 0); vTaskDelay(pdMS_TO_TICKS(100));
            off();            vTaskDelay(pdMS_TO_TICKS(100));
            break;
        case LED_HEATING:
            heartbeat(1, 1, 0);   /* yellow = red + green */
            break;
        case LED_HEALTHY:
        default:
            heartbeat(0, 1, 0);   /* green */
            break;
        }
    }
}

int status_led_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << BOARD_LED_RED_GPIO) |
        (1ULL << BOARD_LED_GREEN_GPIO) |
        (1ULL << BOARD_LED_BLUE_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    gpio_config(&cfg);
    off();

    xTaskCreate(led_task, "status_led", 2048, NULL, 3, NULL);
    return 0;
}
