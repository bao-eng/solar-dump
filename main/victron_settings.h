#ifndef VICTRON_SETTINGS_H
#define VICTRON_SETTINGS_H

#include <stdbool.h>
#include <stdint.h>

#include "victron_ble.h"

enum victron_dev {
    VICTRON_DEV_MPPT = 0,
    VICTRON_DEV_SHUNT,
    VICTRON_DEV_COUNT,
};

struct victron_dev_cfg {
    bool    addr_set;
    uint8_t addr[6];                  /* big-endian MAC, addr[0] = MSB */
    bool    key_set;
    uint8_t key[VICTRON_KEY_LEN];
};

/* Load both device configs from NVS. */
int victron_settings_init(void);

const struct victron_dev_cfg *victron_settings_get(enum victron_dev dev);

int victron_settings_save_addr(enum victron_dev dev, const uint8_t addr[6]);
int victron_settings_save_key(enum victron_dev dev,
                              const uint8_t key[VICTRON_KEY_LEN]);

const char *victron_dev_name(enum victron_dev dev);

#endif /* VICTRON_SETTINGS_H */
