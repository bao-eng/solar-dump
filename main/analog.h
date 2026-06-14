#ifndef ANALOG_H
#define ANALOG_H

#include <stdbool.h>
#include <stdint.h>

/* Init ADC1 oneshot + calibration for the HLSR current sensor and VBAT
 * divider. Loads calibration constants from NVS ("cal"). */
int analog_init(void);

/* Battery voltage in millivolts (via divider). Returns INT32_MIN on error. */
int32_t analog_vbat_mv(void);

/* Battery current in milliamps, signed (HLSR is bidirectional). Positive =
 * the sensor's nominal "in" direction. Uses fixed HLSR 50-P/SP33 datasheet
 * constants (no calibration). Returns INT32_MIN on error. */
int32_t analog_current_ma(void);

/* Raw averaged VBAT input voltage in mV (for the divider-scale calibration). */
int32_t analog_vbat_raw_mv(void);

/* VBAT divider scale (persisted to NVS) — depends on the resistor divider. */
int32_t analog_get_vbat_scale_x1000(void);
int analog_set_vbat_scale_x1000(int32_t v);

#endif /* ANALOG_H */
