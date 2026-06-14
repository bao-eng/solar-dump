#ifndef WIFI_H
#define WIFI_H

#include <stdbool.h>
#include <stddef.h>

/* Bring up the WiFi stack (netif/event loop). If credentials are stored in
 * NVS, begin connecting in STA mode. Returns 0 on success. */
int wifi_init(void);

/* Store SSID + password in NVS and (re)connect. */
int wifi_set_credentials(const char *ssid, const char *pass);

/* Trigger a reconnect using stored credentials. */
int wifi_connect(void);

bool wifi_is_connected(void);

/* Fill buf with the current IPv4 ("0.0.0.0" if not connected). */
void wifi_get_ip(char *buf, size_t len);

/* Fill buf with the stored SSID ("" if none). */
void wifi_get_ssid(char *buf, size_t len);

#endif /* WIFI_H */
