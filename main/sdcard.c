#include "sdcard.h"
#include "board.h"

#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "esp_log.h"

static const char *TAG = "sdcard";

static sdmmc_card_t *card;
static bool mounted;

bool sdcard_mounted(void)
{
    return mounted;
}

void sdcard_usage(uint32_t *total_mb, uint32_t *free_mb)
{
    *total_mb = 0;
    *free_mb = 0;
    if (!mounted) {
        return;
    }

    uint64_t total_bytes = 0, free_bytes = 0;

    if (esp_vfs_fat_info(SD_MOUNT_POINT, &total_bytes, &free_bytes) != ESP_OK) {
        return;
    }
    *total_mb = (uint32_t)(total_bytes / (1024 * 1024));
    *free_mb = (uint32_t)(free_bytes / (1024 * 1024));
}

int sdcard_init(void)
{
    esp_err_t err;

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();

    spi_bus_config_t bus_cfg = {
        .mosi_io_num = BOARD_SD_MOSI_GPIO,
        .miso_io_num = BOARD_SD_MISO_GPIO,
        .sclk_io_num = BOARD_SD_SCLK_GPIO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4000,
    };

    err = spi_bus_initialize(host.slot, &bus_cfg, SDSPI_DEFAULT_DMA);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_initialize: %s", esp_err_to_name(err));
        return err;
    }

    sdspi_device_config_t dev_cfg = SDSPI_DEVICE_CONFIG_DEFAULT();

    dev_cfg.gpio_cs = BOARD_SD_CS_GPIO;
    dev_cfg.host_id = host.slot;

    /* format_if_mount_failed = false: never wipe existing logs. A mount
     * failure is surfaced to the caller, which logs a sensor-failure event. */
    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,
        .max_files = 5,
        .allocation_unit_size = 16 * 1024,
    };

    err = esp_vfs_fat_sdspi_mount(SD_MOUNT_POINT, &host, &dev_cfg,
                                  &mount_cfg, &card);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mount failed: %s", esp_err_to_name(err));
        return err;
    }

    mounted = true;
    ESP_LOGI(TAG, "microSD mounted at %s", SD_MOUNT_POINT);
    return ESP_OK;
}
