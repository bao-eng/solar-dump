#ifndef HEAT_CTRL_H
#define HEAT_CTRL_H

#include <stdbool.h>
#include <stdint.h>

enum hc_mode {
    HC_AUTO = 0,    /* solar-surplus regulated (default) */
    HC_FORCED,      /* forced heating, drives 100 % duty */
};

struct heat_ctrl_status {
    enum hc_mode mode;
    uint8_t  pct;
    bool     overtemp;          /* MOSFET over-temp latch active */

    int32_t  tank_mc;
    bool     tank_valid;
    int64_t  tank_age_ms;

    int32_t  mosfet_mc;
    bool     mosfet_valid;
    int64_t  mosfet_age_ms;

    int32_t  shunt_ma;
    bool     shunt_valid;
    int64_t  shunt_age_ms;

    int32_t  vbat_mv;           /* resolved (shunt if fresh, else ADC) */

    int32_t  forced_remaining_s;
    int32_t  forced_target_mc;
};

int heat_ctrl_init(void);

/* Start forced heating. minutes<=0 or target_mc<=0 -> use stored defaults. */
int heat_ctrl_force_start(int32_t minutes, int32_t target_mc);
void heat_ctrl_force_stop(void);

/* Force the heater off and hold it off (e.g. during an OTA flash). While
 * inhibited the control loop keeps duty at 0 regardless of mode. */
void heat_ctrl_set_inhibit(bool on);

void heat_ctrl_get_status(struct heat_ctrl_status *out);

void heat_ctrl_log_set(bool on);
bool heat_ctrl_log_get(void);

#endif /* HEAT_CTRL_H */
