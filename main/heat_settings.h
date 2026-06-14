#ifndef HEAT_SETTINGS_H
#define HEAT_SETTINGS_H

#include <stdint.h>

/* Defaults (per project spec). All temperatures in milli-degrees C. */
#define HEAT_T_ON_DEFAULT_MILLI_C     30000   /* tank turn-on  */
#define HEAT_T_OFF_DEFAULT_MILLI_C    60000   /* tank turn-off */
#define HEAT_T_GAP_MIN_MILLI_C        1000    /* min on/off separation */

#define HEAT_FORCED_MINUTES_DEFAULT   30
#define HEAT_FORCED_TARGET_DEFAULT_MC 45000
#define HEAT_MIN_BATT_MV_DEFAULT      11500

#define HEAT_MOSFET_OFF_DEFAULT_MC    80000   /* MOSFET thermal shutdown */
#define HEAT_MOSFET_ON_DEFAULT_MC     60000   /* MOSFET recovery temp    */
/* The DS18B20 reads the MOSFET case/heatsink, not the junction (which runs
 * 20-40 C hotter under load), so the shutdown sits well below Tj(max). */

/* Daily forced-heating schedule: disabled by default, 07:00 when enabled. */
#define HEAT_SCHED_ENABLED_DEFAULT    0
#define HEAT_SCHED_HOUR_DEFAULT       7
#define HEAT_SCHED_MIN_DEFAULT        0

int heat_settings_init(void);

int32_t heat_settings_get_t_on(void);
int32_t heat_settings_get_t_off(void);
int32_t heat_settings_get_forced_minutes(void);
int32_t heat_settings_get_forced_target_mc(void);
int32_t heat_settings_get_min_batt_mv(void);
int32_t heat_settings_get_mosfet_off_mc(void);
int32_t heat_settings_get_mosfet_on_mc(void);
int32_t heat_settings_get_sched_enabled(void);
int32_t heat_settings_get_sched_hour(void);
int32_t heat_settings_get_sched_min(void);

int heat_settings_set_t_on(int32_t milli_c);
int heat_settings_set_t_off(int32_t milli_c);
int heat_settings_set_forced_minutes(int32_t minutes);
int heat_settings_set_forced_target_mc(int32_t milli_c);
int heat_settings_set_min_batt_mv(int32_t mv);
int heat_settings_set_mosfet_off_mc(int32_t milli_c);
int heat_settings_set_mosfet_on_mc(int32_t milli_c);
int heat_settings_set_sched_enabled(int32_t on);
int heat_settings_set_sched_time(int32_t hour, int32_t minute);

#endif /* HEAT_SETTINGS_H */
