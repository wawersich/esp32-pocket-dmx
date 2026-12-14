/*
 * pdmx_dmx: DMX512 sender on UART1 (TX = GPIO4, RS485 direction = GPIO6)
 * and a self-test that reads the output back at the chip pin.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "pdmx_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Start the sender task; frames go out continuously from then on. */
esp_err_t pdmx_dmx_start(const pdmx_dmx_cfg_t *cfg);

/* New frame length / rate; takes effect with the next frame. */
void pdmx_dmx_set_config(const pdmx_dmx_cfg_t *cfg);

/* Copy a complete universe into the send buffer (picked up by the next frame). */
void pdmx_dmx_set_universe(const uint8_t universe[PDMX_UNIVERSE]);

/* Read the 18 lamp channels back from the send buffer. */
void pdmx_dmx_get_channels(uint16_t addr, uint8_t out[PDMX_FIXTURE_CHANNELS]);

/* Frames per second since the previous call (single caller). */
float pdmx_dmx_fps(void);

/* Longest break-to-break time since the previous call (single caller), in µs. */
uint32_t pdmx_dmx_max_gap_us(void);

typedef struct {
    bool ok;
    bool timing_ok;
    bool data_ok;
    int frames;                       /* frames compared byte by byte */
    int mismatches;                   /* frames that differed from the send buffer */
    uint32_t break_us;                /* shortest BREAK measured */
    uint32_t mab_us;                  /* shortest MARK AFTER BREAK measured */
    uint32_t interval_us;             /* typical (median) break-to-break time measured */
    uint32_t min_gap_us;              /* shortest break-to-break time measured */
    uint16_t slots;                   /* data slots per frame expected */
    uint32_t min_gap_limit_us;        /* shortest break-to-break time the standard allows */
    const char *result;               /* "ok", "bad", "no_signal", "gap" or "not_run" (page builds its text) */
    char msg[200];                    /* English summary for logs and as fallback */
} pdmx_selftest_t;

/* Measure timing (RMT) and compare data (UART2) on GPIO4. Blocks for a few frames. */
esp_err_t pdmx_dmx_selftest(pdmx_selftest_t *res);

#ifdef __cplusplus
}
#endif
