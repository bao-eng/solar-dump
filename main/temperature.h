#ifndef TEMPERATURE_H
#define TEMPERATURE_H

#include <stdbool.h>
#include <stdint.h>

struct temperature_reading {
    bool    valid;
    int32_t milli_c;        /* temperature in milli-degrees C */
    int64_t timestamp_ms;   /* uptime of last successful read */
};

/* Init both DS18B20 buses and start the background polling task. */
int temperature_init(void);

const struct temperature_reading *temperature_get_tank(void);
const struct temperature_reading *temperature_get_mosfet(void);

#endif /* TEMPERATURE_H */
