/*
 * pdmx_core: light state, DMX channel computation, protocol messages, scenes
 * and their storage format. Plain C plus cJSON, no ESP-IDF dependencies, so
 * everything here also builds and runs on the PC (test/host).
 *
 * Protocol: docs/protocol.md
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PDMX_SPOTS             4
#define PDMX_FIXTURE_CHANNELS  18     /* lamp in 18-channel mode */
#define PDMX_UNIVERSE          512
#define PDMX_ADDR_MIN          1
#define PDMX_ADDR_MAX          (PDMX_UNIVERSE - PDMX_FIXTURE_CHANNELS + 1)   /* 495 */

#define PDMX_MAX_SCENES        16
/*
 * All RMT channels (RGB status LED, DMX self-test) share one interrupt, and ESP-IDF binds it to
 * the core that created the first channel. Creating a channel on the other core fails with
 * ESP_ERR_INVALID_STATE, so every RMT channel is created by a task pinned to this core.
 */
#define PDMX_RMT_CORE          0
#define PDMX_SCENE_NAME_CHARS  24
#define PDMX_SCENE_NAME_BYTES  96

#define PDMX_INTERVAL_MAX_MS     1000
#define PDMX_INTERVAL_DEFAULT_MS 10

/* DMX timing used by the sender (µs) */
#define PDMX_BREAK_US          176
#define PDMX_MAB_US            16
#define PDMX_SLOT_US           44     /* 11 bits at 250 kbit/s */

#define PDMX_SPOT_ALL          (-1)

typedef struct {
    uint8_t master;                   /* lamp channel 1 */
    bool blackout;                    /* all channels 0, state kept */
    uint8_t strobe;                   /* lamp channel 18 */
    uint8_t spots[PDMX_SPOTS][4];     /* R, G, B, W */
    uint8_t dims[PDMX_SPOTS];         /* per-spot brightness, applied here */
} pdmx_light_t;

typedef enum {
    PDMX_FRAME_SHORT = 0,             /* start code + (addr + 17) slots */
    PDMX_FRAME_FULL = 1,              /* start code + 512 slots */
} pdmx_frame_mode_t;

typedef struct {
    uint16_t addr;                    /* 1..495 */
    pdmx_frame_mode_t frame;
    uint16_t interval_ms;             /* break-to-break time */
    /* Lamp calibration, used by the page only: the mix of red, green and blue that looks like
     * the white LEDs at full level. 255,255,255 = white LEDs as bright as all colours together. */
    uint8_t white[3];
} pdmx_dmx_cfg_t;

/* ---------- light state and DMX values ---------- */

void pdmx_light_init(pdmx_light_t *l);
void pdmx_dmx_cfg_init(pdmx_dmx_cfg_t *cfg);

/* The 18 lamp channel values for the current state. */
void pdmx_compute_channels(const pdmx_light_t *l, uint8_t out[PDMX_FIXTURE_CHANNELS]);

/* Output pipeline: light state (later: effects) -> 512-slot universe. */
void pdmx_render_universe(const pdmx_light_t *l, uint16_t addr, uint8_t universe[PDMX_UNIVERSE]);

/* Number of data slots per frame (without the start code). */
uint16_t pdmx_frame_slots(const pdmx_dmx_cfg_t *cfg);

/* Time one frame occupies on the line: break + MAB + start code + slots. */
uint32_t pdmx_frame_duration_us(uint16_t slots);

/* Smallest allowed interval for this configuration (frame length + 1 ms). */
uint16_t pdmx_interval_min_ms(const pdmx_dmx_cfg_t *cfg);

/* Clamp all fields into their valid ranges. */
void pdmx_dmx_cfg_normalize(pdmx_dmx_cfg_t *cfg);

/* ---------- client messages ---------- */

typedef enum { PDMX_MSG_SET, PDMX_MSG_SCENE, PDMX_MSG_CONFIG } pdmx_msg_type_t;
typedef enum { PDMX_SCENE_SAVE, PDMX_SCENE_LOAD, PDMX_SCENE_DELETE, PDMX_SCENE_MOVE } pdmx_scene_op_t;

typedef struct {
    pdmx_msg_type_t type;
    struct {
        bool has_master, has_blackout, has_strobe, has_rgbw, has_dim;
        uint8_t master, strobe, dim;
        bool blackout;
        uint8_t rgbw[4];
        int spot;                     /* 0..3 or PDMX_SPOT_ALL */
    } set;
    struct {
        pdmx_scene_op_t op;
        char name[PDMX_SCENE_NAME_BYTES + 1];
        bool has_values;              /* save: store these values instead of the current light */
        uint8_t master;
        uint8_t spots[PDMX_SPOTS][4];
        uint8_t dims[PDMX_SPOTS];
        bool has_to;                  /* save (optional) and move: target position, 0-based */
        int to;
    } scene;
    struct {
        bool has_addr, has_frame, has_interval, has_white;
        uint8_t white[3];
        uint16_t addr;
        pdmx_frame_mode_t frame;
        uint16_t interval_ms;
    } config;
} pdmx_msg_t;

/*
 * Parse one client message. Returns NULL on success, otherwise a German error
 * text for the user (static string, do not free).
 */
const char *pdmx_msg_parse(const char *json, size_t len, pdmx_msg_t *out);

/* Apply a parsed `set` message. Returns true if anything changed. */
bool pdmx_light_apply(pdmx_light_t *l, const pdmx_msg_t *m);

/* Apply a parsed `config` message; the result is normalized. Returns true if anything changed. */
bool pdmx_dmx_cfg_apply(pdmx_dmx_cfg_t *cfg, const pdmx_msg_t *m);

/* 1..24 characters, <= 96 bytes valid UTF-8, no control characters, not blank. */
bool pdmx_scene_name_valid(const char *name);

/* ---------- scenes ---------- */

typedef struct {
    bool used;
    uint32_t seq;                     /* list position: ascending seq, ties by slot index */
    char name[PDMX_SCENE_NAME_BYTES + 1];
    uint8_t master;
    uint8_t spots[PDMX_SPOTS][4];
    uint8_t dims[PDMX_SPOTS];
} pdmx_scene_t;

typedef struct {
    pdmx_scene_t slot[PDMX_MAX_SCENES];
} pdmx_scenes_t;

int pdmx_scene_find(const pdmx_scenes_t *sc, const char *name);
/* Store the light under `name`; returns the slot written, or -1 if all are used. */
int pdmx_scene_save(pdmx_scenes_t *sc, const char *name, const pdmx_light_t *l);
/* Copy the scene into the light state and end a blackout; false if not found. */
bool pdmx_scene_load(const pdmx_scenes_t *sc, const char *name, pdmx_light_t *l);
/* Returns the slot freed, or -1 if not found. */
int pdmx_scene_delete(pdmx_scenes_t *sc, const char *name);
/* Fill `order` with the used slots in list order; returns how many. */
int pdmx_scene_order(const pdmx_scenes_t *sc, int order[PDMX_MAX_SCENES]);
/* Move the scene to list position `to` (clamped) and renumber all seq values 0..n-1.
 * Returns a bit mask of the slots whose stored data changed (0 = nothing to write),
 * or -1 if the name is unknown. */
int32_t pdmx_scene_move(pdmx_scenes_t *sc, const char *name, int to);

/* ---------- storage format (NVS blobs) ---------- */

#define PDMX_STATE_BLOB_VERSION  1
#define PDMX_STATE_BLOB_SIZE     (3 + PDMX_SPOTS * 4 + PDMX_SPOTS)
#define PDMX_SCENE_BLOB_VERSION  1
#define PDMX_SCENE_BLOB_MAX      (1 + 4 + 1 + PDMX_SPOTS * 4 + PDMX_SPOTS + 1 + PDMX_SCENE_NAME_BYTES)

/* Strobe is never stored: it always starts at 0. Return the size written, 0 if cap is too small. */
size_t pdmx_state_pack(const pdmx_light_t *l, uint8_t *buf, size_t cap);
bool pdmx_state_unpack(const uint8_t *buf, size_t len, pdmx_light_t *l);
size_t pdmx_scene_pack(const pdmx_scene_t *s, uint8_t *buf, size_t cap);
bool pdmx_scene_unpack(const uint8_t *buf, size_t len, pdmx_scene_t *s);

/* ---------- server messages (malloc'd JSON strings, free() them) ---------- */

typedef struct {
    const char *version;
    const char *ip;
    bool has_rssi;
    int rssi;
    bool has_temp;
    float temp;
    uint32_t uptime_s;
    float fps;
    const char *ssid;
    const char *mode;                 /* "sta" | "ap" | "apsta" */
    pdmx_dmx_cfg_t cfg;
} pdmx_info_t;

/* dmx may be NULL to leave the field out. */
char *pdmx_json_state(const pdmx_light_t *l, const uint8_t dmx[PDMX_FIXTURE_CHANNELS]);
char *pdmx_json_scenes(const pdmx_scenes_t *sc);
char *pdmx_json_info(const pdmx_info_t *info);
char *pdmx_json_error(const char *msg);

#ifdef __cplusplus
}
#endif
