#include "pdmx_dmx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/rmt_rx.h"
#include "driver/uart.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define DMX_UART        UART_NUM_1
#define DMX_TX_GPIO     GPIO_NUM_4
#define DMX_DIR_GPIO    GPIO_NUM_6     /* RS485 DE+RE: high = transmit */
#define TEST_UART       UART_NUM_2     /* self-test: reads GPIO4 through the GPIO matrix */
#define DMX_TASK_PRIO   20
#define DMX_TASK_CORE   1
#define DMX_MIN_GAP_US  1204           /* E1.11: shortest allowed break-to-break time */
#define DMX_SEND_GAP_US 1250    /* what the sender keeps: the minimum plus a margin */

static const char *TAG = "dmx";

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static uint8_t s_pending[PDMX_UNIVERSE];   /* written by the application */
static pdmx_dmx_cfg_t s_cfg;               /* guarded by s_lock */
static uint8_t s_tx[1 + PDMX_UNIVERSE];    /* start code + slots, owned by the task */
static volatile uint32_t s_frames;
static volatile uint32_t s_max_gap_us;     /* longest break-to-break time since the last query */
static volatile uint32_t s_universe_gen;   /* counts pdmx_dmx_set_universe calls */
static SemaphoreHandle_t s_test_mutex;
static TaskHandle_t s_task;                 /* sender task, notified on config changes */

/* ---------- sender ---------- */

static void dmx_task(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    s_tx[0] = 0x00;                         /* start code: dimmer data */
    int64_t last_break = 0;                 /* start of the previous BREAK */

    for (;;) {
        taskENTER_CRITICAL(&s_lock);
        uint16_t slots = pdmx_frame_slots(&s_cfg);
        memcpy(&s_tx[1], s_pending, slots);
        taskEXIT_CRITICAL(&s_lock);

        /* the previous frame must be completely on the line (last stop bit) */
        uart_wait_tx_done(DMX_UART, pdMS_TO_TICKS(50));

        /* A late task (flash write, WiFi) restarts the raster at once; even then two BREAKs must
         * not come closer than the standard allows (a short frame lasts only about 1 ms). */
        int64_t since = esp_timer_get_time() - last_break;
        if (since < DMX_SEND_GAP_US) {
            esp_rom_delay_us((uint32_t)(DMX_SEND_GAP_US - since));
        }
        int64_t now_break = esp_timer_get_time();
        if (last_break && now_break - last_break > s_max_gap_us) {
            s_max_gap_us = (uint32_t)(now_break - last_break);
        }
        last_break = now_break;

        /* BREAK and MARK AFTER BREAK by inverting the idle line; interrupts can only make them longer */
        uart_set_line_inverse(DMX_UART, UART_SIGNAL_TXD_INV);
        esp_rom_delay_us(PDMX_BREAK_US);
        uart_set_line_inverse(DMX_UART, 0);
        esp_rom_delay_us(PDMX_MAB_US);

        uart_write_bytes(DMX_UART, s_tx, (size_t)slots + 1);
        s_frames++;

        /* Wait until one period after the last raster point. A config change (notification)
         * re-reads the interval and waits out the rest of the NEW period, so a switch from a slow
         * to a fast rate takes effect at once, but frames are never sent closer than one period. */
        for (;;) {
            taskENTER_CRITICAL(&s_lock);
            TickType_t period = pdMS_TO_TICKS(s_cfg.interval_ms);
            taskEXIT_CRITICAL(&s_lock);
            TickType_t now = xTaskGetTickCount();
            TickType_t left = (TickType_t)(wake + period) - now;
            if (left == 0 || left > period) {
                wake = now;                 /* due, or late: restart the raster instead of a burst */
                break;
            }
            if (ulTaskNotifyTake(pdTRUE, left) == 0) {
                wake += period;             /* normal case: keep the raster exact */
                break;
            }
        }
    }
}

esp_err_t pdmx_dmx_start(const pdmx_dmx_cfg_t *cfg)
{
    s_test_mutex = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_test_mutex, ESP_ERR_NO_MEM, TAG, "mutex");

    s_cfg = *cfg;
    pdmx_dmx_cfg_normalize(&s_cfg);

    /* transceiver permanently in transmit direction */
    gpio_config_t dir = {.pin_bit_mask = 1ULL << DMX_DIR_GPIO, .mode = GPIO_MODE_OUTPUT};
    ESP_RETURN_ON_ERROR(gpio_config(&dir), TAG, "direction pin");
    gpio_set_level(DMX_DIR_GPIO, 1);

    const uart_config_t uc = {
        .baud_rate = 250000,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_2,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    /* RX buffer is mandatory (> FIFO size) even though nothing is received; TX buffer 0 = blocking writes */
    ESP_RETURN_ON_ERROR(uart_driver_install(DMX_UART, 256, 0, 0, NULL, ESP_INTR_FLAG_IRAM), TAG, "uart install");
    ESP_RETURN_ON_ERROR(uart_param_config(DMX_UART, &uc), TAG, "uart config");
    ESP_RETURN_ON_ERROR(uart_set_pin(DMX_UART, DMX_TX_GPIO, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE),
                        TAG, "uart pins");

    BaseType_t ok = xTaskCreatePinnedToCore(dmx_task, "dmx", 3072, NULL, DMX_TASK_PRIO, &s_task, DMX_TASK_CORE);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    ESP_LOGI(TAG, "sending: addr %u, %u slots, every %u ms", s_cfg.addr, pdmx_frame_slots(&s_cfg), s_cfg.interval_ms);
    return ESP_OK;
}

void pdmx_dmx_set_config(const pdmx_dmx_cfg_t *cfg)
{
    pdmx_dmx_cfg_t c = *cfg;
    pdmx_dmx_cfg_normalize(&c);
    taskENTER_CRITICAL(&s_lock);
    s_cfg = c;
    taskEXIT_CRITICAL(&s_lock);
    if (s_task) {
        xTaskNotifyGive(s_task);
    }
}

void pdmx_dmx_set_universe(const uint8_t universe[PDMX_UNIVERSE])
{
    taskENTER_CRITICAL(&s_lock);
    memcpy(s_pending, universe, PDMX_UNIVERSE);
    s_universe_gen++;
    taskEXIT_CRITICAL(&s_lock);
}

void pdmx_dmx_get_channels(uint16_t addr, uint8_t out[PDMX_FIXTURE_CHANNELS])
{
    if (addr < PDMX_ADDR_MIN || addr > PDMX_ADDR_MAX) {
        memset(out, 0, PDMX_FIXTURE_CHANNELS);
        return;
    }
    taskENTER_CRITICAL(&s_lock);
    memcpy(out, &s_pending[addr - 1], PDMX_FIXTURE_CHANNELS);
    taskEXIT_CRITICAL(&s_lock);
}

uint32_t pdmx_dmx_max_gap_us(void)
{
    uint32_t g = s_max_gap_us;
    s_max_gap_us = 0;                       /* a lost maximum between these two lines does not matter */
    return g;
}

float pdmx_dmx_fps(void)
{
    static uint32_t last_frames;
    static int64_t last_us;
    int64_t now = esp_timer_get_time();
    uint32_t frames = s_frames;
    float fps = last_us ? (float)(frames - last_frames) * 1e6f / (float)(now - last_us) : 0.0f;
    last_frames = frames;
    last_us = now;
    return fps;
}

/* ---------- self-test: timing with RMT ---------- */

typedef struct {
    uint32_t break_us;
    uint32_t mab_us;
    int64_t end_us;                     /* when the capture ended (idle detected) */
} capture_t;

typedef struct {
    rmt_channel_handle_t chan;
    rmt_receive_config_t rc;
    rmt_symbol_word_t buf[96];
    QueueHandle_t queue;
    volatile int rearm;                 /* captures still to start from the ISR */
    int state;                          /* 0: look for BREAK, 1: next high is MAB, 2: done */
    capture_t cur;
} timing_ctx_t;

static void timing_level(timing_ctx_t *t, unsigned level, unsigned dur)
{
    if (dur == 0) {
        return;                             /* end marker */
    }
    if (t->state == 0 && level == 0 && dur >= 60) {
        t->cur.break_us = dur;              /* only a BREAK is low this long (data: max 36 µs) */
        t->state = 1;
    } else if (t->state == 1 && level == 1) {
        t->cur.mab_us = dur;
        t->state = 2;
    }
}

static bool timing_isr(rmt_channel_handle_t chan, const rmt_rx_done_event_data_t *ed, void *arg)
{
    timing_ctx_t *t = arg;
    for (size_t i = 0; i < ed->num_symbols && t->state < 2; i++) {
        timing_level(t, ed->received_symbols[i].level0, ed->received_symbols[i].duration0);
        timing_level(t, ed->received_symbols[i].level1, ed->received_symbols[i].duration1);
    }
    if (!ed->flags.is_last) {
        return false;
    }
    BaseType_t woken = pdFALSE;
    t->cur.end_us = esp_timer_get_time();
    if (t->state == 2) {
        xQueueSendFromISR(t->queue, &t->cur, &woken);
    }
    t->state = 0;
    memset(&t->cur, 0, sizeof(t->cur));
    if (t->rearm > 0) {
        t->rearm--;
        rmt_receive(chan, t->buf, sizeof(t->buf), &t->rc);   /* allowed from the ISR */
    }
    return woken == pdTRUE;
}

static esp_err_t measure_timing(pdmx_selftest_t *r, uint16_t interval_ms)
{
    const int captures = interval_ms >= 500 ? 4 : 7;
    timing_ctx_t *t = calloc(1, sizeof(*t));
    ESP_RETURN_ON_FALSE(t, ESP_ERR_NO_MEM, TAG, "timing ctx");
    esp_err_t ret = ESP_OK;

    t->queue = xQueueCreate(captures + 2, sizeof(capture_t));
    rmt_rx_channel_config_t cc = {
        .gpio_num = DMX_TX_GPIO,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 1000000,           /* 1 µs per tick */
        .mem_block_symbols = 48,
    };
    t->rc.signal_range_min_ns = 1000;       /* ignore glitches below 1 µs */
    t->rc.signal_range_max_ns = 400000;     /* 400 µs without an edge ends a capture (BREAK is 176 µs) */
    t->rc.flags.en_partial_rx = 1;          /* frames can be longer than the buffer; we only need the start */

    if (!t->queue) {
        ret = ESP_ERR_NO_MEM;
        goto out;
    }
    ESP_GOTO_ON_ERROR(rmt_new_rx_channel(&cc, &t->chan), out, TAG, "rmt channel");
    rmt_rx_event_callbacks_t cbs = {.on_recv_done = timing_isr};
    ESP_GOTO_ON_ERROR(rmt_rx_register_event_callbacks(t->chan, &cbs, t), out_del, TAG, "rmt callbacks");
    ESP_GOTO_ON_ERROR(rmt_enable(t->chan), out_del, TAG, "rmt enable");

    /*
     * The first capture may start in the middle of a frame and then has no BREAK; it is
     * dropped. Later captures are re-armed in the ISR right after the previous frame ended.
     */
    t->rearm = captures;
    ESP_GOTO_ON_ERROR(rmt_receive(t->chan, t->buf, sizeof(t->buf), &t->rc), out_dis, TAG, "rmt receive");

    capture_t c;
    int64_t prev_end = 0;
    int got = 0;
    uint32_t gaps[8];
    int ngaps = 0;
    TickType_t wait = pdMS_TO_TICKS(interval_ms * 2 + 100);
    while (got < captures && xQueueReceive(t->queue, &c, wait) == pdTRUE) {
        /* the first capture may have started inside a BREAK: its end time counts, its lengths do not */
        if (got++ > 0) {
            if (r->break_us == 0 || c.break_us < r->break_us) {
                r->break_us = c.break_us;
            }
            if (r->mab_us == 0 || c.mab_us < r->mab_us) {
                r->mab_us = c.mab_us;
            }
        }
        if (prev_end && ngaps < (int)(sizeof(gaps) / sizeof(gaps[0]))) {
            gaps[ngaps++] = (uint32_t)(c.end_us - prev_end);
        }
        prev_end = c.end_us;
    }
    /* The median is the rate; one frame delayed by a flash write or WiFi interrupt only
     * shortens a single gap. The shortest gap is checked separately against the DMX minimum. */
    for (int i = 1; i < ngaps; i++) {
        for (int j = i; j > 0 && gaps[j - 1] > gaps[j]; j--) {
            uint32_t tmp = gaps[j];
            gaps[j] = gaps[j - 1];
            gaps[j - 1] = tmp;
        }
    }
    if (ngaps > 0) {
        r->interval_us = gaps[ngaps / 2];
        r->min_gap_us = gaps[0];
    }
    t->rearm = 0;
    /* a capture armed before rearm was cleared ends within one frame; then no ISR can run any more */
    vTaskDelay(pdMS_TO_TICKS(interval_ms * 2 + 10));

out_dis:
    rmt_disable(t->chan);
out_del:
    rmt_del_channel(t->chan);
out:
    if (t->queue) {
        vQueueDelete(t->queue);
    }
    free(t);
    return ret;
}

/* ---------- self-test: data with UART2 ---------- */

static bool frame_matches(const uint8_t *rx, size_t n, uint16_t slots)
{
    uint8_t expect[1 + PDMX_UNIVERSE];
    expect[0] = 0x00;
    taskENTER_CRITICAL(&s_lock);
    memcpy(&expect[1], s_pending, slots);
    taskEXIT_CRITICAL(&s_lock);

    if (n == (size_t)slots + 2 && rx[0] == 0x00) {
        rx++;                               /* the BREAK itself may arrive as an extra 0x00 */
        n--;
    }
    return n == (size_t)slots + 1 && memcmp(rx, expect, n) == 0;
}

static esp_err_t compare_data(pdmx_selftest_t *r, uint16_t slots, uint16_t interval_ms)
{
    const size_t cap = PDMX_UNIVERSE + 8;
    const int want = interval_ms >= 500 ? 3 : 5;
    uint8_t *buf = malloc(cap);
    QueueHandle_t q = NULL;
    ESP_RETURN_ON_FALSE(buf, ESP_ERR_NO_MEM, TAG, "rx buffer");

    const uart_config_t uc = {
        .baud_rate = 250000,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_2,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    esp_err_t err = uart_driver_install(TEST_UART, 2048, 0, 32, &q, ESP_INTR_FLAG_IRAM);
    if (err != ESP_OK) {
        free(buf);
        return err;
    }
    /* RX only through the GPIO matrix: the pin keeps driving UART1's TX signal */
    if ((err = uart_param_config(TEST_UART, &uc)) != ESP_OK ||
        (err = uart_set_pin(TEST_UART, UART_PIN_NO_CHANGE, DMX_TX_GPIO, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE)) != ESP_OK) {
        goto out;
    }
    gpio_input_enable(DMX_TX_GPIO);
    uart_flush_input(TEST_UART);
    xQueueReset(q);

    size_t n = 0;
    bool collecting = false;
    int attempts = 0;
    uart_event_t ev;
    TickType_t wait = pdMS_TO_TICKS(interval_ms * 2 + 100);
    while (r->frames < want && attempts < want * 3 && xQueueReceive(q, &ev, wait) == pdTRUE) {
        switch (ev.type) {
        case UART_BREAK:
            if (collecting) {               /* everything since the last BREAK is one frame */
                attempts++;
                if (frame_matches(buf, n, slots)) {
                    r->frames++;
                } else {
                    r->mismatches++;
                }
            }
            collecting = true;
            n = 0;
            break;
        case UART_DATA: {
            uint8_t tmp[128];
            size_t left = ev.size;
            while (left > 0) {
                int got = uart_read_bytes(TEST_UART, tmp, left > sizeof(tmp) ? sizeof(tmp) : left, 0);
                if (got <= 0) {
                    break;
                }
                if (collecting && n + (size_t)got <= cap) {
                    memcpy(&buf[n], tmp, (size_t)got);
                    n += (size_t)got;
                }
                left -= (size_t)got;
            }
            break;
        }
        case UART_FIFO_OVF:
        case UART_BUFFER_FULL:
            uart_flush_input(TEST_UART);
            xQueueReset(q);
            collecting = false;
            break;
        default:
            break;                          /* frame errors are expected at each BREAK */
        }
    }

out:
    uart_driver_delete(TEST_UART);         /* releases only UART2's input; GPIO4 output is untouched */
    free(buf);
    return err;
}

/* measure_timing() creates an RMT channel and therefore has to run on PDMX_RMT_CORE */
typedef struct {
    pdmx_selftest_t *r;
    uint16_t interval_ms;
    esp_err_t err;
    SemaphoreHandle_t done;
} timing_job_t;

static void timing_task(void *arg)
{
    timing_job_t *j = arg;
    j->err = measure_timing(j->r, j->interval_ms);
    xSemaphoreGive(j->done);
    vTaskDelete(NULL);
}

static esp_err_t measure_timing_pinned(pdmx_selftest_t *r, uint16_t interval_ms)
{
    timing_job_t j = {.r = r, .interval_ms = interval_ms, .err = ESP_FAIL, .done = xSemaphoreCreateBinary()};
    ESP_RETURN_ON_FALSE(j.done, ESP_ERR_NO_MEM, TAG, "semaphore");
    esp_err_t err = ESP_ERR_NO_MEM;
    if (xTaskCreatePinnedToCore(timing_task, "dmxtest", 4096, &j, uxTaskPriorityGet(NULL), NULL, PDMX_RMT_CORE) == pdPASS) {
        xSemaphoreTake(j.done, portMAX_DELAY);
        err = j.err;
    }
    vSemaphoreDelete(j.done);
    return err;
}

/* ---------- self-test ---------- */

esp_err_t pdmx_dmx_selftest(pdmx_selftest_t *r)
{
    memset(r, 0, sizeof(*r));
    ESP_RETURN_ON_FALSE(s_test_mutex, ESP_ERR_INVALID_STATE, TAG, "not started");
    xSemaphoreTake(s_test_mutex, portMAX_DELAY);

    taskENTER_CRITICAL(&s_lock);
    pdmx_dmx_cfg_t cfg = s_cfg;
    taskEXIT_CRITICAL(&s_lock);
    r->slots = pdmx_frame_slots(&cfg);

    esp_err_t err = measure_timing_pinned(r, cfg.interval_ms);
    uint32_t gen = s_universe_gen;
    if (err == ESP_OK) {
        err = compare_data(r, r->slots, cfg.interval_ms);
    }
    /* a differing frame only counts as error if the values did not change during the test */
    bool changed = gen != s_universe_gen;
    xSemaphoreGive(s_test_mutex);

    uint32_t want_us = (uint32_t)cfg.interval_ms * 1000;
    uint32_t diff = r->interval_us > want_us ? r->interval_us - want_us : want_us - r->interval_us;
    r->timing_ok = r->break_us >= 92 && r->mab_us >= 12 && r->interval_us > 0 && diff <= 1000 &&
                  r->min_gap_us >= DMX_MIN_GAP_US;
    r->data_ok = r->frames >= 3 && (r->mismatches == 0 || changed);
    r->ok = err == ESP_OK && r->timing_ok && r->data_ok;

    r->min_gap_limit_us = DMX_MIN_GAP_US;
    /* the page builds its own text from result and the numbers; keep this order in docs/protocol.md */
    if (err != ESP_OK) {
        r->result = "not_run";
        snprintf(r->msg, sizeof(r->msg), "Self-test could not run (%s).", esp_err_to_name(err));
    } else if (r->break_us == 0) {
        r->result = "no_signal";
        snprintf(r->msg, sizeof(r->msg), "No DMX signal measured at the output.");
    } else if (r->data_ok && r->min_gap_us < DMX_MIN_GAP_US) {
        r->result = "gap";
        snprintf(r->msg, sizeof(r->msg),
                 "DMX signal faulty: two frames too close together (%lu µs, at least %d µs allowed).",
                 (unsigned long)r->min_gap_us, DMX_MIN_GAP_US);
    } else {
        r->result = r->ok ? "ok" : "bad";
        snprintf(r->msg, sizeof(r->msg),
                 "%s: BREAK %lu µs, MAB %lu µs, interval %lu.%lu ms, %d of %d frames correct. "
                 "Measured at the chip, without cable and fixture.",
                 r->ok ? "DMX signal OK" : "DMX signal faulty",
                 (unsigned long)r->break_us, (unsigned long)r->mab_us,
                 (unsigned long)(r->interval_us / 1000), (unsigned long)(r->interval_us % 1000 / 100),
                 r->frames, r->frames + r->mismatches);
    }
    ESP_LOGI(TAG, "self-test %s: break %lu us, mab %lu us, interval %lu us (want %lu, shortest %lu), frames ok %d, bad %d, slots %u",
             r->ok ? "PASSED" : "FAILED", (unsigned long)r->break_us, (unsigned long)r->mab_us,
             (unsigned long)r->interval_us, (unsigned long)want_us, (unsigned long)r->min_gap_us, r->frames, r->mismatches, r->slots);
    return err;
}
