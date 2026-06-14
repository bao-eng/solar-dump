#ifndef RTC_H
#define RTC_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

/* Init I2C master and probe the SD2405 RTC (DFR0469). Returns 0 on success.
 * On success the system clock (settimeofday) is seeded from the RTC. */
int rtc_begin(void);

bool rtc_present(void);

/* Read current time into *out (UTC, broken down). Returns 0 on success. */
int rtc_get(struct tm *out);

/* Write *in to the RTC and the system clock. Returns 0 on success. */
int rtc_set(const struct tm *in);

/* Format "YYYY-MM-DD HH:MM:SS" into buf using the system clock. */
void rtc_now_str(char *buf, size_t len);

/* Format "YYYY-MM-DD" into buf using the system clock. */
void rtc_today_str(char *buf, size_t len);

/* Format "YYYY-MM" into buf using the system clock (monthly log filenames). */
void rtc_month_str(char *buf, size_t len);

#endif /* RTC_H */
