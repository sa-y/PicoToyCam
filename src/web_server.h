#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include <stdbool.h>

/**
 * Start the lightweight HTTP server on WEB_SERVER_PORT (port 80).
 * Returns true on success.
 */
bool web_server_start(void);

/**
 * Stop the HTTP server, close all active connections, and release any open
 * FatFs file handles.
 */
void web_server_stop(void);

/**
 * Return true if the HTTP server is currently listening.
 */
bool web_server_is_running(void);

#endif /* WEB_SERVER_H */
