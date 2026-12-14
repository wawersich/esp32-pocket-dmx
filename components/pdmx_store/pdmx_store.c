#include "pdmx_store.h"

#include <stdio.h>
#include <string.h>

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

#define NS_CFG     "cfg"
#define NS_STATE   "state"
#define NS_SCENES  "scenes"
#define DEBOUNCE_MS 3000

static const char *TAG = "store";

static SemaphoreHandle_t s_mutex;          /* serializes NVS writes */
static portMUX_TYPE s_light_lock = portMUX_INITIALIZER_UNLOCKED;   /* guards s_light, s_dirty */
static pdmx_light_t s_light;
static bool s_dirty;
static TaskHandle_t s_writer;

static void writer_task(void *arg);

esp_err_t pdmx_store_init(void)
{
    /* lock and writer first: all functions stay usable (and fail softly) even if NVS does not work */
    s_mutex = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_mutex, ESP_ERR_NO_MEM, TAG, "mutex");
    ESP_RETURN_ON_FALSE(xTaskCreate(writer_task, "store", 3072, NULL, 3, &s_writer) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "writer task");

    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "NVS unusable (%s), erasing", esp_err_to_name(err));
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    return err;
}

/* ---------- small helpers ---------- */

static esp_err_t set_u16(nvs_handle_t h, const char *key, uint16_t v)
{
    return nvs_set_u16(h, key, v);
}

static esp_err_t commit_close(nvs_handle_t h, esp_err_t err)
{
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

/* ---------- DMX settings ---------- */

void pdmx_store_load_dmx_cfg(pdmx_dmx_cfg_t *cfg)
{
    pdmx_dmx_cfg_init(cfg);
    nvs_handle_t h;
    if (nvs_open(NS_CFG, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    uint16_t v16;
    uint8_t v8;
    if (nvs_get_u16(h, "dmx_addr", &v16) == ESP_OK) {
        cfg->addr = v16;
    }
    if (nvs_get_u8(h, "frame_mode", &v8) == ESP_OK) {
        cfg->frame = v8 == PDMX_FRAME_FULL ? PDMX_FRAME_FULL : PDMX_FRAME_SHORT;
    }
    if (nvs_get_u16(h, "frame_interval", &v16) == ESP_OK) {
        cfg->interval_ms = v16;
    }
    uint8_t white[PDMX_SPOTS][3], level[PDMX_SPOTS];
    size_t n = sizeof(white), nl = sizeof(level);
    if (nvs_get_blob(h, "white_rgb4", white, &n) == ESP_OK && n == sizeof(white)) {
        memcpy(cfg->white, white, sizeof(white));
        /* the levels are written second: if that failed, the mixes still count (full level) */
        if (nvs_get_blob(h, "white_lvl4", level, &nl) == ESP_OK && nl == sizeof(level)) {
            memcpy(cfg->white_level, level, sizeof(level));
        }
    } else {
        /* before 2026-12-14: one mix for all spots, stored at the compared brightness (its level) */
        uint8_t old[3];
        size_t no = sizeof(old);
        if (nvs_get_blob(h, "white_rgb", old, &no) == ESP_OK && no == sizeof(old)) {
            unsigned mx = old[0] > old[1] ? old[0] : old[1];
            mx = mx > old[2] ? mx : old[2];
            for (int s = 0; s < PDMX_SPOTS; s++) {
                memcpy(cfg->white[s], old, 3);
                cfg->white_level[s] = (uint8_t)mx;
            }
        }
    }
    nvs_close(h);
    pdmx_dmx_cfg_normalize(cfg);
}

esp_err_t pdmx_store_save_dmx_cfg(const pdmx_dmx_cfg_t *cfg)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS_CFG, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = set_u16(h, "dmx_addr", cfg->addr);
        if (err == ESP_OK) {
            err = nvs_set_u8(h, "frame_mode", (uint8_t)cfg->frame);
        }
        if (err == ESP_OK) {
            err = set_u16(h, "frame_interval", cfg->interval_ms);
        }
        if (err == ESP_OK) {
            err = nvs_set_blob(h, "white_rgb4", cfg->white, sizeof(cfg->white));
        }
        if (err == ESP_OK) {
            err = nvs_set_blob(h, "white_lvl4", cfg->white_level, sizeof(cfg->white_level));
        }
        err = commit_close(h, err);
    }
    xSemaphoreGive(s_mutex);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "saving DMX settings failed: %s", esp_err_to_name(err));
    }
    return err;
}

/* ---------- home network ---------- */

bool pdmx_store_load_wifi(char ssid[PDMX_SSID_MAX + 1], char pass[PDMX_PASS_MAX + 1], uint8_t *channel)
{
    ssid[0] = pass[0] = '\0';
    *channel = 0;
    nvs_handle_t h;
    if (nvs_open(NS_CFG, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t n = PDMX_SSID_MAX + 1;
    bool ok = nvs_get_str(h, "wifi_ssid", ssid, &n) == ESP_OK && ssid[0] != '\0';
    n = PDMX_PASS_MAX + 1;
    if (ok && nvs_get_str(h, "wifi_pass", pass, &n) != ESP_OK) {
        pass[0] = '\0';
    }
    if (ok && nvs_get_u8(h, "wifi_chan", channel) != ESP_OK) {
        *channel = 0;
    }
    nvs_close(h);
    if (!ok) {
        ssid[0] = '\0';
    }
    return ok;
}

esp_err_t pdmx_store_save_wifi(const char *ssid, const char *pass)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS_CFG, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        char old[PDMX_SSID_MAX + 1] = "";
        size_t n = sizeof(old);
        bool same = nvs_get_str(h, "wifi_ssid", old, &n) == ESP_OK && strcmp(old, ssid) == 0;
        err = nvs_set_str(h, "wifi_ssid", ssid);
        if (err == ESP_OK) {
            err = nvs_set_str(h, "wifi_pass", pass);
        }
        if (err == ESP_OK && !same) {
            esp_err_t e = nvs_erase_key(h, "wifi_chan");     /* another network: channel unknown */
            err = e == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : e;
        }
        err = commit_close(h, err);
    }
    xSemaphoreGive(s_mutex);
    return err;
}

esp_err_t pdmx_store_save_wifi_channel(uint8_t channel)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS_CFG, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        uint8_t old;
        if (nvs_get_u8(h, "wifi_chan", &old) == ESP_OK && old == channel) {
            nvs_close(h);                  /* unchanged: spare the flash */
        } else {
            err = commit_close(h, nvs_set_u8(h, "wifi_chan", channel));
        }
    }
    xSemaphoreGive(s_mutex);
    return err;
}

/* ---------- last light state ---------- */

bool pdmx_store_load_light(pdmx_light_t *l)
{
    nvs_handle_t h;
    if (nvs_open(NS_STATE, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    uint8_t buf[PDMX_STATE_BLOB_MAX + 8];
    size_t n = sizeof(buf);
    pdmx_light_t tmp;
    bool ok = nvs_get_blob(h, "light", buf, &n) == ESP_OK && pdmx_state_unpack(buf, n, &tmp);
    nvs_close(h);
    if (ok) {
        *l = tmp;
    } else {
        ESP_LOGW(TAG, "no valid stored light state, using defaults");
    }
    return ok;
}

/* Write the pending light state, if any. The copy is taken under a spinlock only, so reporting a
 * change never waits for a flash write (s_mutex serializes the NVS writes themselves). */
static void write_light(void)
{
    pdmx_light_t l;
    /* take the write lock first: a flush before a restart then waits for a write in progress */
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    taskENTER_CRITICAL(&s_light_lock);
    bool dirty = s_dirty;
    l = s_light;
    s_dirty = false;
    taskEXIT_CRITICAL(&s_light_lock);
    if (!dirty) {
        xSemaphoreGive(s_mutex);
        return;
    }
    uint8_t buf[PDMX_STATE_BLOB_MAX];
    size_t n = pdmx_state_pack(&l, buf, sizeof(buf));
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS_STATE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = commit_close(h, nvs_set_blob(h, "light", buf, n));
    }
    xSemaphoreGive(s_mutex);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "saving light state failed: %s", esp_err_to_name(err));
    }
}

static void writer_task(void *arg)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        /* debounce: wait until there was no change for DEBOUNCE_MS */
        while (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(DEBOUNCE_MS)) > 0) {
        }
        write_light();
    }
}

void pdmx_store_light_changed(const pdmx_light_t *l)
{
    taskENTER_CRITICAL(&s_light_lock);
    s_light = *l;
    s_dirty = true;
    taskEXIT_CRITICAL(&s_light_lock);
    if (s_writer) {
        xTaskNotifyGive(s_writer);
    }
}

void pdmx_store_flush(void)
{
    write_light();
}

/* ---------- scenes ---------- */

static void scene_key(int slot, char key[8])
{
    snprintf(key, 8, "s%02d", slot);
}

void pdmx_store_load_scenes(pdmx_scenes_t *sc)
{
    memset(sc, 0, sizeof(*sc));
    nvs_handle_t h;
    if (nvs_open(NS_SCENES, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    for (int i = 0; i < PDMX_MAX_SCENES; i++) {
        char key[8];
        uint8_t buf[PDMX_SCENE_BLOB_MAX];
        size_t n = sizeof(buf);
        scene_key(i, key);
        if (nvs_get_blob(h, key, buf, &n) != ESP_OK) {
            continue;
        }
        if (!pdmx_scene_unpack(buf, n, &sc->slot[i]) || pdmx_scene_find(sc, sc->slot[i].name) != i) {
            ESP_LOGW(TAG, "scene %s damaged or duplicate, ignored", key);
            memset(&sc->slot[i], 0, sizeof(sc->slot[i]));
        }
    }
    nvs_close(h);
}

esp_err_t pdmx_store_save_scene(const pdmx_scenes_t *sc, int slot)
{
    if (slot < 0 || slot >= PDMX_MAX_SCENES) {
        return ESP_ERR_INVALID_ARG;
    }
    return pdmx_store_save_scenes(sc, (uint32_t)1 << slot);
}

esp_err_t pdmx_store_save_scenes(const pdmx_scenes_t *sc, uint32_t mask)
{
    if (!mask) {
        return ESP_OK;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS_SCENES, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        /* a power cut in between can at worst mix up the order (equal seq), never lose a scene */
        for (int slot = 0; slot < PDMX_MAX_SCENES && err == ESP_OK; slot++) {
            if (!(mask & ((uint32_t)1 << slot))) {
                continue;
            }
            char key[8];
            scene_key(slot, key);
            if (sc->slot[slot].used) {
                uint8_t buf[PDMX_SCENE_BLOB_MAX];
                size_t n = pdmx_scene_pack(&sc->slot[slot], buf, sizeof(buf));
                err = n ? nvs_set_blob(h, key, buf, n) : ESP_ERR_INVALID_SIZE;
            } else {
                err = nvs_erase_key(h, key);
                if (err == ESP_ERR_NVS_NOT_FOUND) {
                    err = ESP_OK;
                }
            }
        }
        err = commit_close(h, err);
    }
    xSemaphoreGive(s_mutex);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "saving scenes (mask 0x%04lx) failed: %s", (unsigned long)mask, esp_err_to_name(err));
    }
    return err;
}
