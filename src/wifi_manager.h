#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
  WIFI_STATE_OFF = 0,
  WIFI_STATE_CONNECTING,
  WIFI_STATE_STA_READY,
  WIFI_STATE_AP_READY,
  WIFI_STATE_ERROR,
} wifi_state_t;

/**
 * Callback polled during blocking STA connection wait.
 * Return true to abort the connection attempt immediately (e.g. mode changed).
 */
typedef bool (*wifi_abort_cb_t)(void);

/**
 * Start hybrid Wi-Fi:
 * 1. Load /wifi.cfg from SD card (falling back to app_config.h defaults).
 * 2. If STA SSID is configured, try STA connection up to WIFI_STA_CONNECT_TIMEOUT_MS.
 * 3. On STA failure/timeout/unconfigured, start SoftAP + DHCP server.
 * 4. Start mDNS responder (<hostname>.local) on the active interface.
 */
bool wifi_manager_start(wifi_abort_cb_t abort_cb);

/**
 * Stop mDNS, DHCP server (if active), and Wi-Fi STA/AP interfaces.
 */
void wifi_manager_stop(void);

/**
 * Poll CYW43 driver and lwIP stack (must be called periodically in viewer mode).
 */
void wifi_manager_poll(void);

/**
 * Return the current Wi-Fi manager state.
 */
wifi_state_t wifi_manager_get_state(void);

/**
 * Format the active IPv4 address string (e.g. "192.168.4.1") into buf.
 */
void wifi_manager_get_ip_str(char *buf, size_t size);

/**
 * Return the configured mDNS hostname (without ".local").
 */
const char *wifi_manager_get_hostname(void);

#endif /* WIFI_MANAGER_H */
