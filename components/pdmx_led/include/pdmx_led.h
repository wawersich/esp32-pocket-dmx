/* pdmx_led: status LED on GPIO21 (XIAO user LED, active low) and the
 * optional WS2812 RGB LED on GPIO1 (carrier board V2). */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PDMX_LED_OFF,
    PDMX_LED_ON,             /* in the home network */
    PDMX_LED_SLOW,           /* connecting to the home network */
    PDMX_LED_FAST,           /* setup WLAN on, no home network */
    PDMX_LED_DOUBLE,         /* DMX self-test failed: two short flashes, pause */
} pdmx_led_pattern_t;

esp_err_t pdmx_led_start(void);
void pdmx_led_set(pdmx_led_pattern_t p);

#ifdef __cplusplus
}
#endif
