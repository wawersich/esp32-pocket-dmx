/*
 * pdmx_store: settings, last light state (debounced) and scenes in NVS.
 * Unknown or damaged data falls back to defaults; nothing here may crash the node.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "pdmx_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PDMX_SSID_MAX 32
#define PDMX_PASS_MAX 64

/* Initialise NVS (erases it if its layout is unusable) and start the writer task. */
esp_err_t pdmx_store_init(void);

/* DMX settings; defaults when nothing is stored. */
void pdmx_store_load_dmx_cfg(pdmx_dmx_cfg_t *cfg);
esp_err_t pdmx_store_save_dmx_cfg(const pdmx_dmx_cfg_t *cfg);

/* Home network. Returns false if none is stored. ssid/pass need +1 for the terminator. */
bool pdmx_store_load_wifi(char ssid[PDMX_SSID_MAX + 1], char pass[PDMX_PASS_MAX + 1], uint8_t *channel);
esp_err_t pdmx_store_save_wifi(const char *ssid, const char *pass);
esp_err_t pdmx_store_save_wifi_channel(uint8_t channel);

/* Last light state; false (and l untouched) if nothing valid is stored. */
bool pdmx_store_load_light(pdmx_light_t *l);
/* Remember the state; written 3 s after the last call. */
void pdmx_store_light_changed(const pdmx_light_t *l);
/* Write a pending state now (before a restart). */
void pdmx_store_flush(void);

/* Scenes: one NVS key per slot. */
void pdmx_store_load_scenes(pdmx_scenes_t *sc);
esp_err_t pdmx_store_save_scene(const pdmx_scenes_t *sc, int slot);
/* Write (or erase, if unused) every slot whose bit is set in `mask`, with one commit. */
esp_err_t pdmx_store_save_scenes(const pdmx_scenes_t *sc, uint32_t mask);

#ifdef __cplusplus
}
#endif
