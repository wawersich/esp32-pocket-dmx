#include "app.h"

#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "driver/temperature_sensor.h"
#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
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

#define TICK_MS          20      /* colour sequences are rendered at this rate */
#define STATE_EVERY_MS   50      /* state broadcasts are coalesced to at most 20/s */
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
static bool s_selftest_running;            /* sequences hold still, so the data check means something */
static volatile bool s_on_trial;           /* firmware from an update, not yet confirmed (rollback) */
static volatile bool s_phone_seen;         /* a phone got the page's state since start */
/* white balance comparison shown instead of the light; ends by itself when the page stops repeating it */
#define CAL_HOLD_US      (15 * 1000000LL)
static bool s_cal_on;
static int s_cal_spot;
static uint8_t s_cal_rgb[3];
static int64_t s_cal_until;
static char s_build[9];                    /* start of the firmware's SHA-256: changes with every build */
static int64_t s_start_us[PDMX_SPOTS];     /* start of each spot's sequence (esp_timer time) */
static uint8_t s_sent[PDMX_UNIVERSE];      /* last universe handed to the DMX sender */
static float s_fps;
static bool s_has_temp;
static float s_temp;
static temperature_sensor_handle_t s_tsens;

/* ---------- helpers (caller holds s_mx) ---------- */

static void positions_locked(int64_t now, int64_t pos_us[PDMX_SPOTS])
{
    for (int i = 0; i < PDMX_SPOTS; i++) {
        pos_us[i] = now - s_start_us[i];
    }
}

/* Render the light with the running sequences; hand it to the sender only if it changed (the
 * self-test forgives differing frames only while the values change). */
static void output_locked(void)
{
    static uint8_t u[PDMX_UNIVERSE];
    int64_t pos[PDMX_SPOTS];
    positions_locked(esp_timer_get_time(), pos);
    if (s_cal_on) {
        pdmx_render_compare(s_cal_spot, s_cal_rgb, s_cfg.addr, u);   /* the light itself stays as it is */
    } else {
        pdmx_render_universe(&s_light, pos, s_cfg.addr, (const uint8_t (*)[3])s_cfg.white, u);
    }
    if (memcmp(u, s_sent, sizeof(u)) != 0) {
        memcpy(s_sent, u, sizeof(u));
        pdmx_dmx_set_universe(u);
    }
}

static bool any_runs_locked(void)
{
    for (int i = 0; i < PDMX_SPOTS; i++) {
        if (pdmx_spot_runs(&s_light, i)) {
            return true;
        }
    }
    return false;
}

/* Start all sequences with their first colour at full strength (owner, 2026-12-13): the clock is
 * set just behind the fade-in of colour 1, so a start never shows the last colour fading over. */
static void restart_sequences_locked(void)
{
    int64_t now = esp_timer_get_time();
    for (int i = 0; i < PDMX_SPOTS; i++) {
        s_start_us[i] = now - (int64_t)s_light.spot[i].t_ms * 1000 * s_light.spot[i].fade / 100;
    }
}

/* A new time per colour takes effect at once: the running colour keeps its progress (e.g. half
 * faded in) and goes on at the new speed. */
static void keep_phase_locked(const pdmx_light_t *before)
{
    int64_t now = esp_timer_get_time();
    for (int i = 0; i < PDMX_SPOTS; i++) {
        uint16_t t0 = before->spot[i].t_ms, t1 = s_light.spot[i].t_ms;
        if (t0 == t1 || !t0) {
            continue;
        }
        int64_t milli = (now - s_start_us[i]) / t0;          /* progress in 1/1000 colours */
        int64_t cycle = (int64_t)before->spot[i].n * 1000;
        if (milli < 0) {
            milli = 0;
        }
        s_start_us[i] = now - (milli % cycle) * t1;
    }
}

/* position of each sequence inside its cycle, for the page's preview */
static void pos_ms_locked(uint32_t out[PDMX_SPOTS])
{
    int64_t now = esp_timer_get_time();
    for (int i = 0; i < PDMX_SPOTS; i++) {
        int64_t cycle = (int64_t)s_light.spot[i].n * s_light.spot[i].t_ms;
        int64_t ms = (now - s_start_us[i]) / 1000;
        out[i] = (uint32_t)(ms > 0 && cycle > 0 ? ms % cycle : 0);
    }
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
    uint32_t pos[PDMX_SPOTS];
    pos_ms_locked(pos);
    return pdmx_json_state(&s_light, ch, pos);
}

static char *info_json_locked(void)
{
    pdmx_net_status_t ns;
    pdmx_net_get_status(&ns);
    pdmx_info_t in = {
        .version = esp_app_get_description()->version,
        .build = s_build,
        .trial = s_on_trial,
        .ip = ns.ip,
        .has_rssi = ns.has_rssi,
        .rssi = ns.rssi,
        .has_temp = s_has_temp,
        .temp = s_temp,
        .uptime_s = (uint32_t)(esp_timer_get_time() / 1000000),
        .fps = s_fps,
        .ssid = ns.ssid,
        .mode = ns.mode,
        .net_err = ns.err,
        .cfg = s_cfg,
        .heap_free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_8BIT),
        .heap_min = (uint32_t)esp_get_minimum_free_heap_size(),
    };
    uint32_t pos[PDMX_SPOTS];
    pos_ms_locked(pos);
    in.pos_ms = pos;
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

/* The scene list can be several KB: build it from a copy, outside s_mx. */
static pdmx_scenes_t *scenes_copy_locked(void)
{
    pdmx_scenes_t *c = malloc(sizeof(*c));
    if (c) {
        memcpy(c, &s_scenes, sizeof(*c));
    }
    return c;
}

static char *scenes_json_from(pdmx_scenes_t *c)
{
    char *js = c ? pdmx_json_scenes(c) : NULL;
    free(c);
    if (!js) {
        ESP_LOGE(TAG, "scene list: out of memory");
    }
    return js;
}

/* ---------- trial of a new firmware (app task) ---------- */

/* A firmware from an update runs on trial: a restart before it is confirmed brings the old one back.
 * Confirmed after 30 s running once a phone got the page's state, or after 60 s with WLAN and web
 * server running (a firmware that crashes soon after start must not be confirmed by a quick phone). */
static void confirm_firmware(const char *why)
{
    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err == ESP_OK) {
        s_on_trial = false;                    /* only the app task writes it */
        ESP_LOGI(TAG, "new firmware confirmed (%s)", why);
    } else {
        ESP_LOGE(TAG, "confirming the new firmware failed: %s, trying again", esp_err_to_name(err));
    }
}

/* ---------- web callbacks (web server task) ---------- */

static void on_ws_open(int fd)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    char *state = state_json_locked();
    pdmx_scenes_t *copy = scenes_copy_locked();
    char *info = info_json_locked();
    xSemaphoreGive(s_mx);
    pdmx_web_send(fd, state);
    pdmx_web_send(fd, scenes_json_from(copy));
    pdmx_web_send(fd, info);
    s_phone_seen = true;                       /* the page works: counts for confirming an update */
}

static void on_ws_message(int fd, const char *data, size_t len)
{
    pdmx_msg_t m;
    const char *err = pdmx_msg_parse(data, len, &m);
    const char *code = "invalid";             /* id for the page; parser errors are all "invalid" */
    char *info = NULL;
    pdmx_scenes_t *scenes = NULL;              /* copy for the list, built after the lock */
    uint32_t dirty = 0;                        /* scene slots to write to flash */
    bool save_cfg = false;
    pdmx_dmx_cfg_t cfg;

    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (!err) {
        switch (m.type) {
        case PDMX_MSG_SET: {
            static pdmx_light_t before;        /* only this task handles messages */
            before = s_light;
            if (pdmx_light_apply(&s_light, &m)) {
                if (m.set.has_play && m.set.play && !before.play) {
                    restart_sequences_locked();   /* "Abspielen": all spots in step again */
                } else {
                    keep_phase_locked(&before);
                }
                light_changed_locked();
            }
            break;
        }

        case PDMX_MSG_SCENE: {
            if (m.scene.op == PDMX_SCENE_SAVE) {
                static pdmx_light_t v;
                v = s_light;
                if (m.scene.has_values) {
                    v.master = m.scene.master;
                    memcpy(v.spot, m.scene.spot, sizeof(v.spot));
                    memcpy(v.dims, m.scene.dims, sizeof(v.dims));
                }
                int slot = pdmx_scene_save(&s_scenes, m.scene.name, &v);
                if (slot < 0) {
                    code = "scenes_full";
                    err = "At most 16 scenes. Delete one first.";
                } else {
                    dirty = (uint32_t)1 << slot;
                    if (m.scene.has_to) {
                        dirty |= (uint32_t)pdmx_scene_move(&s_scenes, m.scene.name, m.scene.to);
                    }
                }
            } else if (m.scene.op == PDMX_SCENE_DELETE) {
                int slot = pdmx_scene_delete(&s_scenes, m.scene.name);
                if (slot < 0) {
                    code = "scene_gone";
                    err = "This scene no longer exists.";
                } else {
                    dirty = (uint32_t)1 << slot;
                }
            } else if (m.scene.op == PDMX_SCENE_RENAME) {
                int slot = pdmx_scene_rename(&s_scenes, m.scene.name, m.scene.new_name);
                if (slot == -1) {
                    code = "scene_gone";
                    err = "This scene no longer exists.";
                } else if (slot == -2) {
                    code = "name_taken";
                    err = "A scene with this name already exists.";
                } else {
                    dirty = (uint32_t)1 << slot;
                }
            } else if (m.scene.op == PDMX_SCENE_MOVE) {
                int32_t changed = pdmx_scene_move(&s_scenes, m.scene.name, m.scene.to);
                if (changed < 0) {
                    code = "scene_gone";
                    err = "This scene no longer exists.";
                } else {
                    dirty = (uint32_t)changed;
                }
            } else if (pdmx_scene_load(&s_scenes, m.scene.name, &s_light)) {
                restart_sequences_locked();
                light_changed_locked();
            } else {
                code = "scene_gone";
                err = "This scene no longer exists.";
            }
            scenes = scenes_copy_locked();
            if (!scenes && dirty) {
                /* no memory for a copy: write straight from the live scenes, under the lock */
                if (pdmx_store_save_scenes(&s_scenes, dirty) != ESP_OK) {
                    code = "store_scene";
                    err = "Scene could not be stored.";
                }
                dirty = 0;
            }
            break;
        }

        case PDMX_MSG_CONFIG:
            if (pdmx_dmx_cfg_apply(&s_cfg, &m)) {
                pdmx_dmx_set_config(&s_cfg);
                save_cfg = true;
                cfg = s_cfg;
                output_locked();               /* the start address may have moved */
                s_state_dirty = true;
            }
            info = info_json_locked();         /* always answer, the page shows clamped values */
            break;

        case PDMX_MSG_CAL:
            s_cal_on = m.cal.show;
            s_cal_spot = m.cal.spot;
            memcpy(s_cal_rgb, m.cal.rgb, sizeof(s_cal_rgb));
            s_cal_until = esp_timer_get_time() + CAL_HOLD_US;
            output_locked();
            s_state_dirty = true;              /* the phones' channel view follows */
            break;
        }
    }
    if (err && !scenes && m.type == PDMX_MSG_SCENE) {
        /* the page shows scene actions at once: a rejected scene message still gets the real list */
        scenes = scenes_copy_locked();
    }
    xSemaphoreGive(s_mx);

    /* flash writes outside s_mx: the 20 ms clock of the sequences keeps running */
    if (dirty && scenes && pdmx_store_save_scenes(scenes, dirty) != ESP_OK) {
        code = "store_scene";
        err = "Scene could not be stored.";
    }
    if (save_cfg && pdmx_store_save_dmx_cfg(&cfg) != ESP_OK) {
        code = "store_config";
        err = "Setting could not be stored.";
    }
    if (err) {
        ESP_LOGW(TAG, "message rejected: %s", err);
        pdmx_web_send(fd, pdmx_json_error(code, err));
    }
    if (scenes) {
        char *list = scenes_json_from(scenes);
        if (list) {
            pdmx_web_broadcast(list);
        }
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
    cJSON_AddNumberToObject(o, "min_gap_limit_us", r->min_gap_limit_us);
    cJSON_AddStringToObject(o, "result", r->result ? r->result : "not_run");
    cJSON_AddStringToObject(o, "msg", r->msg);
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return s;
}

static bool run_selftest(pdmx_selftest_t *r)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    s_selftest_running = true;
    xSemaphoreGive(s_mx);
    pdmx_dmx_selftest(r);
    xSemaphoreTake(s_mx, portMAX_DELAY);
    s_selftest_running = false;
    xSemaphoreGive(s_mx);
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
    int64_t next_fps = 0, next_info = 0, next_state = 0;
    for (;;) {
        xTaskDelayUntil(&wake, pdMS_TO_TICKS(TICK_MS));
        int64_t now = esp_timer_get_time();

        char *state = NULL, *info = NULL;
        if (now >= next_fps) {
            next_fps = now + FPS_EVERY_MS * 1000LL;
            float fps = pdmx_dmx_fps();
            uint32_t gap = pdmx_dmx_max_gap_us();
            if (gap > (uint32_t)s_cfg.interval_ms * 1000 + 100000) {   /* e.g. while an update is written */
                ESP_LOGW(TAG, "DMX: longest gap between two frames %lu ms", (unsigned long)(gap / 1000));
            }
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
        if (s_cal_on && now > s_cal_until && !s_selftest_running) {
            s_cal_on = false;                     /* the page stopped repeating it: back to the light */
            ESP_LOGI(TAG, "white balance comparison ended (no renewal)");
            output_locked();
            s_state_dirty = true;
        }
        if (!s_selftest_running && any_runs_locked()) {
            output_locked();                      /* only the output: no broadcast, nothing stored */
        }
        if (s_state_dirty && now >= next_state) {
            s_state_dirty = false;
            next_state = now + STATE_EVERY_MS * 1000LL;
            state = state_json_locked();
        }
        static uint32_t net_gen;
        uint32_t g = pdmx_net_generation();
        if (g != net_gen) {                       /* WLAN status changed: tell the phones at once */
            net_gen = g;
            next_info = now;
        }
        if (now >= next_info) {
            next_info = now + INFO_EVERY_MS * 1000LL;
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
        static int64_t next_confirm = 30 * 1000000LL;   /* a failed confirmation is tried again in 10 s */
        if (s_on_trial && now >= next_confirm) {
            next_confirm = now + 10 * 1000000LL;
            pdmx_net_status_t ns;
            pdmx_net_get_status(&ns);
            if (s_phone_seen) {
                confirm_firmware("a phone connected");
            } else if (now >= 60 * 1000000LL && ns.state != PDMX_NET_CONNECTING) {   /* a WLAN is up */
                confirm_firmware("60 s running");
            }
        }
    }

}

/* ---------- start ---------- */

esp_err_t app_start(void)
{
    s_mx = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_mx, ESP_ERR_NO_MEM, TAG, "mutex");

    esp_app_get_elf_sha256(s_build, sizeof(s_build));
    esp_ota_img_states_t st;
    s_on_trial = esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK &&
                 st == ESP_OTA_IMG_PENDING_VERIFY;
    ESP_LOGI(TAG, "firmware %s, build %s%s", esp_app_get_description()->version, s_build,
             s_on_trial ? ", on trial after an update" : "");

    /* Nothing below may stop the node: without storage it runs on defaults, without WLAN it still sends DMX. */
    esp_err_t err = pdmx_store_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "storage unavailable (%s), running on defaults", esp_err_to_name(err));
    }
    pdmx_store_load_dmx_cfg(&s_cfg);
    pdmx_light_init(&s_light);
    pdmx_store_load_light(&s_light);           /* strobe always starts at 0 */
    pdmx_store_load_scenes(&s_scenes);

    restart_sequences_locked();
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
#ifdef PDMX_TEST_CRASH
    /* test build only (idf.py -B build-crash -DPDMX_TEST_CRASH=1 build): checks the rollback */
    vTaskDelay(pdMS_TO_TICKS(3000));
    ESP_LOGE(TAG, "test build: crashing on purpose");
    abort();
#endif
    return ESP_OK;
}
