#include "rtc.h"
#include "board.h"

#include <string.h>
#include <sys/time.h>

#include "driver/i2c_master.h"
#include "esp_log.h"

#define SD2405_ADDR        0x32
#define REG_TIME_BASE      0x00   /* sec,min,hour,dow,day,month,year */
#define REG_CTR1           0x0F
#define REG_CTR2           0x10
#define I2C_TIMEOUT_MS     100

static const char *TAG = "rtc";

static i2c_master_dev_handle_t dev;
static bool present;

static uint8_t bcd2dec(uint8_t b)
{
    return (b >> 4) * 10 + (b & 0x0F);
}
static uint8_t dec2bcd(uint8_t d)
{
    return ((d / 10) << 4) | (d % 10);
}

bool rtc_present(void)
{
    return present;
}

static int read_regs(uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(dev, &reg, 1, buf, len,
                                       I2C_TIMEOUT_MS);
}

static int write_reg(uint8_t reg, uint8_t val)
{
    uint8_t b[2] = { reg, val };

    return i2c_master_transmit(dev, b, sizeof(b), I2C_TIMEOUT_MS);
}

/* SD2405 write-protect unlock: WRTC1 (CTR2 bit7), then WRTC2+WRTC3 (CTR1). */
static int write_enable(void)
{
    int err = write_reg(REG_CTR2, 0x80);

    if (err == ESP_OK) {
        err = write_reg(REG_CTR1, 0x84);
    }
    return err;
}

static void write_disable(void)
{
    write_reg(REG_CTR1, 0x00);
    write_reg(REG_CTR2, 0x00);
}

int rtc_get(struct tm *out)
{
    if (!present) {
        return -1;
    }

    uint8_t r[7];

    if (read_regs(REG_TIME_BASE, r, sizeof(r)) != ESP_OK) {
        return -1;
    }

    memset(out, 0, sizeof(*out));
    out->tm_sec  = bcd2dec(r[0] & 0x7F);
    out->tm_min  = bcd2dec(r[1] & 0x7F);
    out->tm_hour = bcd2dec(r[2] & 0x3F);   /* forced 24-hour */
    out->tm_mday = bcd2dec(r[4] & 0x3F);
    out->tm_mon  = bcd2dec(r[5] & 0x1F) - 1;
    out->tm_year = bcd2dec(r[6]) + 100;    /* years since 1900, 20xx */
    out->tm_isdst = -1;
    return 0;
}

int rtc_set(const struct tm *in)
{
    /* Set the system clock first, so the new time takes effect even when the
     * RTC chip is absent or its write fails (the chip is persistence only). */
    struct tm tmp = *in;
    time_t t = mktime(&tmp);
    struct timeval tv = { .tv_sec = t, .tv_usec = 0 };

    settimeofday(&tv, NULL);

    if (!present) {
        return 0;
    }

    uint8_t payload[8];

    payload[0] = REG_TIME_BASE;
    payload[1] = dec2bcd(in->tm_sec);
    payload[2] = dec2bcd(in->tm_min);
    payload[3] = dec2bcd(in->tm_hour) | 0x80;   /* bit7 = 24-hour mode */
    payload[4] = in->tm_wday & 0x07;
    payload[5] = dec2bcd(in->tm_mday);
    payload[6] = dec2bcd(in->tm_mon + 1);
    payload[7] = dec2bcd((in->tm_year + 1900) % 100);

    int err = write_enable();

    if (err == ESP_OK) {
        err = i2c_master_transmit(dev, payload, sizeof(payload),
                                  I2C_TIMEOUT_MS);
    }
    write_disable();

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "RTC chip write failed (%d); system clock set only", err);
        return -1;
    }
    return 0;
}

void rtc_now_str(char *buf, size_t len)
{
    time_t now = time(NULL);
    struct tm tm_now;

    localtime_r(&now, &tm_now);
    strftime(buf, len, "%Y-%m-%d %H:%M:%S", &tm_now);
}

void rtc_today_str(char *buf, size_t len)
{
    time_t now = time(NULL);
    struct tm tm_now;

    localtime_r(&now, &tm_now);
    strftime(buf, len, "%Y-%m-%d", &tm_now);
}

void rtc_month_str(char *buf, size_t len)
{
    time_t now = time(NULL);
    struct tm tm_now;

    localtime_r(&now, &tm_now);
    strftime(buf, len, "%Y-%m", &tm_now);
}

int rtc_begin(void)
{
    /* Keep wall-clock in UTC so RTC <-> system time is a straight copy. */
    setenv("TZ", "UTC0", 1);
    tzset();

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = BOARD_I2C_SDA_GPIO,
        .scl_io_num = BOARD_I2C_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;

    if (i2c_new_master_bus(&bus_cfg, &bus) != ESP_OK) {
        ESP_LOGE(TAG, "i2c bus init failed");
        return -1;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = SD2405_ADDR,
        .scl_speed_hz = BOARD_I2C_FREQ_HZ,
    };

    if (i2c_master_bus_add_device(bus, &dev_cfg, &dev) != ESP_OK) {
        ESP_LOGE(TAG, "i2c add device failed");
        return -1;
    }

    /* Probe by reading the seconds register. */
    uint8_t s;

    if (read_regs(REG_TIME_BASE, &s, 1) != ESP_OK) {
        ESP_LOGW(TAG, "SD2405 not responding");
        present = false;
        return -1;
    }

    present = true;

    struct tm now;

    /* Year >= 2026 (firmware build year) means the RTC holds a real time, not
     * an unset default. */
    if (rtc_get(&now) == 0 && now.tm_year + 1900 >= 2026) {
        time_t t = mktime(&now);
        struct timeval tv = { .tv_sec = t, .tv_usec = 0 };

        settimeofday(&tv, NULL);
        ESP_LOGI(TAG, "system clock seeded from RTC");
    } else {
        ESP_LOGW(TAG, "RTC time not yet set");
    }

    return 0;
}
