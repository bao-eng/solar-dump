#ifndef SDCARD_H
#define SDCARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SD_MOUNT_POINT "/sdcard"

/* Mount the microSD (SPI) FATFS. Never auto-formats, to protect existing logs.
 * Returns 0 on success. */
int sdcard_init(void);

bool sdcard_mounted(void);

/* Total / free space in MB (0 if unmounted). */
void sdcard_usage(uint32_t *total_mb, uint32_t *free_mb);

#endif /* SDCARD_H */
