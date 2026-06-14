#include "ota.h"
#include "logger.h"

#include "esp_ota_ops.h"
#include "esp_log.h"

static const char *TAG = "ota";

static esp_ota_handle_t handle;
static const esp_partition_t *target;
static bool active;

int ota_begin(void)
{
    if (active) {
        return -1;
    }
    target = esp_ota_get_next_update_partition(NULL);
    if (!target) {
        ESP_LOGE(TAG, "no OTA partition");
        return -1;
    }

    esp_err_t err = esp_ota_begin(target, OTA_SIZE_UNKNOWN, &handle);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin: %s", esp_err_to_name(err));
        return -1;
    }
    active = true;
    ESP_LOGI(TAG, "OTA -> partition '%s'", target->label);
    return 0;
}

int ota_write(const void *data, size_t len)
{
    if (!active) {
        return -1;
    }
    esp_err_t err = esp_ota_write(handle, data, len);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_write: %s", esp_err_to_name(err));
        ota_abort();
        return -1;
    }
    return 0;
}

int ota_end(void)
{
    if (!active) {
        return -1;
    }
    active = false;

    esp_err_t err = esp_ota_end(handle);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end: %s", esp_err_to_name(err));
        return -1;
    }
    err = esp_ota_set_boot_partition(target);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "set_boot_partition: %s", esp_err_to_name(err));
        return -1;
    }
    logger_event("OTA update applied -> '%s', rebooting", target->label);
    return 0;
}

void ota_abort(void)
{
    if (active) {
        esp_ota_abort(handle);
        active = false;
    }
}
