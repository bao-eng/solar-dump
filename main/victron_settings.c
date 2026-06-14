#include "victron_settings.h"

#include <string.h>

#include "esp_log.h"
#include "nvs.h"

#define NVS_NS "victron"

static const char *TAG = "victron_set";

static struct victron_dev_cfg devs[VICTRON_DEV_COUNT];

static const char *dev_names[VICTRON_DEV_COUNT] = {
    [VICTRON_DEV_MPPT]  = "mppt",
    [VICTRON_DEV_SHUNT] = "shunt",
};

const char *victron_dev_name(enum victron_dev dev)
{
    return (dev < VICTRON_DEV_COUNT) ? dev_names[dev] : "?";
}

const struct victron_dev_cfg *victron_settings_get(enum victron_dev dev)
{
    if (dev >= VICTRON_DEV_COUNT) {
        return NULL;
    }
    return &devs[dev];
}

/* NVS keys are short ("mppt_addr", "shunt_key"); build them per device. */
static void make_key(char *out, size_t n, enum victron_dev dev,
                     const char *suffix)
{
    snprintf(out, n, "%s_%s", dev_names[dev], suffix);
}

int victron_settings_init(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READONLY, &h);

    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK; /* nothing stored yet */
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs_open: %s", esp_err_to_name(err));
        return err;
    }

    for (int i = 0; i < VICTRON_DEV_COUNT; i++) {
        char key[16];
        size_t len;

        make_key(key, sizeof(key), i, "addr");
        len = sizeof(devs[i].addr);
        if (nvs_get_blob(h, key, devs[i].addr, &len) == ESP_OK &&
                len == sizeof(devs[i].addr)) {
            devs[i].addr_set = true;
        }

        make_key(key, sizeof(key), i, "key");
        len = sizeof(devs[i].key);
        if (nvs_get_blob(h, key, devs[i].key, &len) == ESP_OK &&
                len == VICTRON_KEY_LEN) {
            devs[i].key_set = true;
        }
    }

    nvs_close(h);
    return ESP_OK;
}

static int save_blob(enum victron_dev dev, const char *suffix,
                     const void *data, size_t len)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);

    if (err != ESP_OK) {
        return err;
    }

    char key[16];

    make_key(key, sizeof(key), dev, suffix);
    err = nvs_set_blob(h, key, data, len);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

int victron_settings_save_addr(enum victron_dev dev, const uint8_t addr[6])
{
    if (dev >= VICTRON_DEV_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(devs[dev].addr, addr, 6);
    devs[dev].addr_set = true;
    return save_blob(dev, "addr", addr, 6);
}

int victron_settings_save_key(enum victron_dev dev,
                              const uint8_t key[VICTRON_KEY_LEN])
{
    if (dev >= VICTRON_DEV_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(devs[dev].key, key, VICTRON_KEY_LEN);
    devs[dev].key_set = true;
    return save_blob(dev, "key", key, VICTRON_KEY_LEN);
}
