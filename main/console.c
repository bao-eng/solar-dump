#include "console.h"
#include "victron_ble.h"
#include "victron_settings.h"
#include "temperature.h"
#include "heat_ctrl.h"
#include "heat_settings.h"
#include "heater.h"
#include "analog.h"
#include "rtc.h"
#include "sdcard.h"
#include "wifi.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_console.h"
#include "esp_log.h"

/* --- parsing helpers ----------------------------------------------------- */

static int parse_dev(const char *s, enum victron_dev *dev)
{
    if (strcmp(s, "mppt") == 0) {
        *dev = VICTRON_DEV_MPPT;
    } else if (strcmp(s, "shunt") == 0) {
        *dev = VICTRON_DEV_SHUNT;
    } else {
        return -1;
    }
    return 0;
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

/* Parse "55", "55.5", "55.123" into milli-degrees. */
static int parse_milli(const char *s, int32_t *out)
{
    int32_t whole = 0, frac = 0, frac_digits = 0;
    bool seen_dot = false, seen_digit = false;

    for (const char *p = s; *p; p++) {
        if (*p == '.' && !seen_dot) {
            seen_dot = true;
            continue;
        }
        if (*p < '0' || *p > '9') {
            return -1;
        }
        seen_digit = true;
        if (seen_dot) {
            if (frac_digits < 3) {
                frac = frac * 10 + (*p - '0');
                frac_digits++;
            }
        } else {
            whole = whole * 10 + (*p - '0');
        }
    }
    if (!seen_digit) {
        return -1;
    }
    while (frac_digits < 3) {
        frac *= 10;
        frac_digits++;
    }
    *out = whole * 1000 + frac;
    return 0;
}

/* --- victron ------------------------------------------------------------ */

static int cmd_victron(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "set_mac") == 0 && argc == 4) {
        enum victron_dev dev;

        if (parse_dev(argv[2], &dev) < 0) {
            printf("device must be 'mppt' or 'shunt'\n");
            return 1;
        }
        if (strlen(argv[3]) != 12) {
            printf("bad MAC (use aabbccddeeff)\n");
            return 1;
        }
        uint8_t mac[6];

        if (hex_to_bytes(argv[3], mac, 6) < 0) {
            printf("invalid hex\n");
            return 1;
        }
        if (victron_settings_save_addr(dev, mac) != 0) {
            printf("save failed\n");
            return 1;
        }
        printf("saved %s MAC\n", argv[2]);
        return 0;
    }

    if (argc >= 2 && strcmp(argv[1], "set_key") == 0 && argc == 4) {
        enum victron_dev dev;

        if (parse_dev(argv[2], &dev) < 0) {
            printf("device must be 'mppt' or 'shunt'\n");
            return 1;
        }
        if (strlen(argv[3]) != VICTRON_KEY_LEN * 2) {
            printf("key must be %d hex chars\n", VICTRON_KEY_LEN * 2);
            return 1;
        }
        uint8_t key[VICTRON_KEY_LEN];

        if (hex_to_bytes(argv[3], key, VICTRON_KEY_LEN) < 0) {
            printf("invalid hex\n");
            return 1;
        }
        if (victron_settings_save_key(dev, key) != 0) {
            printf("save failed\n");
            return 1;
        }
        printf("saved %s key\n", argv[2]);
        return 0;
    }

    if (argc >= 2 && strcmp(argv[1], "show") == 0) {
        for (int i = 0; i < VICTRON_DEV_COUNT; i++) {
            const struct victron_dev_cfg *cfg = victron_settings_get(i);
            char mac[13] = "(not set)";

            if (cfg->addr_set) {
                snprintf(mac, sizeof(mac),
                         "%02x%02x%02x%02x%02x%02x",
                         cfg->addr[0], cfg->addr[1], cfg->addr[2],
                         cfg->addr[3], cfg->addr[4], cfg->addr[5]);
            }
            printf("%s: MAC=%s key=%s\n", victron_dev_name(i), mac,
                   cfg->key_set ? "set" : "not set");
        }
        return 0;
    }

    if (argc >= 2 && strcmp(argv[1], "status") == 0) {
        const struct victron_solar *sol = victron_get_solar();
        const struct victron_battery *bat = victron_get_battery();

        printf("=== MPPT ===\n");
        if (sol->valid) {
            printf("  state:    %s (%u)\n",
                   victron_solar_state_str(sol->state), sol->state);
            printf("  pv_power: %u W\n", sol->pv_power);
            printf("  bat_volt: %d.%02d V\n", sol->bat_voltage / 100,
                   abs(sol->bat_voltage) % 100);
            printf("  yield:    %u Wh\n", sol->yield_today);
        } else {
            printf("  (no data)\n");
        }
        printf("=== SmartShunt ===\n");
        if (bat->valid) {
            printf("  voltage:  %d.%02d V\n", bat->voltage / 100,
                   abs(bat->voltage) % 100);
            printf("  current:  %" PRId32 ".%03d A\n",
                   bat->current / 1000, abs(bat->current) % 1000);
            printf("  soc:      %u.%01u %%\n", bat->soc / 10,
                   bat->soc % 10);
        } else {
            printf("  (no data)\n");
        }
        return 0;
    }

    printf("usage: victron set_mac|set_key <mppt|shunt> <hex> | show | status\n");
    return 1;
}

/* --- temp --------------------------------------------------------------- */

static void print_temp(const char *label, const struct temperature_reading *r)
{
    if (r->valid) {
        printf("%s: %" PRId32 ".%03d C\n", label, r->milli_c / 1000,
               abs(r->milli_c) % 1000);
    } else {
        printf("%s: (no data)\n", label);
    }
}

static int cmd_temp(int argc, char **argv)
{
    print_temp("tank  ", temperature_get_tank());
    print_temp("mosfet", temperature_get_mosfet());
    return 0;
}

/* --- heat --------------------------------------------------------------- */

static int cmd_heat(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "status") == 0) {
        struct heat_ctrl_status s;

        heat_ctrl_get_status(&s);
        printf("mode:     %s\n", s.mode == HC_FORCED ? "FORCED" : "AUTO");
        printf("pct:      %u %%\n", s.pct);
        printf("overtemp: %s\n", s.overtemp ? "YES (latched)" : "no");
        printf("t_on:     %" PRId32 ".%03" PRId32 " C\n",
               heat_settings_get_t_on() / 1000,
               heat_settings_get_t_on() % 1000);
        printf("t_off:    %" PRId32 ".%03" PRId32 " C\n",
               heat_settings_get_t_off() / 1000,
               heat_settings_get_t_off() % 1000);
        if (s.mode == HC_FORCED) {
            printf("forced:   %" PRId32 " s left, target %" PRId32 ".%01d C\n",
                   s.forced_remaining_s, s.forced_target_mc / 1000,
                   abs(s.forced_target_mc) % 1000 / 100);
        }
        printf("schedule: %s %02" PRId32 ":%02" PRId32 "\n",
               heat_settings_get_sched_enabled() ? "on" : "off",
               heat_settings_get_sched_hour(), heat_settings_get_sched_min());
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "sched") == 0) {
        heat_settings_set_sched_enabled(strcmp(argv[2], "on") == 0);
        printf("daily schedule: %s\n",
               heat_settings_get_sched_enabled() ? "on" : "off");
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "sched_at") == 0) {
        int hh, mm;

        if (sscanf(argv[2], "%d:%d", &hh, &mm) != 2 ||
                heat_settings_set_sched_time(hh, mm) != 0) {
            printf("usage: heat sched_at HH:MM (00:00-23:59)\n");
            return 1;
        }
        printf("schedule time = %02d:%02d\n", hh, mm);
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "set_on") == 0) {
        int32_t mc;

        if (parse_milli(argv[2], &mc) < 0 ||
                heat_settings_set_t_on(mc) != 0) {
            printf("rejected (0-90 C, >=1 C below t_off)\n");
            return 1;
        }
        printf("t_on = %" PRId32 ".%03" PRId32 " C\n", mc / 1000, mc % 1000);
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "set_off") == 0) {
        int32_t mc;

        if (parse_milli(argv[2], &mc) < 0 ||
                heat_settings_set_t_off(mc) != 0) {
            printf("rejected (0-90 C, >=1 C above t_on)\n");
            return 1;
        }
        printf("t_off = %" PRId32 ".%03" PRId32 " C\n", mc / 1000, mc % 1000);
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "log") == 0) {
        heat_ctrl_log_set(strcmp(argv[2], "on") == 0);
        printf("periodic log: %s\n", heat_ctrl_log_get() ? "on" : "off");
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "min_batt") == 0) {
        int32_t mv = atoi(argv[2]);

        if (heat_settings_set_min_batt_mv(mv) != 0) {
            printf("rejected\n");
            return 1;
        }
        printf("min_batt = %" PRId32 " mV\n", mv);
        return 0;
    }
    printf("usage: heat status | set_on <C> | set_off <C> | min_batt <mV> | "
           "log <on|off> | sched <on|off> | sched_at <HH:MM>\n");
    return 1;
}

/* --- force -------------------------------------------------------------- */

static int cmd_force(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "stop") == 0) {
        heat_ctrl_force_stop();
        printf("forced heating stopped\n");
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "start") == 0) {
        int32_t minutes = 0;
        int32_t target_mc = 0;

        if (argc >= 3) {
            minutes = atoi(argv[2]);
        }
        if (argc >= 4 && parse_milli(argv[3], &target_mc) < 0) {
            printf("bad target temperature\n");
            return 1;
        }
        heat_ctrl_force_start(minutes, target_mc);
        printf("forced heating started\n");
        return 0;
    }
    printf("usage: force start [minutes] [target_C] | force stop\n");
    return 1;
}

/* --- wifi --------------------------------------------------------------- */

static int cmd_wifi(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "set") == 0) {
        if (wifi_set_credentials(argv[2], argv[3]) != 0) {
            printf("failed to save/connect\n");
            return 1;
        }
        printf("credentials saved, connecting...\n");
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "connect") == 0) {
        if (wifi_connect() != 0) {
            printf("no stored credentials\n");
            return 1;
        }
        printf("connecting...\n");
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "status") == 0) {
        char ip[16], ssid[33];

        wifi_get_ip(ip, sizeof(ip));
        wifi_get_ssid(ssid, sizeof(ssid));
        printf("ssid:      %s\n", ssid[0] ? ssid : "(none)");
        printf("connected: %s\n", wifi_is_connected() ? "yes" : "no");
        printf("ip:        %s\n", ip);
        return 0;
    }
    printf("usage: wifi set <ssid> <pass> | connect | status\n");
    return 1;
}

/* --- rtc ---------------------------------------------------------------- */

static int cmd_rtc(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "set") == 0) {
        struct tm tm = {0};

        if (sscanf(argv[2], "%d-%d-%d", &tm.tm_year, &tm.tm_mon,
                   &tm.tm_mday) != 3 ||
                sscanf(argv[3], "%d:%d:%d", &tm.tm_hour, &tm.tm_min,
                       &tm.tm_sec) != 3) {
            printf("usage: rtc set YYYY-MM-DD HH:MM:SS\n");
            return 1;
        }
        tm.tm_year -= 1900;
        tm.tm_mon -= 1;
        tm.tm_isdst = -1;
        /* derive weekday */
        time_t t = mktime(&tm);

        localtime_r(&t, &tm);
        if (rtc_set(&tm) != 0) {
            printf("RTC write failed\n");
            return 1;
        }
        printf("RTC set\n");
        return 0;
    }

    char now[24];

    rtc_now_str(now, sizeof(now));
    printf("%s  (RTC %s)\n", now, rtc_present() ? "present" : "absent");
    return 0;
}

/* --- sd ----------------------------------------------------------------- */

static int cmd_sd(int argc, char **argv)
{
    if (!sdcard_mounted()) {
        printf("SD: not mounted\n");
        return 1;
    }
    uint32_t total, freemb;

    sdcard_usage(&total, &freemb);
    printf("SD: mounted, %" PRIu32 " MB free / %" PRIu32 " MB total\n",
           freemb, total);
    return 0;
}

/* --- status (everything) ------------------------------------------------ */

static int cmd_status(int argc, char **argv)
{
    struct heat_ctrl_status s;

    heat_ctrl_get_status(&s);

    const struct victron_solar *sol = victron_get_solar();
    const struct victron_battery *bat = victron_get_battery();
    char ts[24];

    rtc_now_str(ts, sizeof(ts));
    printf("time:    %s\n", ts);
    printf("mode:    %s  heater: %u %%%s\n",
           s.mode == HC_FORCED ? "FORCED" : "AUTO", s.pct,
           s.overtemp ? "  [MOSFET OVERTEMP]" : "");
    if (s.mode == HC_FORCED) {
        printf("forced:  %" PRId32 " s left, target %" PRId32 " C\n",
               s.forced_remaining_s, s.forced_target_mc / 1000);
    }
    printf("tank:    %s%" PRId32 ".%03d C\n", s.tank_valid ? "" : "(stale) ",
           s.tank_mc / 1000, abs(s.tank_mc) % 1000);
    printf("mosfet:  %s%" PRId32 ".%03d C\n", s.mosfet_valid ? "" : "(stale) ",
           s.mosfet_mc / 1000, abs(s.mosfet_mc) % 1000);
    printf("vbat:    %" PRId32 " mV (%s)\n",
           s.vbat_mv == INT32_MIN ? 0 : s.vbat_mv,
           analog_current_ma() == INT32_MIN ? "adc err" : "ok");
    printf("current: %" PRId32 " mA (measured)\n",
           analog_current_ma() == INT32_MIN ? 0 : analog_current_ma());
    printf("mppt:    %s pv=%u W\n",
           sol->valid ? victron_solar_state_str(sol->state) : "(no data)",
           sol->valid ? sol->pv_power : 0);
    printf("shunt:   %" PRId32 ".%03d A  soc=%u.%01u%%\n",
           bat->valid ? bat->current / 1000 : 0,
           bat->valid ? abs(bat->current) % 1000 : 0,
           bat->valid ? bat->soc / 10 : 0, bat->valid ? bat->soc % 10 : 0);
    return 0;
}

static void reg(const char *cmd, const char *help, esp_console_cmd_func_t fn)
{
    const esp_console_cmd_t c = {
        .command = cmd,
        .help = help,
        .hint = NULL,
        .func = fn,
    };

    ESP_ERROR_CHECK(esp_console_cmd_register(&c));
}

int console_init(void)
{
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t repl_cfg = ESP_CONSOLE_REPL_CONFIG_DEFAULT();

    repl_cfg.prompt = "solar-dump>";
    repl_cfg.max_cmdline_length = 256;

    esp_console_dev_usb_serial_jtag_config_t dev_cfg =
        ESP_CONSOLE_DEV_USB_SERIAL_JTAG_CONFIG_DEFAULT();

    ESP_ERROR_CHECK(esp_console_new_repl_usb_serial_jtag(&dev_cfg, &repl_cfg,
                                                         &repl));

    esp_console_register_help_command();
    reg("victron", "Victron BLE config/status", cmd_victron);
    reg("temp", "tank + MOSFET temperatures", cmd_temp);
    reg("heat", "heat controller config/status", cmd_heat);
    reg("force", "forced heating start/stop", cmd_force);
    reg("wifi", "WiFi credentials/status", cmd_wifi);
    reg("rtc", "get/set real-time clock", cmd_rtc);
    reg("sd", "microSD status", cmd_sd);
    reg("status", "full device status", cmd_status);

    ESP_ERROR_CHECK(esp_console_start_repl(repl));
    return 0;
}
