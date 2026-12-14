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

/* colour sequence of one spot (docs/plans/farbsequenzen.md) */
#define PDMX_SEQ_MAX           8      /* colours per spot */
#define PDMX_SEQ_T_MIN_MS      200    /* time per colour */
#define PDMX_SEQ_T_MAX_MS      60000
#define PDMX_SEQ_T_DEFAULT_MS  2000
#define PDMX_SEQ_FADE_DEFAULT  50     /* % of the time used for fading */

typedef struct {
    uint8_t n;                        /* 1..PDMX_SEQ_MAX colours; one colour = no sequence */
    uint8_t c[PDMX_SEQ_MAX][4];       /* R, G, B, W; entries from n on are zero */
    uint16_t t_ms;                    /* time per colour */
    uint8_t fade;                     /* 0..100: share of that time spent fading in from the colour before */
} pdmx_seq_t;

typedef struct {
    uint8_t master;                   /* lamp channel 1 */
    bool blackout;                    /* all channels 0, state kept */
    uint8_t strobe;                   /* lamp channel 18 */
    pdmx_seq_t spot[PDMX_SPOTS];      /* colour, or colour sequence, of each spot */
    uint8_t cur[PDMX_SPOTS];          /* selected colour: edited, and shown while stopped */
    uint8_t dims[PDMX_SPOTS];         /* per-spot brightness, applied here */
    bool play;                        /* sequences run */
} pdmx_light_t;

/* A sequence with one colour c. */
void pdmx_seq_single(pdmx_seq_t *q, const uint8_t c[4]);
/* Clamp n, t, fade into range and zero unused colours. */
void pdmx_seq_normalize(pdmx_seq_t *q);
/* Colour of the sequence pos_us after its start: each colour lasts t_ms; during the first
 * `fade` % of that time it fades in from the colour before. */
void pdmx_seq_colour(const pdmx_seq_t *q, int64_t pos_us, uint8_t out[4]);
/* True if spot i is animated right now (playing, more than one colour). */
bool pdmx_spot_runs(const pdmx_light_t *l, int i);
/* The selected colour of spot i. */
const uint8_t *pdmx_spot_colour(const pdmx_light_t *l, int i);

typedef enum {
    PDMX_FRAME_SHORT = 0,             /* start code + (addr + 17) slots */
    PDMX_FRAME_FULL = 1,              /* start code + 512 slots */
} pdmx_frame_mode_t;

typedef struct {
    uint16_t addr;                    /* 1..495 */
    pdmx_frame_mode_t frame;
    uint16_t interval_ms;             /* break-to-break time */
    /* White balance per spot: the mix of red, green and blue that has the tint of that spot's white
     * LEDs, scaled so its largest value is 255 (255,255,255 = no correction). The white part of every
     * colour is corrected with it (pdmx_white_correct). white_level is the brightness the mix was
     * compared at; it is only kept for adjusting later and has no effect on the light. */
    uint8_t white[PDMX_SPOTS][3];
    uint8_t white_level[PDMX_SPOTS];
} pdmx_dmx_cfg_t;

/* ---------- light state and DMX values ---------- */

void pdmx_light_init(pdmx_light_t *l);
void pdmx_dmx_cfg_init(pdmx_dmx_cfg_t *cfg);

/* White balance of one colour (owner, 2026-12-14): only its white part m = min(r,g,b) is corrected,
 * out = (c - m) + m * white / max(white). Pure colours stay as they are, white is fully corrected,
 * pale colours in between. white 0,0,0 or NULL: no correction. The white LED channel is untouched. */
void pdmx_white_correct(const uint8_t white[3], uint8_t rgb[3]);

/* The 18 lamp channel values. pos_us: position of each spot's sequence (time since its start);
 * NULL shows the selected colours, as while stopped. white: white balance per spot (NULL = none). */
void pdmx_compute_channels(const pdmx_light_t *l, const int64_t pos_us[PDMX_SPOTS],
                           const uint8_t (*white)[3], uint8_t out[PDMX_FIXTURE_CHANNELS]);

/* Output pipeline: light state with its sequences -> 512-slot universe. */
void pdmx_render_universe(const pdmx_light_t *l, const int64_t pos_us[PDMX_SPOTS], uint16_t addr,
                          const uint8_t (*white)[3], uint8_t universe[PDMX_UNIVERSE]);

/* Comparison for the white balance dialog, instead of the light: master full, `spot` shows the mix
 * `rgb` uncorrected, the other three spots their white LEDs only, no strobe. */
void pdmx_render_compare(int spot, const uint8_t rgb[3], uint16_t addr, uint8_t universe[PDMX_UNIVERSE]);

/* Number of data slots per frame (without the start code). */
uint16_t pdmx_frame_slots(const pdmx_dmx_cfg_t *cfg);

/* Time one frame occupies on the line: break + MAB + start code + slots. */
uint32_t pdmx_frame_duration_us(uint16_t slots);

/* Smallest allowed interval for this configuration (frame length + 1 ms). */
uint16_t pdmx_interval_min_ms(const pdmx_dmx_cfg_t *cfg);

/* Clamp all fields into their valid ranges. */
void pdmx_dmx_cfg_normalize(pdmx_dmx_cfg_t *cfg);

/* ---------- client messages ---------- */

typedef enum { PDMX_MSG_SET, PDMX_MSG_SCENE, PDMX_MSG_CONFIG, PDMX_MSG_CAL } pdmx_msg_type_t;
typedef enum { PDMX_SCENE_SAVE, PDMX_SCENE_LOAD, PDMX_SCENE_DELETE, PDMX_SCENE_MOVE, PDMX_SCENE_RENAME } pdmx_scene_op_t;

typedef struct {
    pdmx_msg_type_t type;
    struct {
        bool has_master, has_blackout, has_strobe, has_rgbw, has_dim, has_seq, has_cur, has_play;
        uint8_t master, strobe, dim;
        bool blackout, play;
        uint8_t rgbw[4];              /* the selected colour of the spot */
        pdmx_seq_t seq;               /* the whole sequence of the spot */
        uint8_t cur;                  /* select a colour (clamped to the sequence) */
        int spot;                     /* 0..3 or PDMX_SPOT_ALL */
    } set;
    struct {
        pdmx_scene_op_t op;
        char name[PDMX_SCENE_NAME_BYTES + 1];
        char new_name[PDMX_SCENE_NAME_BYTES + 1];   /* rename */
        bool has_values;              /* save: store these values instead of the current light */
        uint8_t master;
        pdmx_seq_t spot[PDMX_SPOTS];
        uint8_t dims[PDMX_SPOTS];
        bool has_to;                  /* save (optional) and move: target position, 0-based */
        int to;
    } scene;
    struct {
        bool has_addr, has_frame, has_interval, has_white, has_white_level;
        int spot;                     /* white balance of this spot, PDMX_SPOT_ALL = all */
        uint8_t white[3];
        uint8_t white_level;
        uint16_t addr;
        pdmx_frame_mode_t frame;
        uint16_t interval_ms;
    } config;
    struct {
        bool show;                    /* false: comparison off */
        int spot;                     /* the spot showing the mix */
        uint8_t rgb[3];
    } cal;
} pdmx_msg_t;

/*
 * Parse one client message. Returns NULL on success, otherwise an English error
 * text (static string, do not free); the page shows its own text for the code "invalid".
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
    pdmx_seq_t spot[PDMX_SPOTS];
    uint8_t dims[PDMX_SPOTS];
} pdmx_scene_t;

typedef struct {
    pdmx_scene_t slot[PDMX_MAX_SCENES];
} pdmx_scenes_t;

int pdmx_scene_find(const pdmx_scenes_t *sc, const char *name);
/* Store the light under `name`; returns the slot written, or -1 if all are used. */
int pdmx_scene_save(pdmx_scenes_t *sc, const char *name, const pdmx_light_t *l);
/* Copy the scene into the light state, select the first colours, play and end a blackout;
 * false if not found. */
bool pdmx_scene_load(const pdmx_scenes_t *sc, const char *name, pdmx_light_t *l);
/* Returns the slot freed, or -1 if not found. */
int pdmx_scene_delete(pdmx_scenes_t *sc, const char *name);
/* Rename a scene (content and position stay). Returns the slot, -1 if `name` is unknown,
 * -2 if `new_name` belongs to another scene. */
int pdmx_scene_rename(pdmx_scenes_t *sc, const char *name, const char *new_name);
/* Fill `order` with the used slots in list order; returns how many. */
int pdmx_scene_order(const pdmx_scenes_t *sc, int order[PDMX_MAX_SCENES]);
/* Move the scene to list position `to` (clamped) and renumber all seq values 0..n-1.
 * Returns a bit mask of the slots whose stored data changed (0 = nothing to write),
 * or -1 if the name is unknown. */
int32_t pdmx_scene_move(pdmx_scenes_t *sc, const char *name, int to);

/* ---------- storage format (NVS blobs) ---------- */

/* Version 1 (no sequences) is still read and converted; version 2 is written. */
#define PDMX_SEQ_BLOB_MAX        (1 + 2 + 1 + PDMX_SEQ_MAX * 4)          /* n, t, fade, colours */
#define PDMX_STATE_BLOB_VERSION  2
#define PDMX_STATE_BLOB_MAX      (4 + 2 * PDMX_SPOTS + PDMX_SPOTS * PDMX_SEQ_BLOB_MAX)
#define PDMX_SCENE_BLOB_VERSION  2
#define PDMX_SCENE_BLOB_MAX      (1 + 4 + 1 + PDMX_SPOTS + PDMX_SPOTS * PDMX_SEQ_BLOB_MAX + 1 + PDMX_SCENE_NAME_BYTES)

/* Strobe is never stored: it always starts at 0. Return the size written, 0 if cap is too small. */
size_t pdmx_state_pack(const pdmx_light_t *l, uint8_t *buf, size_t cap);
bool pdmx_state_unpack(const uint8_t *buf, size_t len, pdmx_light_t *l);
size_t pdmx_scene_pack(const pdmx_scene_t *s, uint8_t *buf, size_t cap);
bool pdmx_scene_unpack(const uint8_t *buf, size_t len, pdmx_scene_t *s);

/* ---------- server messages (malloc'd JSON strings, free() them) ---------- */

typedef struct {
    const char *version;
    const char *build;                /* start of the firmware hash, NULL = leave out */
    bool trial;                       /* firmware from an update, not yet confirmed; sent only when true */
    const char *ip;
    bool has_rssi;
    int rssi;
    bool has_temp;
    float temp;
    uint32_t uptime_s;
    float fps;
    const char *ssid;
    const char *mode;                 /* "sta" | "ap" | "apsta" */
    const char *net_err;              /* last failed attempt: "auth" | "notfound" | "other"; NULL = leave out */
    pdmx_dmx_cfg_t cfg;
    const uint32_t *pos_ms;           /* position of each spot's sequence, NULL = leave out */
    uint32_t heap_free, heap_min;     /* bytes; 0 = leave out */
} pdmx_info_t;

/* dmx and pos_ms (position of each spot's sequence) may be NULL to leave the field out. */
char *pdmx_json_state(const pdmx_light_t *l, const uint8_t dmx[PDMX_FIXTURE_CHANNELS], const uint32_t pos_ms[PDMX_SPOTS]);
/* The scene list is printed scene by scene into one buffer (small memory peak); NULL if out of memory. */
char *pdmx_json_scenes(const pdmx_scenes_t *sc);
char *pdmx_json_info(const pdmx_info_t *info);
/* code: fixed id the page translates (see docs/protocol.md); msg: English text for logs and as fallback. */
char *pdmx_json_error(const char *code, const char *msg);

/* ---------- requests and firmware updates ---------- */

/* Is `host` (from the Host header, port allowed) one of this node's names? Accepted: `name`,
 * `name.local` and `name.<local router suffix>` (lan, home, home.arpa, localdomain, internal,
 * fritz.box, speedport.ip). Any other domain could be a DNS-rebinding page. IPs are checked
 * by the caller. */
bool pdmx_host_name_ok(const char *host, const char *name);

/* Start of an uploaded firmware file: image header, first segment header and the app description
 * up to the project name. */
#define PDMX_IMG_HEAD_LEN  112
typedef enum {
    PDMX_IMG_OK,      /* an ESP32-S3 firmware of `project` */
    PDMX_IMG_MORE,    /* fewer than PDMX_IMG_HEAD_LEN bytes yet */
    PDMX_IMG_BAD,     /* anything else: another chip, project, or no firmware at all */
} pdmx_img_t;
pdmx_img_t pdmx_image_check(const uint8_t *buf, size_t len, const char *project);

#ifdef __cplusplus
}
#endif
