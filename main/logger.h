#ifndef LOGGER_H
#define LOGGER_H

/* Start the periodic CSV logging task (writes one row every CSV period to
 * /sdcard/YYYY-MM-DD.csv). Safe to call even if the SD card is absent. */
int logger_init(void);

/* Append a timestamped line to /sdcard/events.txt and echo to the console.
 * Power-loss-safe: the line is flushed + fsync'd before returning. */
void logger_event(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif /* LOGGER_H */
