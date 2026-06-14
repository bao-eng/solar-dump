#ifndef STATUS_LED_H
#define STATUS_LED_H

enum led_state {
    LED_HEALTHY = 0,  /* green heartbeat  */
    LED_HEATING,      /* yellow heartbeat */
    LED_ERROR,        /* fast red flash   */
};

/* Configure the RGB LED and start the rendering task (defaults to HEALTHY). */
int status_led_init(void);

/* Set the state shown by the LED. Cheap; called from the control loop. */
void status_led_set_state(enum led_state s);

#endif /* STATUS_LED_H */
