#include "pdmx_core.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"

/* ---------- light state and DMX values ---------- */

void pdmx_light_init(pdmx_light_t *l)
{
    memset(l, 0, sizeof(*l));
    l->master = 128;                       /* half brightness on the very first start */
    for (int i = 0; i < PDMX_SPOTS; i++) {
        l->spots[i][3] = 255;              /* neutral white */
        l->dims[i] = 255;
    }
}

void pdmx_dmx_cfg_init(pdmx_dmx_cfg_t *cfg)
{
    cfg->addr = 1;
    cfg->frame = PDMX_FRAME_SHORT;
    cfg->interval_ms = PDMX_INTERVAL_DEFAULT_MS;
    memset(cfg->white, 255, sizeof(cfg->white));
}

static uint8_t scale(uint8_t v, uint8_t d)
{
    return (uint8_t)(((unsigned)v * d + 127) / 255);   /* same as Math.round(v * d / 255) */
}

void pdmx_compute_channels(const pdmx_light_t *l, uint8_t out[PDMX_FIXTURE_CHANNELS])
{
    if (l->blackout) {
        memset(out, 0, PDMX_FIXTURE_CHANNELS);
        return;
    }
    out[0] = l->master;
    for (int i = 0; i < PDMX_SPOTS; i++) {
        for (int j = 0; j < 4; j++) {
            out[1 + i * 4 + j] = scale(l->spots[i][j], l->dims[i]);
        }
    }
    out[PDMX_FIXTURE_CHANNELS - 1] = l->strobe;
}

void pdmx_render_universe(const pdmx_light_t *l, uint16_t addr, uint8_t universe[PDMX_UNIVERSE])
{
    memset(universe, 0, PDMX_UNIVERSE);
    if (addr < PDMX_ADDR_MIN || addr > PDMX_ADDR_MAX) {
        return;
    }
    pdmx_compute_channels(l, &universe[addr - 1]);
}

uint16_t pdmx_frame_slots(const pdmx_dmx_cfg_t *cfg)
{
    if (cfg->frame == PDMX_FRAME_FULL) {
        return PDMX_UNIVERSE;
    }
    unsigned n = (unsigned)cfg->addr + PDMX_FIXTURE_CHANNELS - 1;
    return (uint16_t)(n > PDMX_UNIVERSE ? PDMX_UNIVERSE : n);
}

uint32_t pdmx_frame_duration_us(uint16_t slots)
{
    return PDMX_BREAK_US + PDMX_MAB_US + (uint32_t)(slots + 1) * PDMX_SLOT_US;
}

uint16_t pdmx_interval_min_ms(const pdmx_dmx_cfg_t *cfg)
{
    /* one frame rounded up, plus 1 ms idle so consecutive frames stay apart */
    uint32_t ms = (pdmx_frame_duration_us(pdmx_frame_slots(cfg)) + 999) / 1000 + 1;
    return (uint16_t)(ms < 2 ? 2 : ms);
}

void pdmx_dmx_cfg_normalize(pdmx_dmx_cfg_t *cfg)
{
    if (cfg->addr < PDMX_ADDR_MIN) {
        cfg->addr = PDMX_ADDR_MIN;
    }
    if (cfg->addr > PDMX_ADDR_MAX) {
        cfg->addr = PDMX_ADDR_MAX;
    }
    if (cfg->frame != PDMX_FRAME_FULL) {
        cfg->frame = PDMX_FRAME_SHORT;
    }
    uint16_t lo = pdmx_interval_min_ms(cfg);
    if (cfg->interval_ms < lo) {
        cfg->interval_ms = lo;
    }
    if (cfg->interval_ms > PDMX_INTERVAL_MAX_MS) {
        cfg->interval_ms = PDMX_INTERVAL_MAX_MS;
    }
}

/* ---------- client messages ---------- */

/* Round and clamp a JSON number; false if it is not a number. */
static bool get_num(const cJSON *item, double lo, double hi, double *out)
{
    if (!cJSON_IsNumber(item)) {
        return false;
    }
    double v = item->valuedouble;
    if (isnan(v)) {
        return false;
    }
    v = floor(v + 0.5);
    *out = v < lo ? lo : v > hi ? hi : v;
    return true;
}

static bool get_byte(const cJSON *item, uint8_t *out)
{
    double v;
    if (!get_num(item, 0, 255, &v)) {
        return false;
    }
    *out = (uint8_t)v;
    return true;
}

static const char *parse_set(const cJSON *root, pdmx_msg_t *m)
{
    const cJSON *it;
    bool any = false;

    if ((it = cJSON_GetObjectItemCaseSensitive(root, "master")) != NULL) {
        if (!get_byte(it, &m->set.master)) {
            return "Ungültiger Wert für Gesamt.";
        }
        m->set.has_master = any = true;
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "strobe")) != NULL) {
        if (!get_byte(it, &m->set.strobe)) {
            return "Ungültiger Wert für Strobe.";
        }
        m->set.has_strobe = any = true;
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "blackout")) != NULL) {
        if (!cJSON_IsBool(it)) {
            return "Ungültiger Wert für Blackout.";
        }
        m->set.blackout = cJSON_IsTrue(it);
        m->set.has_blackout = any = true;
    }

    const cJSON *rgbw = cJSON_GetObjectItemCaseSensitive(root, "rgbw");
    const cJSON *dim = cJSON_GetObjectItemCaseSensitive(root, "dim");
    if (rgbw || dim) {
        const cJSON *spot = cJSON_GetObjectItemCaseSensitive(root, "spot");
        if (cJSON_IsString(spot) && strcmp(spot->valuestring, "all") == 0) {
            m->set.spot = PDMX_SPOT_ALL;
        } else if (cJSON_IsNumber(spot) && spot->valuedouble >= 0 && spot->valuedouble < PDMX_SPOTS
                   && spot->valuedouble == floor(spot->valuedouble)) {
            m->set.spot = (int)spot->valuedouble;
        } else {
            return "Ungültiger Spot.";
        }
    }
    if (rgbw) {
        if (!cJSON_IsArray(rgbw) || cJSON_GetArraySize(rgbw) != 4) {
            return "Ungültige Farbe.";
        }
        for (int j = 0; j < 4; j++) {
            if (!get_byte(cJSON_GetArrayItem(rgbw, j), &m->set.rgbw[j])) {
                return "Ungültige Farbe.";
            }
        }
        m->set.has_rgbw = any = true;
    }
    if (dim) {
        if (!get_byte(dim, &m->set.dim)) {
            return "Ungültige Helligkeit.";
        }
        m->set.has_dim = any = true;
    }
    return any ? NULL : "Nachricht ohne Inhalt.";
}

static const char *parse_scene(const cJSON *root, pdmx_msg_t *m)
{
    const cJSON *op = cJSON_GetObjectItemCaseSensitive(root, "op");
    if (!cJSON_IsString(op)) {
        return "Unbekannte Szenen-Aktion.";
    }
    if (strcmp(op->valuestring, "save") == 0) {
        m->scene.op = PDMX_SCENE_SAVE;
    } else if (strcmp(op->valuestring, "load") == 0) {
        m->scene.op = PDMX_SCENE_LOAD;
    } else if (strcmp(op->valuestring, "delete") == 0) {
        m->scene.op = PDMX_SCENE_DELETE;
    } else if (strcmp(op->valuestring, "move") == 0) {
        m->scene.op = PDMX_SCENE_MOVE;
    } else {
        return "Unbekannte Szenen-Aktion.";
    }
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(root, "name");
    if (!cJSON_IsString(name) || !pdmx_scene_name_valid(name->valuestring)) {
        return "Ungültiger Szenenname (1 bis 24 Zeichen).";
    }
    strcpy(m->scene.name, name->valuestring);   /* length checked by pdmx_scene_name_valid */
    m->scene.has_values = m->scene.has_to = false;

    const cJSON *to = cJSON_GetObjectItemCaseSensitive(root, "to");
    if (to || m->scene.op == PDMX_SCENE_MOVE) {
        double v;
        if (m->scene.op == PDMX_SCENE_LOAD || m->scene.op == PDMX_SCENE_DELETE
            || !get_num(to, 0, PDMX_MAX_SCENES - 1, &v)) {
            return "Ungültige Position.";
        }
        m->scene.to = (int)v;
        m->scene.has_to = true;
    }

    /* save with explicit values (used to undo an overwrite or a delete) */
    const cJSON *master = cJSON_GetObjectItemCaseSensitive(root, "master");
    const cJSON *spots = cJSON_GetObjectItemCaseSensitive(root, "spots");
    const cJSON *dims = cJSON_GetObjectItemCaseSensitive(root, "dims");
    if (master || spots || dims) {
        if (m->scene.op != PDMX_SCENE_SAVE || !master || !spots || !dims || !get_byte(master, &m->scene.master)
            || !cJSON_IsArray(spots) || cJSON_GetArraySize(spots) != PDMX_SPOTS
            || !cJSON_IsArray(dims) || cJSON_GetArraySize(dims) != PDMX_SPOTS) {
            return "Ungültige Szenenwerte.";
        }
        for (int i = 0; i < PDMX_SPOTS; i++) {
            const cJSON *sp = cJSON_GetArrayItem(spots, i);
            if (!cJSON_IsArray(sp) || cJSON_GetArraySize(sp) != 4
                || !get_byte(cJSON_GetArrayItem(dims, i), &m->scene.dims[i])) {
                return "Ungültige Szenenwerte.";
            }
            for (int c = 0; c < 4; c++) {
                if (!get_byte(cJSON_GetArrayItem(sp, c), &m->scene.spots[i][c])) {
                    return "Ungültige Szenenwerte.";
                }
            }
        }
        m->scene.has_values = true;
    }
    return NULL;
}

static const char *parse_config(const cJSON *root, pdmx_msg_t *m)
{
    const cJSON *it;
    double v;
    bool any = false;

    if ((it = cJSON_GetObjectItemCaseSensitive(root, "addr")) != NULL) {
        if (!get_num(it, PDMX_ADDR_MIN, PDMX_ADDR_MAX, &v)) {
            return "Ungültige Startadresse.";
        }
        m->config.addr = (uint16_t)v;
        m->config.has_addr = any = true;
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "frame")) != NULL) {
        if (cJSON_IsString(it) && strcmp(it->valuestring, "short") == 0) {
            m->config.frame = PDMX_FRAME_SHORT;
        } else if (cJSON_IsString(it) && strcmp(it->valuestring, "full") == 0) {
            m->config.frame = PDMX_FRAME_FULL;
        } else {
            return "Ungültige Paketlänge.";
        }
        m->config.has_frame = any = true;
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "interval")) != NULL) {
        if (!get_num(it, 0, PDMX_INTERVAL_MAX_MS, &v)) {
            return "Ungültige Rate.";
        }
        m->config.interval_ms = (uint16_t)v;
        m->config.has_interval = any = true;
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "white")) != NULL) {
        if (!cJSON_IsArray(it) || cJSON_GetArraySize(it) != 3) {
            return "Ungültiger Weiß-Abgleich.";
        }
        for (int i = 0; i < 3; i++) {
            if (!get_byte(cJSON_GetArrayItem(it, i), &m->config.white[i])) {
                return "Ungültiger Weiß-Abgleich.";
            }
        }
        m->config.has_white = any = true;
    }
    return any ? NULL : "Nachricht ohne Inhalt.";
}

const char *pdmx_msg_parse(const char *json, size_t len, pdmx_msg_t *out)
{
    memset(out, 0, sizeof(*out));
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return "Nachricht nicht lesbar.";
    }
    const char *err;
    const cJSON *type = cJSON_GetObjectItemCaseSensitive(root, "type");
    if (!cJSON_IsString(type)) {
        err = "Nachricht ohne Typ.";
    } else if (strcmp(type->valuestring, "set") == 0) {
        out->type = PDMX_MSG_SET;
        err = parse_set(root, out);
    } else if (strcmp(type->valuestring, "scene") == 0) {
        out->type = PDMX_MSG_SCENE;
        err = parse_scene(root, out);
    } else if (strcmp(type->valuestring, "config") == 0) {
        out->type = PDMX_MSG_CONFIG;
        err = parse_config(root, out);
    } else {
        err = "Unbekannter Nachrichtentyp.";
    }
    cJSON_Delete(root);
    return err;
}

static bool set_byte(uint8_t *dst, uint8_t v)
{
    bool changed = *dst != v;
    *dst = v;
    return changed;
}

bool pdmx_light_apply(pdmx_light_t *l, const pdmx_msg_t *m)
{
    if (m->type != PDMX_MSG_SET) {
        return false;
    }
    bool changed = false;
    if (m->set.has_master) {
        changed |= set_byte(&l->master, m->set.master);
    }
    if (m->set.has_strobe) {
        changed |= set_byte(&l->strobe, m->set.strobe);
    }
    if (m->set.has_blackout && l->blackout != m->set.blackout) {
        l->blackout = m->set.blackout;
        changed = true;
    }
    int first = m->set.spot == PDMX_SPOT_ALL ? 0 : m->set.spot;
    int last = m->set.spot == PDMX_SPOT_ALL ? PDMX_SPOTS - 1 : m->set.spot;
    for (int i = first; (m->set.has_rgbw || m->set.has_dim) && i <= last; i++) {
        for (int j = 0; m->set.has_rgbw && j < 4; j++) {
            changed |= set_byte(&l->spots[i][j], m->set.rgbw[j]);
        }
        if (m->set.has_dim) {
            changed |= set_byte(&l->dims[i], m->set.dim);
        }
    }
    return changed;
}

bool pdmx_dmx_cfg_apply(pdmx_dmx_cfg_t *cfg, const pdmx_msg_t *m)
{
    if (m->type != PDMX_MSG_CONFIG) {
        return false;
    }
    pdmx_dmx_cfg_t before = *cfg;
    if (m->config.has_addr) {
        cfg->addr = m->config.addr;
    }
    if (m->config.has_frame) {
        cfg->frame = m->config.frame;
    }
    if (m->config.has_interval) {
        cfg->interval_ms = m->config.interval_ms;
    }
    if (m->config.has_white) {
        memcpy(cfg->white, m->config.white, sizeof(cfg->white));
    }
    pdmx_dmx_cfg_normalize(cfg);
    /* field by field: the struct has padding bytes */
    return before.addr != cfg->addr || before.frame != cfg->frame || before.interval_ms != cfg->interval_ms
           || memcmp(before.white, cfg->white, sizeof(before.white)) != 0;
}

/* Count code points of valid UTF-8 without control characters; false if invalid. */
static bool utf8_count(const char *s, size_t len, size_t *chars)
{
    static const uint32_t min_cp[4] = {0, 0x80, 0x800, 0x10000};
    const uint8_t *p = (const uint8_t *)s;
    size_t i = 0, n = 0;

    while (i < len) {
        uint8_t c = p[i];
        uint32_t cp;
        int extra;
        if (c < 0x80) {
            cp = c;
            extra = 0;
        } else if ((c & 0xE0) == 0xC0) {
            cp = c & 0x1F;
            extra = 1;
        } else if ((c & 0xF0) == 0xE0) {
            cp = c & 0x0F;
            extra = 2;
        } else if ((c & 0xF8) == 0xF0) {
            cp = c & 0x07;
            extra = 3;
        } else {
            return false;
        }
        if (len - i < (size_t)extra + 1) {
            return false;
        }
        for (int k = 1; k <= extra; k++) {
            uint8_t cc = p[i + k];
            if ((cc & 0xC0) != 0x80) {
                return false;
            }
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (cp < min_cp[extra] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
            return false;                  /* overlong, out of range or surrogate */
        }
        if (cp < 0x20 || (cp >= 0x7F && cp <= 0x9F)) {
            return false;                  /* control characters */
        }
        i += (size_t)extra + 1;
        n++;
    }
    *chars = n;
    return true;
}

bool pdmx_scene_name_valid(const char *name)
{
    size_t len = strnlen(name, PDMX_SCENE_NAME_BYTES + 1);
    size_t chars;
    if (len == 0 || len > PDMX_SCENE_NAME_BYTES || !utf8_count(name, len, &chars)) {
        return false;
    }
    if (chars > PDMX_SCENE_NAME_CHARS) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (name[i] != ' ') {
            return true;
        }
    }
    return false;                          /* only spaces */
}

/* ---------- scenes ---------- */

int pdmx_scene_find(const pdmx_scenes_t *sc, const char *name)
{
    for (int i = 0; i < PDMX_MAX_SCENES; i++) {
        if (sc->slot[i].used && strcmp(sc->slot[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

int pdmx_scene_save(pdmx_scenes_t *sc, const char *name, const pdmx_light_t *l)
{
    int i = pdmx_scene_find(sc, name);
    if (i < 0) {
        uint32_t seq = 0;
        for (int k = 0; k < PDMX_MAX_SCENES; k++) {
            if (sc->slot[k].used && sc->slot[k].seq >= seq) {
                seq = sc->slot[k].seq + 1;
            }
        }
        for (int k = 0; k < PDMX_MAX_SCENES && i < 0; k++) {
            if (!sc->slot[k].used) {
                i = k;
            }
        }
        if (i < 0) {
            return -1;
        }
        memset(&sc->slot[i], 0, sizeof(sc->slot[i]));
        sc->slot[i].used = true;
        sc->slot[i].seq = seq;
        strncpy(sc->slot[i].name, name, PDMX_SCENE_NAME_BYTES);
    }
    pdmx_scene_t *s = &sc->slot[i];
    s->master = l->master;
    memcpy(s->spots, l->spots, sizeof(s->spots));
    memcpy(s->dims, l->dims, sizeof(s->dims));
    return i;
}

bool pdmx_scene_load(const pdmx_scenes_t *sc, const char *name, pdmx_light_t *l)
{
    int i = pdmx_scene_find(sc, name);
    if (i < 0) {
        return false;
    }
    const pdmx_scene_t *s = &sc->slot[i];
    l->master = s->master;
    memcpy(l->spots, s->spots, sizeof(l->spots));
    memcpy(l->dims, s->dims, sizeof(l->dims));
    l->blackout = false;
    return true;
}

int pdmx_scene_delete(pdmx_scenes_t *sc, const char *name)
{
    int i = pdmx_scene_find(sc, name);
    if (i >= 0) {
        memset(&sc->slot[i], 0, sizeof(sc->slot[i]));
    }
    return i;
}

int pdmx_scene_order(const pdmx_scenes_t *sc, int order[PDMX_MAX_SCENES])
{
    int n = 0;
    for (int i = 0; i < PDMX_MAX_SCENES; i++) {
        if (!sc->slot[i].used) {
            continue;
        }
        /* insertion sort by (seq, slot index); slots are visited in index order */
        int k = n++;
        while (k > 0 && sc->slot[order[k - 1]].seq > sc->slot[i].seq) {
            order[k] = order[k - 1];
            k--;
        }
        order[k] = i;
    }
    return n;
}

_Static_assert(PDMX_MAX_SCENES <= 31, "pdmx_scene_move returns the slots as bits of an int32_t");

int32_t pdmx_scene_move(pdmx_scenes_t *sc, const char *name, int to)
{
    int idx = pdmx_scene_find(sc, name);
    if (idx < 0) {
        return -1;
    }
    int order[PDMX_MAX_SCENES];
    int n = pdmx_scene_order(sc, order);
    int from = 0;
    while (order[from] != idx) {
        from++;
    }
    to = to < 0 ? 0 : to >= n ? n - 1 : to;
    if (from < to) {
        memmove(&order[from], &order[from + 1], (size_t)(to - from) * sizeof(int));
    } else if (from > to) {
        memmove(&order[to + 1], &order[to], (size_t)(from - to) * sizeof(int));
    }
    order[to] = idx;
    int32_t changed = 0;
    for (int k = 0; k < n; k++) {
        if (sc->slot[order[k]].seq != (uint32_t)k) {
            sc->slot[order[k]].seq = (uint32_t)k;
            changed |= (int32_t)1 << order[k];
        }
    }
    return changed;
}

/* ---------- storage format ---------- */

size_t pdmx_state_pack(const pdmx_light_t *l, uint8_t *buf, size_t cap)
{
    if (cap < PDMX_STATE_BLOB_SIZE) {
        return 0;
    }
    buf[0] = PDMX_STATE_BLOB_VERSION;
    buf[1] = l->master;
    buf[2] = l->blackout ? 1 : 0;
    memcpy(&buf[3], l->spots, PDMX_SPOTS * 4);
    memcpy(&buf[3 + PDMX_SPOTS * 4], l->dims, PDMX_SPOTS);
    return PDMX_STATE_BLOB_SIZE;
}

bool pdmx_state_unpack(const uint8_t *buf, size_t len, pdmx_light_t *l)
{
    if (len != PDMX_STATE_BLOB_SIZE || buf[0] != PDMX_STATE_BLOB_VERSION || buf[2] > 1) {
        return false;
    }
    memset(l, 0, sizeof(*l));              /* strobe always starts at 0 */
    l->master = buf[1];
    l->blackout = buf[2] == 1;
    memcpy(l->spots, &buf[3], PDMX_SPOTS * 4);
    memcpy(l->dims, &buf[3 + PDMX_SPOTS * 4], PDMX_SPOTS);
    return true;
}

size_t pdmx_scene_pack(const pdmx_scene_t *s, uint8_t *buf, size_t cap)
{
    size_t nlen = strnlen(s->name, PDMX_SCENE_NAME_BYTES + 1);
    size_t size = 1 + 4 + 1 + PDMX_SPOTS * 4 + PDMX_SPOTS + 1 + nlen;
    if (!s->used || nlen > PDMX_SCENE_NAME_BYTES || cap < size) {
        return 0;
    }
    uint8_t *p = buf;
    *p++ = PDMX_SCENE_BLOB_VERSION;
    for (int k = 0; k < 4; k++) {
        *p++ = (uint8_t)(s->seq >> (8 * k));     /* little endian */
    }
    *p++ = s->master;
    memcpy(p, s->spots, PDMX_SPOTS * 4);
    p += PDMX_SPOTS * 4;
    memcpy(p, s->dims, PDMX_SPOTS);
    p += PDMX_SPOTS;
    *p++ = (uint8_t)nlen;
    memcpy(p, s->name, nlen);
    return size;
}

bool pdmx_scene_unpack(const uint8_t *buf, size_t len, pdmx_scene_t *s)
{
    const size_t fixed = 1 + 4 + 1 + PDMX_SPOTS * 4 + PDMX_SPOTS + 1;
    if (len < fixed || buf[0] != PDMX_SCENE_BLOB_VERSION) {
        return false;
    }
    size_t nlen = buf[fixed - 1];
    if (nlen > PDMX_SCENE_NAME_BYTES || len != fixed + nlen) {
        return false;
    }
    pdmx_scene_t t;
    memset(&t, 0, sizeof(t));
    t.used = true;
    for (int k = 0; k < 4; k++) {
        t.seq |= (uint32_t)buf[1 + k] << (8 * k);
    }
    t.master = buf[5];
    memcpy(t.spots, &buf[6], PDMX_SPOTS * 4);
    memcpy(t.dims, &buf[6 + PDMX_SPOTS * 4], PDMX_SPOTS);
    memcpy(t.name, &buf[fixed], nlen);
    t.name[nlen] = '\0';
    if (!pdmx_scene_name_valid(t.name)) {
        return false;
    }
    *s = t;
    return true;
}

/* ---------- server messages ---------- */

static cJSON *byte_array(const uint8_t *v, int n)
{
    cJSON *a = cJSON_CreateArray();
    for (int i = 0; a && i < n; i++) {
        cJSON_AddItemToArray(a, cJSON_CreateNumber(v[i]));
    }
    return a;
}

static cJSON *spots_array(const uint8_t spots[PDMX_SPOTS][4])
{
    cJSON *a = cJSON_CreateArray();
    for (int i = 0; a && i < PDMX_SPOTS; i++) {
        cJSON_AddItemToArray(a, byte_array(spots[i], 4));
    }
    return a;
}

static char *print_and_free(cJSON *root)
{
    char *s = root ? cJSON_PrintUnformatted(root) : NULL;
    cJSON_Delete(root);
    return s;
}

char *pdmx_json_state(const pdmx_light_t *l, const uint8_t dmx[PDMX_FIXTURE_CHANNELS])
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        return NULL;
    }
    cJSON_AddStringToObject(root, "type", "state");
    cJSON_AddNumberToObject(root, "master", l->master);
    cJSON_AddBoolToObject(root, "blackout", l->blackout);
    cJSON_AddNumberToObject(root, "strobe", l->strobe);
    cJSON_AddItemToObject(root, "spots", spots_array(l->spots));
    cJSON_AddItemToObject(root, "dims", byte_array(l->dims, PDMX_SPOTS));
    if (dmx) {
        cJSON_AddItemToObject(root, "dmx", byte_array(dmx, PDMX_FIXTURE_CHANNELS));
    }
    return print_and_free(root);
}

char *pdmx_json_scenes(const pdmx_scenes_t *sc)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        return NULL;
    }
    cJSON_AddStringToObject(root, "type", "state");
    cJSON *list = cJSON_AddArrayToObject(root, "scenes");

    int order[PDMX_MAX_SCENES];
    int n = pdmx_scene_order(sc, order);
    for (int k = 0; k < n; k++) {
        const pdmx_scene_t *s = &sc->slot[order[k]];
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "name", s->name);
        cJSON_AddNumberToObject(o, "master", s->master);
        cJSON_AddItemToObject(o, "spots", spots_array(s->spots));
        cJSON_AddItemToObject(o, "dims", byte_array(s->dims, PDMX_SPOTS));
        cJSON_AddItemToArray(list, o);
    }
    return print_and_free(root);
}

char *pdmx_json_info(const pdmx_info_t *in)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        return NULL;
    }
    cJSON_AddStringToObject(root, "type", "info");
    cJSON *o = cJSON_AddObjectToObject(root, "info");
    cJSON_AddStringToObject(o, "version", in->version ? in->version : "");
    cJSON_AddStringToObject(o, "ip", in->ip ? in->ip : "");
    if (in->has_rssi) {
        cJSON_AddNumberToObject(o, "rssi", in->rssi);
    } else {
        cJSON_AddNullToObject(o, "rssi");
    }
    if (in->has_temp) {
        cJSON_AddNumberToObject(o, "temp", round(in->temp * 10.0) / 10.0);
    }
    cJSON_AddNumberToObject(o, "uptime", in->uptime_s);
    cJSON_AddNumberToObject(o, "fps", round(in->fps * 10.0) / 10.0);
    cJSON_AddStringToObject(o, "ssid", in->ssid ? in->ssid : "");
    cJSON_AddNumberToObject(o, "addr", in->cfg.addr);
    cJSON_AddStringToObject(o, "mode", in->mode ? in->mode : "sta");
    cJSON_AddStringToObject(o, "frame", in->cfg.frame == PDMX_FRAME_FULL ? "full" : "short");
    cJSON_AddNumberToObject(o, "interval", in->cfg.interval_ms);
    cJSON_AddItemToObject(o, "white", byte_array(in->cfg.white, 3));
    return print_and_free(root);
}

char *pdmx_json_error(const char *msg)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        return NULL;
    }
    cJSON_AddStringToObject(root, "type", "error");
    cJSON_AddStringToObject(root, "msg", msg);
    return print_and_free(root);
}
