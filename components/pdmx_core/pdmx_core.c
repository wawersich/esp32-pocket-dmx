#include "pdmx_core.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "cJSON.h"

/* ---------- light state and DMX values ---------- */

void pdmx_seq_single(pdmx_seq_t *q, const uint8_t c[4])
{
    memset(q, 0, sizeof(*q));
    q->n = 1;
    memcpy(q->c[0], c, 4);
    q->t_ms = PDMX_SEQ_T_DEFAULT_MS;
    q->fade = PDMX_SEQ_FADE_DEFAULT;
}

void pdmx_seq_normalize(pdmx_seq_t *q)
{
    if (q->n < 1) {
        q->n = 1;
    }
    if (q->n > PDMX_SEQ_MAX) {
        q->n = PDMX_SEQ_MAX;
    }
    memset(q->c[q->n], 0, (size_t)(PDMX_SEQ_MAX - q->n) * 4);
    if (q->t_ms < PDMX_SEQ_T_MIN_MS) {
        q->t_ms = PDMX_SEQ_T_MIN_MS;
    }
    if (q->t_ms > PDMX_SEQ_T_MAX_MS) {
        q->t_ms = PDMX_SEQ_T_MAX_MS;
    }
    if (q->fade > 100) {
        q->fade = 100;
    }
}

void pdmx_seq_colour(const pdmx_seq_t *q, int64_t pos_us, uint8_t out[4])
{
    if (q->n < 2) {
        memcpy(out, q->c[0], 4);
        return;
    }
    const int64_t t = (int64_t)q->t_ms * 1000;           /* µs per colour */
    if (pos_us < 0) {
        pos_us = 0;
    }
    const int k = (int)((pos_us / t) % q->n);
    const uint64_t r = (uint64_t)(pos_us % t);            /* µs into colour k */
    const uint64_t f = (uint64_t)t * q->fade / 100;       /* fading part */
    if (r >= f) {
        memcpy(out, q->c[k], 4);
        return;
    }
    const uint8_t *a = q->c[(k + q->n - 1) % q->n], *b = q->c[k];
    for (int j = 0; j < 4; j++) {
        out[j] = (uint8_t)((a[j] * (f - r) + b[j] * r + f / 2) / f);
    }
}

bool pdmx_spot_runs(const pdmx_light_t *l, int i)
{
    return l->play && l->spot[i].n > 1;
}

const uint8_t *pdmx_spot_colour(const pdmx_light_t *l, int i)
{
    return l->spot[i].c[l->cur[i] < l->spot[i].n ? l->cur[i] : 0];
}

void pdmx_light_init(pdmx_light_t *l)
{
    memset(l, 0, sizeof(*l));
    l->master = 128;                       /* half brightness on the very first start */
    l->play = true;
    const uint8_t white[4] = {0, 0, 0, 255};   /* neutral white */
    for (int i = 0; i < PDMX_SPOTS; i++) {
        pdmx_seq_single(&l->spot[i], white);
        l->dims[i] = 255;
    }
}

void pdmx_dmx_cfg_init(pdmx_dmx_cfg_t *cfg)
{
    cfg->addr = 1;
    cfg->frame = PDMX_FRAME_SHORT;
    cfg->interval_ms = PDMX_INTERVAL_DEFAULT_MS;
    memset(cfg->white, 255, sizeof(cfg->white));
    memset(cfg->white_level, 255, sizeof(cfg->white_level));
}

static uint8_t scale(uint8_t v, uint8_t d)
{
    return (uint8_t)(((unsigned)v * d + 127) / 255);   /* same as Math.round(v * d / 255) */
}

void pdmx_white_correct(const uint8_t white[3], uint8_t rgb[3])
{
    if (!white) {
        return;
    }
    unsigned mx = white[0] > white[1] ? white[0] : white[1];
    mx = mx > white[2] ? mx : white[2];
    if (mx == 0) {
        return;                                 /* no usable calibration */
    }
    unsigned m = rgb[0] < rgb[1] ? rgb[0] : rgb[1];
    m = m < rgb[2] ? m : rgb[2];
    for (int i = 0; i < 3; i++) {
        rgb[i] = (uint8_t)(rgb[i] - m + (m * white[i] + mx / 2) / mx);   /* white[i] <= mx: stays <= 255 */
    }
}

void pdmx_compute_channels(const pdmx_light_t *l, const int64_t pos_us[PDMX_SPOTS],
                           const uint8_t (*white)[3], uint8_t out[PDMX_FIXTURE_CHANNELS])
{
    if (l->blackout) {
        memset(out, 0, PDMX_FIXTURE_CHANNELS);
        return;
    }
    out[0] = l->master;
    for (int i = 0; i < PDMX_SPOTS; i++) {
        uint8_t c[4];
        if (pos_us && pdmx_spot_runs(l, i)) {
            pdmx_seq_colour(&l->spot[i], pos_us[i], c);
        } else {
            memcpy(c, pdmx_spot_colour(l, i), 4);
        }
        pdmx_white_correct(white ? white[i] : NULL, c);   /* red, green, blue; the white LEDs stay */
        for (int j = 0; j < 4; j++) {
            out[1 + i * 4 + j] = scale(c[j], l->dims[i]);
        }
    }
    out[PDMX_FIXTURE_CHANNELS - 1] = l->strobe;
}

void pdmx_render_universe(const pdmx_light_t *l, const int64_t pos_us[PDMX_SPOTS], uint16_t addr,
                          const uint8_t (*white)[3], uint8_t universe[PDMX_UNIVERSE])
{
    memset(universe, 0, PDMX_UNIVERSE);
    if (addr < PDMX_ADDR_MIN || addr > PDMX_ADDR_MAX) {
        return;
    }
    pdmx_compute_channels(l, pos_us, white, &universe[addr - 1]);
}

void pdmx_render_compare(int spot, const uint8_t rgb[3], uint16_t addr, uint8_t universe[PDMX_UNIVERSE])
{
    memset(universe, 0, PDMX_UNIVERSE);
    if (addr < PDMX_ADDR_MIN || addr > PDMX_ADDR_MAX) {
        return;
    }
    uint8_t *ch = &universe[addr - 1];
    ch[0] = 255;
    for (int i = 0; i < PDMX_SPOTS; i++) {
        if (i == spot) {
            memcpy(&ch[1 + i * 4], rgb, 3);     /* the mix, not corrected */
        } else {
            ch[1 + i * 4 + 3] = 255;            /* white LEDs */
        }
    }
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
    /* the white balance is kept at full scale: a mix stored dark would lose its ratio to rounding */
    for (int s = 0; s < PDMX_SPOTS; s++) {
        uint8_t *w = cfg->white[s];
        unsigned mx = w[0] > w[1] ? w[0] : w[1];
        mx = mx > w[2] ? mx : w[2];
        if (mx > 0 && mx < 255) {
            for (int i = 0; i < 3; i++) {
                w[i] = (uint8_t)((w[i] * 255u + mx / 2) / mx);
            }
        }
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

/* "rrggbbww" -> 4 bytes */
static bool get_hex_colour(const cJSON *it, uint8_t out[4])
{
    if (!cJSON_IsString(it) || strlen(it->valuestring) != 8) {
        return false;
    }
    for (int j = 0; j < 4; j++) {
        unsigned v = 0;
        for (int k = 0; k < 2; k++) {
            char ch = it->valuestring[j * 2 + k];
            int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10
                  : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
            if (d < 0) {
                return false;
            }
            v = v * 16 + (unsigned)d;
        }
        out[j] = (uint8_t)v;
    }
    return true;
}

/* {"c":["rrggbbww",...],"t":ms,"f":%} */
static bool get_seq(const cJSON *o, pdmx_seq_t *q)
{
    const cJSON *c = cJSON_GetObjectItemCaseSensitive(o, "c");
    const cJSON *t = cJSON_GetObjectItemCaseSensitive(o, "t");
    const cJSON *f = cJSON_GetObjectItemCaseSensitive(o, "f");
    double tv, fv;
    if (!cJSON_IsObject(o) || !cJSON_IsArray(c) || !get_num(t, PDMX_SEQ_T_MIN_MS, PDMX_SEQ_T_MAX_MS, &tv)
        || !get_num(f, 0, 100, &fv)) {
        return false;
    }
    int n = cJSON_GetArraySize(c);
    if (n < 1 || n > PDMX_SEQ_MAX) {
        return false;
    }
    memset(q, 0, sizeof(*q));
    q->n = (uint8_t)n;
    q->t_ms = (uint16_t)tv;
    q->fade = (uint8_t)fv;
    for (int k = 0; k < n; k++) {
        if (!get_hex_colour(cJSON_GetArrayItem(c, k), q->c[k])) {
            return false;
        }
    }
    return true;
}

static bool get_rgbw(const cJSON *a, uint8_t out[4])
{
    if (!cJSON_IsArray(a) || cJSON_GetArraySize(a) != 4) {
        return false;
    }
    for (int j = 0; j < 4; j++) {
        if (!get_byte(cJSON_GetArrayItem(a, j), &out[j])) {
            return false;
        }
    }
    return true;
}

static const char *parse_set(const cJSON *root, pdmx_msg_t *m)
{
    const cJSON *it;
    bool any = false;

    if ((it = cJSON_GetObjectItemCaseSensitive(root, "master")) != NULL) {
        if (!get_byte(it, &m->set.master)) {
            return "Invalid master value.";
        }
        m->set.has_master = any = true;
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "strobe")) != NULL) {
        if (!get_byte(it, &m->set.strobe)) {
            return "Invalid strobe value.";
        }
        m->set.has_strobe = any = true;
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "blackout")) != NULL) {
        if (!cJSON_IsBool(it)) {
            return "Invalid blackout value.";
        }
        m->set.blackout = cJSON_IsTrue(it);
        m->set.has_blackout = any = true;
    }

    if ((it = cJSON_GetObjectItemCaseSensitive(root, "play")) != NULL) {
        if (!cJSON_IsBool(it)) {
            return "Invalid play value.";
        }
        m->set.play = cJSON_IsTrue(it);
        m->set.has_play = any = true;
    }

    const cJSON *rgbw = cJSON_GetObjectItemCaseSensitive(root, "rgbw");
    const cJSON *dim = cJSON_GetObjectItemCaseSensitive(root, "dim");
    const cJSON *seq = cJSON_GetObjectItemCaseSensitive(root, "seq");
    const cJSON *cur = cJSON_GetObjectItemCaseSensitive(root, "cur");
    if (rgbw && seq) {
        return "Colour and sequence in the same message.";
    }
    if (rgbw || dim || seq || cur) {
        const cJSON *spot = cJSON_GetObjectItemCaseSensitive(root, "spot");
        if (cJSON_IsString(spot) && strcmp(spot->valuestring, "all") == 0) {
            m->set.spot = PDMX_SPOT_ALL;
        } else if (cJSON_IsNumber(spot) && spot->valuedouble >= 0 && spot->valuedouble < PDMX_SPOTS
                   && spot->valuedouble == floor(spot->valuedouble)) {
            m->set.spot = (int)spot->valuedouble;
        } else {
            return "Invalid spot.";
        }
    }
    if (rgbw) {
        if (!get_rgbw(rgbw, m->set.rgbw)) {
            return "Invalid colour.";
        }
        m->set.has_rgbw = any = true;
    }
    if (seq) {
        if (!get_seq(seq, &m->set.seq)) {
            return "Invalid sequence.";
        }
        m->set.has_seq = any = true;
    }
    if (cur) {
        double v;
        if (!get_num(cur, 0, PDMX_SEQ_MAX - 1, &v)) {
            return "Invalid selected colour.";
        }
        m->set.cur = (uint8_t)v;
        m->set.has_cur = any = true;
    }
    if (dim) {
        if (!get_byte(dim, &m->set.dim)) {
            return "Invalid brightness.";
        }
        m->set.has_dim = any = true;
    }
    return any ? NULL : "Message without content.";
}

static const char *parse_scene(const cJSON *root, pdmx_msg_t *m)
{
    const cJSON *op = cJSON_GetObjectItemCaseSensitive(root, "op");
    if (!cJSON_IsString(op)) {
        return "Unknown scene action.";
    }
    if (strcmp(op->valuestring, "save") == 0) {
        m->scene.op = PDMX_SCENE_SAVE;
    } else if (strcmp(op->valuestring, "load") == 0) {
        m->scene.op = PDMX_SCENE_LOAD;
    } else if (strcmp(op->valuestring, "delete") == 0) {
        m->scene.op = PDMX_SCENE_DELETE;
    } else if (strcmp(op->valuestring, "move") == 0) {
        m->scene.op = PDMX_SCENE_MOVE;
    } else if (strcmp(op->valuestring, "rename") == 0) {
        m->scene.op = PDMX_SCENE_RENAME;
    } else {
        return "Unknown scene action.";
    }
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(root, "name");
    if (!cJSON_IsString(name) || !pdmx_scene_name_valid(name->valuestring)) {
        return "Invalid scene name (1 to 24 characters).";
    }
    strcpy(m->scene.name, name->valuestring);   /* length checked by pdmx_scene_name_valid */
    m->scene.has_values = m->scene.has_to = false;

    const cJSON *nn = cJSON_GetObjectItemCaseSensitive(root, "new");
    if (nn || m->scene.op == PDMX_SCENE_RENAME) {
        if (m->scene.op != PDMX_SCENE_RENAME || !cJSON_IsString(nn) || !pdmx_scene_name_valid(nn->valuestring)) {
            return "Invalid new name (1 to 24 characters).";
        }
        strcpy(m->scene.new_name, nn->valuestring);
    }

    const cJSON *to = cJSON_GetObjectItemCaseSensitive(root, "to");
    if (to || m->scene.op == PDMX_SCENE_MOVE) {
        double v;
        if (m->scene.op == PDMX_SCENE_LOAD || m->scene.op == PDMX_SCENE_DELETE
            || !get_num(to, 0, PDMX_MAX_SCENES - 1, &v)) {
            return "Invalid position.";
        }
        m->scene.to = (int)v;
        m->scene.has_to = true;
    }

    /* save with explicit values (used to undo an overwrite or a delete): master, dims and either
     * "seq" (4 sequences) or, the older form, "spots" (4 colours) */
    const cJSON *master = cJSON_GetObjectItemCaseSensitive(root, "master");
    const cJSON *spots = cJSON_GetObjectItemCaseSensitive(root, "spots");
    const cJSON *seqs = cJSON_GetObjectItemCaseSensitive(root, "seq");
    const cJSON *dims = cJSON_GetObjectItemCaseSensitive(root, "dims");
    if (master || spots || seqs || dims) {
        const cJSON *list = seqs ? seqs : spots;
        if (m->scene.op != PDMX_SCENE_SAVE || !master || !list || !dims || (spots && seqs)
            || !get_byte(master, &m->scene.master)
            || !cJSON_IsArray(list) || cJSON_GetArraySize(list) != PDMX_SPOTS
            || !cJSON_IsArray(dims) || cJSON_GetArraySize(dims) != PDMX_SPOTS) {
            return "Invalid scene values.";
        }
        for (int i = 0; i < PDMX_SPOTS; i++) {
            const cJSON *sp = cJSON_GetArrayItem(list, i);
            uint8_t c[4];
            if (!get_byte(cJSON_GetArrayItem(dims, i), &m->scene.dims[i])) {
                return "Invalid scene values.";
            }
            if (seqs ? !get_seq(sp, &m->scene.spot[i]) : !get_rgbw(sp, c)) {
                return "Invalid scene values.";
            }
            if (!seqs) {
                pdmx_seq_single(&m->scene.spot[i], c);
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
            return "Invalid start address.";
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
            return "Invalid frame length.";
        }
        m->config.has_frame = any = true;
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "interval")) != NULL) {
        if (!get_num(it, 0, PDMX_INTERVAL_MAX_MS, &v)) {
            return "Invalid rate.";
        }
        m->config.interval_ms = (uint16_t)v;
        m->config.has_interval = any = true;
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "white")) != NULL) {
        if (!cJSON_IsArray(it) || cJSON_GetArraySize(it) != 3) {
            return "Invalid white calibration.";
        }
        for (int i = 0; i < 3; i++) {
            if (!get_byte(cJSON_GetArrayItem(it, i), &m->config.white[i])) {
                return "Invalid white calibration.";
            }
        }
        m->config.has_white = any = true;
    }
    m->config.spot = PDMX_SPOT_ALL;
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "spot")) != NULL) {
        if (!get_num(it, 0, PDMX_SPOTS - 1, &v) || v != it->valuedouble) {
            return "Invalid spot.";
        }
        m->config.spot = (int)v;
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "white_level")) != NULL) {
        if (!get_byte(it, &m->config.white_level)) {
            return "Invalid white calibration.";
        }
        m->config.has_white_level = any = true;
    }
    return any ? NULL : "Message without content.";
}

const char *pdmx_msg_parse(const char *json, size_t len, pdmx_msg_t *out)
{
    memset(out, 0, sizeof(*out));
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return "Message not readable.";
    }
    const char *err;
    const cJSON *type = cJSON_GetObjectItemCaseSensitive(root, "type");
    if (!cJSON_IsString(type)) {
        err = "Message without type.";
    } else if (strcmp(type->valuestring, "set") == 0) {
        out->type = PDMX_MSG_SET;
        err = parse_set(root, out);
    } else if (strcmp(type->valuestring, "scene") == 0) {
        out->type = PDMX_MSG_SCENE;
        err = parse_scene(root, out);
    } else if (strcmp(type->valuestring, "config") == 0) {
        out->type = PDMX_MSG_CONFIG;
        err = parse_config(root, out);
    } else if (strcmp(type->valuestring, "cal") == 0) {
        /* {"type":"cal","show":[r,g,b]} shows the white balance comparison, "show":null ends it */
        out->type = PDMX_MSG_CAL;
        const cJSON *show = cJSON_GetObjectItemCaseSensitive(root, "show");
        const cJSON *spot = cJSON_GetObjectItemCaseSensitive(root, "spot");
        double sv = 0;
        err = NULL;
        if (spot && (!get_num(spot, 0, PDMX_SPOTS - 1, &sv) || sv != spot->valuedouble)) {
            err = "Invalid spot.";
        } else if (cJSON_IsNull(show)) {
            out->cal.show = false;
        } else if (cJSON_IsArray(show) && cJSON_GetArraySize(show) == 3) {
            out->cal.show = true;
            for (int i = 0; i < 3 && !err; i++) {
                if (!get_byte(cJSON_GetArrayItem(show, i), &out->cal.rgb[i])) {
                    err = "Invalid comparison colour.";
                }
            }
        } else {
            err = "Invalid comparison colour.";
        }
        out->cal.spot = (int)sv;
    } else {
        err = "Unknown message type.";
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
    if (m->set.has_play && l->play != m->set.play) {
        l->play = m->set.play;
        changed = true;
    }
    int first = m->set.spot == PDMX_SPOT_ALL ? 0 : m->set.spot;
    int last = m->set.spot == PDMX_SPOT_ALL ? PDMX_SPOTS - 1 : m->set.spot;
    bool spot_fields = m->set.has_rgbw || m->set.has_dim || m->set.has_seq || m->set.has_cur;
    for (int i = first; spot_fields && i <= last; i++) {
        pdmx_seq_t *q = &l->spot[i];
        if (m->set.has_seq && memcmp(q, &m->set.seq, sizeof(*q)) != 0) {
            *q = m->set.seq;
            pdmx_seq_normalize(q);
            changed = true;
        }
        if (m->set.has_cur) {
            changed |= set_byte(&l->cur[i], m->set.cur < q->n ? m->set.cur : (uint8_t)(q->n - 1));
        }
        if (l->cur[i] >= q->n) {                /* the sequence got shorter */
            l->cur[i] = (uint8_t)(q->n - 1);
            changed = true;
        }
        for (int j = 0; m->set.has_rgbw && j < 4; j++) {   /* the selected colour */
            changed |= set_byte(&q->c[l->cur[i]][j], m->set.rgbw[j]);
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
    for (int s = 0; s < PDMX_SPOTS; s++) {
        if (m->config.spot != PDMX_SPOT_ALL && m->config.spot != s) {
            continue;
        }
        if (m->config.has_white) {
            memcpy(cfg->white[s], m->config.white, 3);
            if (!m->config.has_white_level) {   /* an older page sends the mix at its brightness */
                const uint8_t *w = m->config.white;
                unsigned mx = w[0] > w[1] ? w[0] : w[1];
                cfg->white_level[s] = (uint8_t)(mx > w[2] ? mx : w[2]);
            }
        }
        if (m->config.has_white_level) {
            cfg->white_level[s] = m->config.white_level;
        }
    }
    pdmx_dmx_cfg_normalize(cfg);
    /* field by field: the struct has padding bytes */
    return before.addr != cfg->addr || before.frame != cfg->frame || before.interval_ms != cfg->interval_ms
           || memcmp(before.white, cfg->white, sizeof(before.white)) != 0
           || memcmp(before.white_level, cfg->white_level, sizeof(before.white_level)) != 0;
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
    memcpy(s->spot, l->spot, sizeof(s->spot));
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
    memcpy(l->spot, s->spot, sizeof(l->spot));
    memcpy(l->dims, s->dims, sizeof(l->dims));
    memset(l->cur, 0, sizeof(l->cur));
    l->play = true;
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

int pdmx_scene_rename(pdmx_scenes_t *sc, const char *name, const char *new_name)
{
    int i = pdmx_scene_find(sc, name);
    if (i < 0) {
        return -1;
    }
    int j = pdmx_scene_find(sc, new_name);
    if (j >= 0 && j != i) {
        return -2;
    }
    memset(sc->slot[i].name, 0, sizeof(sc->slot[i].name));
    strncpy(sc->slot[i].name, new_name, PDMX_SCENE_NAME_BYTES);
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

/* sequence: n, t (2 bytes, little endian), fade, n colours */
static size_t seq_pack(const pdmx_seq_t *q, uint8_t *p)
{
    p[0] = q->n;
    p[1] = (uint8_t)q->t_ms;
    p[2] = (uint8_t)(q->t_ms >> 8);
    p[3] = q->fade;
    memcpy(&p[4], q->c, (size_t)q->n * 4);
    return 4 + (size_t)q->n * 4;
}

/* returns the bytes used, 0 if invalid or too short */
static size_t seq_unpack(const uint8_t *p, size_t len, pdmx_seq_t *q)
{
    if (len < 4 || p[0] < 1 || p[0] > PDMX_SEQ_MAX || len < 4 + (size_t)p[0] * 4) {
        return 0;
    }
    memset(q, 0, sizeof(*q));
    q->n = p[0];
    q->t_ms = (uint16_t)(p[1] | p[2] << 8);
    q->fade = p[3];
    if (q->t_ms < PDMX_SEQ_T_MIN_MS || q->t_ms > PDMX_SEQ_T_MAX_MS || q->fade > 100) {
        return 0;
    }
    memcpy(q->c, &p[4], (size_t)q->n * 4);
    return 4 + (size_t)q->n * 4;
}

/* version 2: ver, master, blackout, play, dims[4], cur[4], 4 sequences */
size_t pdmx_state_pack(const pdmx_light_t *l, uint8_t *buf, size_t cap)
{
    if (cap < PDMX_STATE_BLOB_MAX) {
        return 0;
    }
    uint8_t *p = buf;
    *p++ = PDMX_STATE_BLOB_VERSION;
    *p++ = l->master;
    *p++ = l->blackout ? 1 : 0;
    *p++ = l->play ? 1 : 0;
    memcpy(p, l->dims, PDMX_SPOTS);
    p += PDMX_SPOTS;
    memcpy(p, l->cur, PDMX_SPOTS);
    p += PDMX_SPOTS;
    for (int i = 0; i < PDMX_SPOTS; i++) {
        p += seq_pack(&l->spot[i], p);
    }
    return (size_t)(p - buf);
}

bool pdmx_state_unpack(const uint8_t *buf, size_t len, pdmx_light_t *l)
{
    pdmx_light_t t;
    memset(&t, 0, sizeof(t));              /* strobe always starts at 0 */
    const size_t v1 = 3 + PDMX_SPOTS * 4 + PDMX_SPOTS;
    if (len == v1 && buf[0] == 1 && buf[2] <= 1) {
        /* version 1: one colour per spot */
        t.master = buf[1];
        t.blackout = buf[2] == 1;
        t.play = true;
        for (int i = 0; i < PDMX_SPOTS; i++) {
            pdmx_seq_single(&t.spot[i], &buf[3 + i * 4]);
        }
        memcpy(t.dims, &buf[3 + PDMX_SPOTS * 4], PDMX_SPOTS);
        *l = t;
        return true;
    }
    const size_t head = 4 + 2 * PDMX_SPOTS;
    if (len < head || buf[0] != 2 || buf[2] > 1 || buf[3] > 1) {
        return false;
    }
    t.master = buf[1];
    t.blackout = buf[2] == 1;
    t.play = buf[3] == 1;
    memcpy(t.dims, &buf[4], PDMX_SPOTS);
    memcpy(t.cur, &buf[4 + PDMX_SPOTS], PDMX_SPOTS);
    size_t at = head;
    for (int i = 0; i < PDMX_SPOTS; i++) {
        size_t used = seq_unpack(&buf[at], len - at, &t.spot[i]);
        if (!used) {
            return false;
        }
        at += used;
        if (t.cur[i] >= t.spot[i].n) {
            t.cur[i] = 0;
        }
    }
    if (at != len) {
        return false;
    }
    *l = t;
    return true;
}

/* version 2: ver, order (4, little endian), master, dims[4], 4 sequences, name length, name */
size_t pdmx_scene_pack(const pdmx_scene_t *s, uint8_t *buf, size_t cap)
{
    size_t nlen = strnlen(s->name, PDMX_SCENE_NAME_BYTES + 1);
    if (!s->used || nlen > PDMX_SCENE_NAME_BYTES || cap < PDMX_SCENE_BLOB_MAX) {
        return 0;
    }
    uint8_t *p = buf;
    *p++ = PDMX_SCENE_BLOB_VERSION;
    for (int k = 0; k < 4; k++) {
        *p++ = (uint8_t)(s->seq >> (8 * k));
    }
    *p++ = s->master;
    memcpy(p, s->dims, PDMX_SPOTS);
    p += PDMX_SPOTS;
    for (int i = 0; i < PDMX_SPOTS; i++) {
        p += seq_pack(&s->spot[i], p);
    }
    *p++ = (uint8_t)nlen;
    memcpy(p, s->name, nlen);
    return (size_t)(p - buf) + nlen;
}

static bool scene_name_at(const uint8_t *buf, size_t len, size_t at, pdmx_scene_t *t)
{
    if (at >= len) {
        return false;
    }
    size_t nlen = buf[at];
    if (nlen > PDMX_SCENE_NAME_BYTES || len != at + 1 + nlen) {
        return false;
    }
    memcpy(t->name, &buf[at + 1], nlen);
    t->name[nlen] = '\0';
    return pdmx_scene_name_valid(t->name);
}

bool pdmx_scene_unpack(const uint8_t *buf, size_t len, pdmx_scene_t *s)
{
    if (len < 6) {
        return false;
    }
    pdmx_scene_t t;
    memset(&t, 0, sizeof(t));
    t.used = true;
    for (int k = 0; k < 4; k++) {
        t.seq |= (uint32_t)buf[1 + k] << (8 * k);
    }
    t.master = buf[5];
    if (buf[0] == 1) {
        /* version 1: master, 4 colours, dims, name */
        const size_t fixed = 6 + PDMX_SPOTS * 4 + PDMX_SPOTS;
        if (len < fixed + 1) {
            return false;
        }
        for (int i = 0; i < PDMX_SPOTS; i++) {
            pdmx_seq_single(&t.spot[i], &buf[6 + i * 4]);
        }
        memcpy(t.dims, &buf[6 + PDMX_SPOTS * 4], PDMX_SPOTS);
        if (!scene_name_at(buf, len, fixed, &t)) {
            return false;
        }
    } else if (buf[0] == 2) {
        size_t at = 6;
        if (len < at + PDMX_SPOTS) {
            return false;
        }
        memcpy(t.dims, &buf[at], PDMX_SPOTS);
        at += PDMX_SPOTS;
        for (int i = 0; i < PDMX_SPOTS; i++) {
            size_t used = seq_unpack(&buf[at], len - at, &t.spot[i]);
            if (!used) {
                return false;
            }
            at += used;
        }
        if (!scene_name_at(buf, len, at, &t)) {
            return false;
        }
    } else {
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

/* the selected colours, as [[r,g,b,w] x 4] */
static cJSON *colours_array(const pdmx_light_t *l)
{
    cJSON *a = cJSON_CreateArray();
    for (int i = 0; a && i < PDMX_SPOTS; i++) {
        cJSON_AddItemToArray(a, byte_array(pdmx_spot_colour(l, i), 4));
    }
    return a;
}

/* {"c":["rrggbbww",...],"t":ms,"f":%}: colours as text keep the scene list small */
static cJSON *seq_object(const pdmx_seq_t *q)
{
    cJSON *o = cJSON_CreateObject();
    cJSON *c = o ? cJSON_AddArrayToObject(o, "c") : NULL;
    for (int k = 0; c && k < q->n; k++) {
        char hex[9];
        snprintf(hex, sizeof(hex), "%02x%02x%02x%02x", q->c[k][0], q->c[k][1], q->c[k][2], q->c[k][3]);
        cJSON_AddItemToArray(c, cJSON_CreateString(hex));
    }
    if (o) {
        cJSON_AddNumberToObject(o, "t", q->t_ms);
        cJSON_AddNumberToObject(o, "f", q->fade);
    }
    return o;
}

static cJSON *seq_array(const pdmx_seq_t spot[PDMX_SPOTS])
{
    cJSON *a = cJSON_CreateArray();
    for (int i = 0; a && i < PDMX_SPOTS; i++) {
        cJSON_AddItemToArray(a, seq_object(&spot[i]));
    }
    return a;
}

static cJSON *u32_array(const uint32_t *v, int n)
{
    cJSON *a = cJSON_CreateArray();
    for (int i = 0; a && i < n; i++) {
        cJSON_AddItemToArray(a, cJSON_CreateNumber(v[i]));
    }
    return a;
}

static char *print_and_free(cJSON *root)
{
    char *s = root ? cJSON_PrintUnformatted(root) : NULL;
    cJSON_Delete(root);
    return s;
}

char *pdmx_json_state(const pdmx_light_t *l, const uint8_t dmx[PDMX_FIXTURE_CHANNELS], const uint32_t pos_ms[PDMX_SPOTS])
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        return NULL;
    }
    cJSON_AddStringToObject(root, "type", "state");
    cJSON_AddNumberToObject(root, "master", l->master);
    cJSON_AddBoolToObject(root, "blackout", l->blackout);
    cJSON_AddNumberToObject(root, "strobe", l->strobe);
    cJSON_AddItemToObject(root, "spots", colours_array(l));
    cJSON_AddItemToObject(root, "dims", byte_array(l->dims, PDMX_SPOTS));
    cJSON_AddItemToObject(root, "seq", seq_array(l->spot));
    cJSON_AddItemToObject(root, "cur", byte_array(l->cur, PDMX_SPOTS));
    cJSON_AddBoolToObject(root, "play", l->play);
    if (pos_ms) {
        cJSON_AddItemToObject(root, "pos", u32_array(pos_ms, PDMX_SPOTS));
    }
    if (dmx) {
        cJSON_AddItemToObject(root, "dmx", byte_array(dmx, PDMX_FIXTURE_CHANNELS));
    }
    return print_and_free(root);
}

char *pdmx_json_scenes(const pdmx_scenes_t *sc)
{
    /* one small cJSON tree per scene, printed and freed at once: the whole list as one tree
     * would need far more memory than the text */
    static const char head[] = "{\"type\":\"state\",\"scenes\":[";
    size_t cap = 1024, len = strlen(head);
    char *out = malloc(cap);
    if (!out) {
        return NULL;
    }
    memcpy(out, head, len);
    int order[PDMX_MAX_SCENES];
    int n = pdmx_scene_order(sc, order);
    for (int k = 0; k < n; k++) {
        const pdmx_scene_t *s = &sc->slot[order[k]];
        cJSON *o = cJSON_CreateObject();
        bool ok = o && cJSON_AddStringToObject(o, "name", s->name) && cJSON_AddNumberToObject(o, "master", s->master)
                  && cJSON_AddItemToObject(o, "dims", byte_array(s->dims, PDMX_SPOTS))
                  && cJSON_AddItemToObject(o, "seq", seq_array(s->spot));
        char *one = ok ? cJSON_PrintUnformatted(o) : NULL;   /* a scene missing a part counts as failure */
        cJSON_Delete(o);
        size_t add = one ? strlen(one) : 0;
        /* room for a comma, the scene, the closing "]}" and the final NUL */
        if (!one || len + 1 + add + 3 > cap) {
            size_t want = len + 1 + add + 3 + 1024;
            char *bigger = one ? realloc(out, want) : NULL;
            if (!bigger) {
                free(one);
                free(out);
                return NULL;                    /* never a silently shortened list */
            }
            out = bigger;
            cap = want;
        }
        if (k) {
            out[len++] = ',';
        }
        memcpy(&out[len], one, add);
        len += add;
        free(one);
    }
    out[len++] = ']';
    out[len++] = '}';
    out[len] = '\0';
    return out;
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
    if (in->build) {
        cJSON_AddStringToObject(o, "build", in->build);
    }
    if (in->trial) {
        cJSON_AddTrueToObject(o, "trial");
    }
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
    if (in->net_err) {
        cJSON_AddStringToObject(o, "net_err", in->net_err);
    }
    cJSON_AddStringToObject(o, "frame", in->cfg.frame == PDMX_FRAME_FULL ? "full" : "short");
    cJSON_AddNumberToObject(o, "interval", in->cfg.interval_ms);
    cJSON *wl = cJSON_AddArrayToObject(o, "white");
    for (int s = 0; wl && s < PDMX_SPOTS; s++) {
        cJSON_AddItemToArray(wl, byte_array(in->cfg.white[s], 3));
    }
    cJSON_AddItemToObject(o, "white_level", byte_array(in->cfg.white_level, PDMX_SPOTS));
    if (in->pos_ms) {
        cJSON_AddItemToObject(o, "pos", u32_array(in->pos_ms, PDMX_SPOTS));
    }
    if (in->heap_free) {
        cJSON_AddNumberToObject(o, "heap", in->heap_free);
        cJSON_AddNumberToObject(o, "heap_min", in->heap_min);
    }
    return print_and_free(root);
}

char *pdmx_json_error(const char *code, const char *msg)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        return NULL;
    }
    cJSON_AddStringToObject(root, "type", "error");
    cJSON_AddStringToObject(root, "code", code);
    cJSON_AddStringToObject(root, "msg", msg);
    return print_and_free(root);
}

/* ---------- requests and firmware updates ---------- */

bool pdmx_host_name_ok(const char *host, const char *name)
{
    static const char *const suffix[] = {"local", "lan", "home", "home.arpa", "localdomain", "internal",
                                         "fritz.box", "speedport.ip"};   /* never public endings like .box */
    char h[80];
    if (!host || strlen(host) >= sizeof(h)) {
        return false;
    }
    strcpy(h, host);
    char *colon = strchr(h, ':');
    if (colon) {
        *colon = '\0';                        /* drop the port */
    }
    size_t n = strlen(h);
    if (n && h[n - 1] == '.') {
        h[--n] = '\0';                        /* "pocket-dmx.local." is the same name */
    }
    size_t k = strlen(name);
    if (strncasecmp(h, name, k) != 0) {
        return false;
    }
    if (h[k] == '\0') {
        return true;
    }
    if (h[k] != '.') {
        return false;
    }
    for (size_t i = 0; i < sizeof(suffix) / sizeof(suffix[0]); i++) {
        if (strcasecmp(h + k + 1, suffix[i]) == 0) {
            return true;
        }
    }
    return false;
}

pdmx_img_t pdmx_image_check(const uint8_t *b, size_t len, const char *project)
{
    if (len < PDMX_IMG_HEAD_LEN) {
        return PDMX_IMG_MORE;
    }
    uint16_t chip = (uint16_t)(b[12] | b[13] << 8);
    uint32_t magic = (uint32_t)b[32] | (uint32_t)b[33] << 8 | (uint32_t)b[34] << 16 | (uint32_t)b[35] << 24;
    if (b[0] != 0xE9 || b[1] == 0 || chip != 0x0009 /* ESP32-S3 */ || magic != 0xABCD5432) {
        return PDMX_IMG_BAD;
    }
    const char *name = (const char *)b + 80;   /* esp_app_desc_t.project_name, 32 bytes */
    if (!memchr(name, '\0', 32) || strcmp(name, project) != 0) {
        return PDMX_IMG_BAD;
    }
    return PDMX_IMG_OK;
}
