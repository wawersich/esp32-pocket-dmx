/*
 * pdmx_net: home network (station) with the node's own WLAN "Pocket-DMX"
 * (password 12345678) for setup and for operation away from home, DNS answers
 * for the captive portal, mDNS name pocket-dmx.local.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PDMX_NET_HOSTNAME  "pocket-dmx"
#define PDMX_NET_AP_SSID   "Pocket-DMX"
/* The node's own WLAN is also used for operation away from home, so it is not open. A fixed,
 * documented password (owner, 2026-12-14): it only keeps passers-by out. */
#define PDMX_NET_AP_PASS   "12345678"
#define PDMX_NET_AP_IP     "192.168.4.1"

typedef enum {
    PDMX_NET_SETUP,         /* no home network stored: own WLAN only */
    PDMX_NET_CONNECTING,    /* trying the home network, own WLAN off */
    PDMX_NET_FALLBACK,      /* home network unreachable: own WLAN on, retrying */
    PDMX_NET_CONNECTED,     /* in the home network */
} pdmx_net_state_t;

typedef struct {
    pdmx_net_state_t state;
    const char *mode;       /* protocol value: "sta" | "ap" | "apsta" */
    char ssid[33];          /* stored home network, "" if none */
    char ip[16];
    bool has_rssi;
    int rssi;
    const char *err;        /* why the last attempt failed: "auth", "notfound", "other"; NULL = none */
} pdmx_net_status_t;

typedef struct {
    char ssid[33];
    int rssi;
} pdmx_net_ap_t;

/* Credentials come from pdmx_store; NVS must be initialised. */
esp_err_t pdmx_net_start(void);

void pdmx_net_get_status(pdmx_net_status_t *st);
/* Increases whenever the status changes (connected, lost, own WLAN on/off, failed attempt). */
uint32_t pdmx_net_generation(void);

/* Visible networks, strongest first. fresh = run a new scan (about 2 s, blocking). */
int pdmx_net_scan(bool fresh, pdmx_net_ap_t *out, int max);

/* Store a new home network and connect to it shortly afterwards (no restart). */
esp_err_t pdmx_net_set_credentials(const char *ssid, const char *pass);

/* True if an HTTP Host header names this node (mDNS name or one of its addresses). */
bool pdmx_net_is_own_host(const char *host);

#ifdef __cplusplus
}
#endif
