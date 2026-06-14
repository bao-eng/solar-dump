#ifndef OTA_H
#define OTA_H

#include <stddef.h>
#include <stdbool.h>

/* Streaming OTA update writer, fed by the web firmware-upload handler. */

/* Begin writing to the inactive OTA partition. Returns 0 on success. */
int ota_begin(void);

/* Write the next chunk of the image. Returns 0 on success. */
int ota_write(const void *data, size_t len);

/* Finalize, set the boot partition, and (on success) the caller should reboot.
 * Returns 0 on success. */
int ota_end(void);

/* Abort an in-progress update. */
void ota_abort(void);

#endif /* OTA_H */
