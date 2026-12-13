#include "app.h"

#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "driver/temperature_sensor.h"
#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pdmx_core.h"
#include "pdmx_dmx.h"
#include "pdmx_led.h"
#include "pdmx_net.h"
#include "pdmx_store.h"
#include "pdmx_web.h"

#define TICK_MS          50      /* state broadcasts are coalesced to at most 20/s */
#define INFO_EVERY_MS    5000
#define FPS_EVERY_MS     1000

static const char *TAG = "app";

extern const uint8_t page_gz_start[] asm("_binary_index_html_gz_start");
extern const uint8_t page_gz_end[] asm("_binary_index_html_gz_end");

static SemaphoreHandle_t s_mx;             /* guards everything below */
static pdmx_light_t s_light;
static pdmx_scenes_t s_scenes;
static pdmx_dmx_cfg_t s_cfg;
static bool s_state_dirty;
static bool s_selftest_failed;
static float s_fps;
static bool s_has_temp;
static float s_temp;
static temperature_sensor_handle_t s_tsens;

/* ---------- helpers (caller holds s_mx) ---------- */

static void output_locked(void)
{
    uint8_t u[PDMX_UNIVERSE];
    pdmx_render_universe(&s_light, s_cfg.addr, u);
    pdmx_dmx_set_universe(u);
}

static void light_changed_locked(void)
{
    output_locked();
    pdmx_store_light_changed(&s_light);
    s_state_dirty = true;
}

static char *state_json_locked(void)
{
    uint8_t ch[PDMX_FIXTURE_CHANNELS];
    pdmx_dmx_get_channels(s_cfg.addr, ch);   /* read back from the DMX send buffer */
    return pdmx_json_state(&s_light, ch);
}

static char *info_json_locked(void)
{
    pdmx_net_status_t ns;
    pdmx_net_get_status(&ns);
    pdmx_info_t in = {
        .version = esp_app_get_description()->version,
        .ip = ns.ip,
        .has_rssi = ns.has_rssi,
        .rssi = ns.rssi,
        .has_temp = s_has_temp,
        .temp = s_temp,
        .uptime_s = (uint32_t)(esp_timer_get_time() / 1000000),
        .fps = s_fps,
        .ssid = ns.ssid,
        .mode = ns.mode,
        .cfg = s_cfg,
    };
    return pdmx_json_info(&in);
}

static void update_led(void)
{
    pdmx_net_status_t ns;
    pdmx_net_get_status(&ns);
    if (s_selftest_failed) {
        pdmx_led_set(PDMX_LED_DOUBLE);
    } else if (ns.state == PDMX_NET_CONNECTED) {
        pdmx_led_set(PDMX_LED_ON);
    } else if (ns.state == PDMX_NET_CONNECTING) {
        pdmx_led_set(PDMX_LED_SLOW);
    } else {
        pdmx_led_set(PDMX_LED_FAST);
    }
}

/* ---------- web callbacks (web server task) ---------- */

static void on_ws_open(int fd)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    char *state = state_json_locked();
    char *scenes = pdmx_json_scenes(&s_scenes);
    char *info = info_json_locked();
    xSemaphoreGive(s_mx);
    pdmx_web_send(fd, state);
    pdmx_web_send(fd, scenes);
    pdmx_web_send(fd, info);
}

static void on_ws_message(int fd, const char *data, size_t len)
{
    pdmx_msg_t m;
    const char *err = pdmx_msg_parse(data, len, &m);
    char *scenes = NULL, *info = NULL;

    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (!err) {
        switch (m.type) {
        case PDMX_MSG_SET:
            if (pdmx_light_apply(&s_light, &m)) {
                light_changed_locked();
            }
            break;

        case PDMX_MSG_SCENE: {
            uint32_t dirty = 0;                /* slots to write to flash */
            if (m.scene.op == PDMX_SCENE_SAVE) {
                pdmx_light_t v = s_light;
                if (m.scene.has_values) {
                    v.master = m.scene.master;
                    memcpy(v.spots, m.scene.spots, sizeof(v.spots));
                    memcpy(v.dims, m.scene.dims, sizeof(v.dims));
                }
                int slot = pdmx_scene_save(&s_scenes, m.scene.name, &v);
                if (slot < 0) {
                    err = "Höchstens 16 Szenen. Bitte erst eine löschen.";
                } else {
                    dirty = (uint32_t)1 << slot;
                    if (m.scene.has_to) {
                        dirty |= (uint32_t)pdmx_scene_move(&s_scenes, m.scene.name, m.scene.to);
                    }
                }
            } else if (m.scene.op == PDMX_SCENE_DELETE) {
                int slot = pdmx_scene_delete(&s_scenes, m.scene.name);
                if (slot < 0) {
                    err = "Diese Szene gibt es nicht mehr.";
                } else {
                    dirty = (uint32_t)1 << slot;
                }
            } else if (m.scene.op == PDMX_SCENE_MOVE) {
                int32_t changed = pdmx_scene_move(&s_scenes, m.scene.name, m.scene.to);
                if (changed < 0) {
                    err = "Diese Szene gibt es nicht mehr.";
                } else {
                    dirty = (uint32_t)changed;
                }
            } else if (pdmx_scene_load(&s_scenes, m.scene.name, &s_light)) {
                light_changed_locked();
            } else {
                err = "Diese Szene gibt es nicht mehr.";
            }
            if (dirty && pdmx_store_save_scenes(&s_scenes, dirty) != ESP_OK) {
                err = "Szene konnte nicht dauerhaft gespeichert werden.";
            }
            scenes = pdmx_json_scenes(&s_scenes);
            break;
        }

        case PDMX_MSG_CONFIG:
            if (pdmx_dmx_cfg_apply(&s_cfg, &m)) {
                pdmx_dmx_set_config(&s_cfg);
                if (pdmx_store_save_dmx_cfg(&s_cfg) != ESP_OK) {
                    err = "Einstellung konnte nicht dauerhaft gespeichert werden.";
                }
                output_locked();               /* the start address may have moved */
                s_state_dirty = true;
            }
            info = info_json_locked();         /* always answer, the page shows clamped values */
            break;
        }
    }
    xSemaphoreGive(s_mx);

    if (err) {
        ESP_LOGW(TAG, "message rejected: %s", err);
        pdmx_web_send(fd, pdmx_json_error(err));
        if (!scenes) {
            /* the page shows scene actions at once: after any rejected message it gets the real list */
            xSemaphoreTake(s_mx, portMAX_DELAY);
            char *list = pdmx_json_scenes(&s_scenes);
            xSemaphoreGive(s_mx);
            pdmx_web_send(fd, list);
        }
    }
    if (scenes) {
        pdmx_web_broadcast(scenes);
    }
    if (info) {
        pdmx_web_broadcast(info);
    }
}

static char *selftest_json(const pdmx_selftest_t *r)
{
    cJSON *o = cJSON_CreateObject();
    if (!o) {
        return NULL;
    }
    cJSON_AddBoolToObject(o, "ok", r->ok);
    cJSON_AddNumberToObject(o, "frames", r->frames);
    cJSON_AddNumberToObject(o, "mismatches", r->mismatches);
    cJSON_AddNumberToObject(o, "break_us", r->break_us);
    cJSON_AddNumberToObject(o, "mab_us", r->mab_us);
    cJSON_AddNumberToObject(o, "interval_us", r->interval_us);
    cJSON_AddNumberToObject(o, "min_gap_us", r->min_gap_us);
    cJSON_AddNumberToObject(o, "slots", r->slots);
    cJSON_AddStringToObject(o, "msg", r->msg);
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return s;
}

static bool run_selftest(pdmx_selftest_t *r)
{
    pdmx_dmx_selftest(r);
    xSemaphoreTake(s_mx, portMAX_DELAY);
    s_selftest_failed = !r->ok;
    xSemaphoreGive(s_mx);
    update_led();
    return r->ok;
}

static char *on_selftest(void)
{
    pdmx_selftest_t r;
    run_selftest(&r);
    return selftest_json(&r);
}

static void reboot_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(500));            /* let the HTTP answer go out */
    pdmx_store_flush();
    ESP_LOGI(TAG, "restarting on request");
    esp_restart();
}

static void on_reboot(void)
{
    xTaskCreate(reboot_task, "reboot", 3072, NULL, 5, NULL);
}

/* ---------- periodic work ---------- */

static void app_task(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    uint32_t fps_ms = 0, info_ms = 0;
    for (;;) {
        xTaskDelayUntil(&wake, pdMS_TO_TICKS(TICK_MS));
        fps_ms += TICK_MS;
        info_ms += TICK_MS;

        char *state = NULL, *info = NULL;
        if (fps_ms >= FPS_EVERY_MS) {
            fps_ms = 0;
            float fps = pdmx_dmx_fps();
            float t;
            bool has_t = s_tsens && temperature_sensor_get_celsius(s_tsens, &t) == ESP_OK;
            xSemaphoreTake(s_mx, portMAX_DELAY);
            s_fps = fps;
            s_has_temp = has_t;
            if (has_t) {
                s_temp = t;
            }
            xSemaphoreGive(s_mx);
        }
        xSemaphoreTake(s_mx, portMAX_DELAY);
        if (s_state_dirty) {
            s_state_dirty = false;
            state = state_json_locked();
        }
        if (info_ms >= INFO_EVERY_MS) {
            info_ms = 0;
            info = info_json_locked();
        }
        xSemaphoreGive(s_mx);

        if (state && !pdmx_web_broadcast(state)) {
            xSemaphoreTake(s_mx, portMAX_DELAY);
            s_state_dirty = true;                 /* web server busy: try again next tick */
            xSemaphoreGive(s_mx);
        }
        if (info) {
            pdmx_web_broadcast(info);
            update_led();
        }
    }
}

/* ---------- start ---------- */

esp_err_t app_start(void)
{
    s_mx = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_mx, ESP_ERR_NO_MEM, TAG, "mutex");

    /* Nothing below may stop the node: without storage it runs on defaults, without WLAN it still sends DMX. */
    esp_err_t err = pdmx_store_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "storage unavailable (%s), running on defaults", esp_err_to_name(err));
    }
    pdmx_store_load_dmx_cfg(&s_cfg);
    pdmx_light_init(&s_light);
    pdmx_store_load_light(&s_light);           /* strobe always starts at 0 */
    pdmx_store_load_scenes(&s_scenes);

    output_locked();                           /* first frame already carries the restored state */
    ESP_RETURN_ON_ERROR(pdmx_dmx_start(&s_cfg), TAG, "dmx");
    if (pdmx_led_start() != ESP_OK) {
        ESP_LOGE(TAG, "status LED unavailable");
    }

    temperature_sensor_config_t tc = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    if (temperature_sensor_install(&tc, &s_tsens) != ESP_OK || temperature_sensor_enable(s_tsens) != ESP_OK) {
        ESP_LOGW(TAG, "temperature sensor unavailable");
        s_tsens = NULL;
    }

    vTaskDelay(pdMS_TO_TICKS(100));            /* a few frames on the line before measuring */
    pdmx_selftest_t r;
    run_selftest(&r);
    ESP_LOGI(TAG, "DMX self-test: %s", r.msg);

    if ((err = pdmx_net_start()) != ESP_OK) {
        ESP_LOGE(TAG, "WLAN failed to start: %s", esp_err_to_name(err));
    }
    pdmx_web_config_t wc = {
        .index_gz = page_gz_start,
        .index_gz_len = (size_t)(page_gz_end - page_gz_start),
        .on_ws_open = on_ws_open,
        .on_ws_message = on_ws_message,
        .on_selftest = on_selftest,
        .on_reboot = on_reboot,
    };
    if ((err = pdmx_web_start(&wc)) != ESP_OK) {
        ESP_LOGE(TAG, "web server failed to start: %s", esp_err_to_name(err));
    }
    update_led();

    ESP_RETURN_ON_FALSE(xTaskCreate(app_task, "app", 4096, NULL, 4, NULL) == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    return ESP_OK;
}
