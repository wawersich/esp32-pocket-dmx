/*
 * pdmx_web: HTTP server with the page, the WebSocket /ws and the /api endpoints.
 * Application logic stays outside; it is reached through the callbacks below.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const uint8_t *index_gz;          /* the page, gzip-compressed */
    size_t index_gz_len;
    /* web server task: a WebSocket client finished its handshake */
    void (*on_ws_open)(int fd);
    /* web server task: a text message arrived (NUL-terminated) */
    void (*on_ws_message)(int fd, const char *data, size_t len);
    /* web server task: run the DMX self-test, return a malloc'd JSON answer */
    char *(*on_selftest)(void);
    /* web server task: the answer to /api/reboot was sent */
    void (*on_reboot)(void);
} pdmx_web_config_t;

esp_err_t pdmx_web_start(const pdmx_web_config_t *cfg);

/* Send a JSON text to one WebSocket client; takes ownership of json (free()). Any task.
 * Returns false if it could not be queued (web server busy). */
bool pdmx_web_send(int fd, char *json);

/* Send a JSON text to all WebSocket clients; takes ownership of json (free()). Any task.
 * Returns false if it could not be queued (web server busy). */
bool pdmx_web_broadcast(char *json);

#ifdef __cplusplus
}
#endif
