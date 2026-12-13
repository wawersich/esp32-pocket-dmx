#include "pdmx_led.h"

#include "pdmx_core.h"

#include <stdbool.h>

#include "driver/gpio.h"
#include "driver/rmt_tx.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define LED_GPIO GPIO_NUM_21
#define RGB_GPIO GPIO_NUM_1     /* WS2812 on the carrier board from V2 on */
#define RGB_RES_HZ 10000000     /* 0.1 us per RMT tick */
#define STEP_MS  100

static const char *TAG = "led";
static volatile pdmx_led_pattern_t s_pattern = PDMX_LED_SLOW;

/* one bit per 100 ms step, 20 steps = 2 s cycle; bit set = LED on */
static uint32_t pattern_bits(pdmx_led_pattern_t p)
{
    switch (p) {
    case PDMX_LED_ON:     return 0xFFFFF;
    case PDMX_LED_SLOW:   return 0x003FF;     /* 1 s on, 1 s off */
    case PDMX_LED_FAST:   return 0x33333;     /* 200 ms on/off */
    case PDMX_LED_DOUBLE: return 0x00005;     /* on, off, on, then pause */
    default:              return 0;
    }
}

/* ---------- WS2812 RGB LED (optional, carrier board V2) ---------- */

static rmt_channel_handle_t s_rgb_chan;
static rmt_encoder_handle_t s_rgb_enc;

static esp_err_t rgb_init(void)
{
    rmt_tx_channel_config_t cc = {
        .gpio_num = RGB_GPIO,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = RGB_RES_HZ,
        .mem_block_symbols = 64,
        .trans_queue_depth = 2,
    };
    ESP_RETURN_ON_ERROR(rmt_new_tx_channel(&cc, &s_rgb_chan), TAG, "rmt channel");
    /* WS2812 bit timing: 0 = 0.3 us high + 0.9 us low, 1 = 0.9 us high + 0.3 us low */
    rmt_bytes_encoder_config_t ec = {
        .bit0 = {.level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9},
        .bit1 = {.level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3},
        .flags.msb_first = 1,
    };
    ESP_RETURN_ON_ERROR(rmt_new_bytes_encoder(&ec, &s_rgb_enc), TAG, "rmt encoder");
    return rmt_enable(s_rgb_chan);
}

/* The line idles low between calls, which is the WS2812 reset/latch condition. */
static void rgb_set(uint8_t r, uint8_t g, uint8_t b)
{
    if (!s_rgb_chan) return;
    const uint8_t grb[3] = {g, r, b};
    rmt_transmit_config_t tc = {.loop_count = 0};
    if (rmt_transmit(s_rgb_chan, s_rgb_enc, grb, sizeof grb, &tc) == ESP_OK) {
        rmt_tx_wait_all_done(s_rgb_chan, 10);
    }
}

static void led_task(void *arg)
{
    /* this task is pinned to PDMX_RMT_CORE, see there */
    if (rgb_init() != ESP_OK) {
        ESP_LOGW(TAG, "RGB LED not available");
        s_rgb_chan = NULL;
    }
    /* hardware check for the RGB LED: red, green, blue for one second each */
    static const uint8_t test[3][3] = {{40, 0, 0}, {0, 40, 0}, {0, 0, 40}};
    for (int i = 0; i < 3; i++) {
        rgb_set(test[i][0], test[i][1], test[i][2]);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    /* provisional: the RGB LED mirrors the status pattern in dim white */
    bool last = false;
    rgb_set(0, 0, 0);
    for (int step = 0;; step = (step + 1) % 20) {
        bool on = (pattern_bits(s_pattern) >> step) & 1;
        gpio_set_level(LED_GPIO, on ? 0 : 1);   /* active low */
        if (on != last) {
            rgb_set(on ? 12 : 0, on ? 12 : 0, on ? 12 : 0);
            last = on;
        }
        vTaskDelay(pdMS_TO_TICKS(STEP_MS));
    }
}

esp_err_t pdmx_led_start(void)
{
    gpio_config_t c = {.pin_bit_mask = 1ULL << LED_GPIO, .mode = GPIO_MODE_OUTPUT};
    ESP_RETURN_ON_ERROR(gpio_config(&c), TAG, "gpio");
    gpio_set_level(LED_GPIO, 1);
    ESP_RETURN_ON_FALSE(xTaskCreatePinnedToCore(led_task, "led", 3072, NULL, 2, NULL, PDMX_RMT_CORE) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "task");
    return ESP_OK;
}

void pdmx_led_set(pdmx_led_pattern_t p)
{
    s_pattern = p;
}
