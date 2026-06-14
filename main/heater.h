#ifndef HEATER_H
#define HEATER_H

#include <stdint.h>

/* Configure LEDC for 1 kHz MOSFET gate drive, output 0 % (off). */
int heater_init(void);

/* Set duty 0..100 %. Values > 100 are clamped. */
int heater_set_percent(uint8_t percent);

uint8_t heater_get_percent(void);

#endif /* HEATER_H */
