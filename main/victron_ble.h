#ifndef VICTRON_BLE_H
#define VICTRON_BLE_H

#include <stdbool.h>
#include <stdint.h>

#define VICTRON_MFR_ID            0x02E1
#define VICTRON_KEY_LEN           16

#define VICTRON_RECORD_SOLAR      0x01
#define VICTRON_RECORD_BATTERY    0x02

/* Decoded SmartSolar MPPT "Instant Readout" record. */
struct victron_solar {
    bool     valid;
    int64_t  timestamp_ms;  /* esp_timer-based uptime of last parse */
    uint8_t  state;
    uint8_t  error;
    int16_t  bat_voltage;   /* 0.01 V */
    int16_t  bat_current;   /* 0.1 A */
    uint16_t yield_today;   /* Wh (raw * 10) */
    uint16_t pv_power;      /* W */
    uint16_t load_current;  /* 0.1 A, 9-bit */
};

/* Decoded SmartShunt "Instant Readout" record. */
struct victron_battery {
    bool     valid;
    int64_t  timestamp_ms;  /* esp_timer-based uptime of last parse */
    uint16_t remaining_mins;
    int16_t  voltage;       /* 0.01 V */
    uint16_t alarm;
    int16_t  aux;           /* meaning depends on aux_mode */
    uint8_t  aux_mode;
    int32_t  current;       /* 0.001 A, 22-bit signed */
    uint32_t consumed_ah;   /* 0.1 Ah, 20-bit */
    uint16_t soc;           /* 0.1 %, 10-bit */
};

/* Start the NimBLE host + passive observer. Returns 0 on success. */
int victron_ble_init(void);

const struct victron_solar   *victron_get_solar(void);
const struct victron_battery *victron_get_battery(void);

const char *victron_solar_state_str(uint8_t state);

#endif /* VICTRON_BLE_H */
