/* PC tests for pdmx_core: channel values, frame timing, messages, scenes, storage. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "pdmx_core.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static pdmx_light_t sample_light(void)
{
    pdmx_light_t l;
    pdmx_light_init(&l);
    l.master = 230;
    const uint8_t spots[4][4] = {{255, 96, 0, 0}, {255, 0, 60, 40}, {0, 90, 255, 0}, {255, 140, 40, 120}};
    for (int i = 0; i < 4; i++) {
        pdmx_seq_single(&l.spot[i], spots[i]);
    }
    const uint8_t dims[4] = {255, 255, 200, 255};
    memcpy(l.dims, dims, sizeof(dims));
    l.strobe = 7;
    return l;
}

static const char *parse(const char *json, pdmx_msg_t *m)
{
    return pdmx_msg_parse(json, strlen(json), m);
}

/* ---------- channel values ---------- */

static void test_channels_layout(void)
{
    pdmx_light_t l = sample_light();
    uint8_t ch[18];
    pdmx_compute_channels(&l, NULL, NULL, ch);
    const uint8_t expect[18] = {230, 255, 96, 0, 0, 255, 0, 60, 40, 0, 71, 200, 0, 255, 140, 40, 120, 7};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, ch, 18);
}

static void test_channels_blackout_keeps_state(void)
{
    pdmx_light_t l = sample_light();
    l.blackout = true;
    uint8_t ch[18], zero[18] = {0};
    pdmx_compute_channels(&l, NULL, NULL, ch);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(zero, ch, 18);
    TEST_ASSERT_EQUAL_UINT8(230, l.master);
    l.blackout = false;
    pdmx_compute_channels(&l, NULL, NULL, ch);
    TEST_ASSERT_EQUAL_UINT8(230, ch[0]);
}

static void test_dim_rounding_matches_page(void)
{
    /* the page computes Math.round(v * d / 255) */
    pdmx_light_t l;
    pdmx_light_init(&l);
    uint8_t ch[18];
    for (int v = 0; v < 256; v++) {
        for (int d = 0; d < 256; d++) {
            l.spot[0].c[0][0] = (uint8_t)v;
            l.dims[0] = (uint8_t)d;
            pdmx_compute_channels(&l, NULL, NULL, ch);
            int expect = (int)floor((double)v * d / 255.0 + 0.5);
            if (ch[1] != expect) {
                TEST_FAIL_MESSAGE("rounding differs from the page");
            }
        }
    }
}

static void test_universe_addresses(void)
{
    pdmx_light_t l = sample_light();
    uint8_t u[512];

    pdmx_render_universe(&l, NULL, 1, NULL, u);
    TEST_ASSERT_EQUAL_UINT8(230, u[0]);
    TEST_ASSERT_EQUAL_UINT8(7, u[17]);
    TEST_ASSERT_EQUAL_UINT8(0, u[18]);

    pdmx_render_universe(&l, NULL, 100, NULL, u);
    TEST_ASSERT_EQUAL_UINT8(0, u[98]);
    TEST_ASSERT_EQUAL_UINT8(230, u[99]);
    TEST_ASSERT_EQUAL_UINT8(7, u[116]);
    TEST_ASSERT_EQUAL_UINT8(0, u[117]);

    pdmx_render_universe(&l, NULL, 495, NULL, u);
    TEST_ASSERT_EQUAL_UINT8(230, u[494]);
    TEST_ASSERT_EQUAL_UINT8(7, u[511]);

    pdmx_render_universe(&l, NULL, 496, NULL, u);          /* out of range: nothing, no overflow */
    for (int i = 0; i < 512; i++) {
        TEST_ASSERT_EQUAL_UINT8(0, u[i]);
    }
}

/* ---------- frame timing ---------- */

static void test_frame_slots_and_interval(void)
{
    pdmx_dmx_cfg_t c;
    pdmx_dmx_cfg_init(&c);
    TEST_ASSERT_EQUAL_UINT16(18, pdmx_frame_slots(&c));
    TEST_ASSERT_EQUAL_UINT32(176 + 16 + 19 * 44, pdmx_frame_duration_us(18));
    TEST_ASSERT_EQUAL_UINT16(3, pdmx_interval_min_ms(&c));
    TEST_ASSERT_EQUAL_UINT16(10, c.interval_ms);

    c.addr = 495;
    TEST_ASSERT_EQUAL_UINT16(512, pdmx_frame_slots(&c));
    c.addr = 1;
    c.frame = PDMX_FRAME_FULL;
    TEST_ASSERT_EQUAL_UINT16(512, pdmx_frame_slots(&c));
    TEST_ASSERT_EQUAL_UINT16(24, pdmx_interval_min_ms(&c));   /* 22.76 ms -> 23 + 1 */

    c.interval_ms = 10;
    pdmx_dmx_cfg_normalize(&c);
    TEST_ASSERT_EQUAL_UINT16(24, c.interval_ms);
    c.interval_ms = 5000;
    pdmx_dmx_cfg_normalize(&c);
    TEST_ASSERT_EQUAL_UINT16(1000, c.interval_ms);

    c.addr = 0;
    c.frame = (pdmx_frame_mode_t)7;
    pdmx_dmx_cfg_normalize(&c);
    TEST_ASSERT_EQUAL_UINT16(1, c.addr);
    TEST_ASSERT_EQUAL(PDMX_FRAME_SHORT, c.frame);
}

/* ---------- messages ---------- */

static void test_parse_set_fields(void)
{
    pdmx_msg_t m;
    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"master\":200}", &m));
    TEST_ASSERT_EQUAL(PDMX_MSG_SET, m.type);
    TEST_ASSERT_TRUE(m.set.has_master);
    TEST_ASSERT_EQUAL_UINT8(200, m.set.master);
    TEST_ASSERT_FALSE(m.set.has_rgbw);

    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"blackout\":true}", &m));
    TEST_ASSERT_TRUE(m.set.has_blackout && m.set.blackout);

    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"spot\":2,\"rgbw\":[255,0,12.6,-4]}", &m));
    TEST_ASSERT_EQUAL_INT(2, m.set.spot);
    const uint8_t rgbw[4] = {255, 0, 13, 0};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(rgbw, m.set.rgbw, 4);

    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"spot\":\"all\",\"dim\":999}", &m));
    TEST_ASSERT_EQUAL_INT(PDMX_SPOT_ALL, m.set.spot);
    TEST_ASSERT_EQUAL_UINT8(255, m.set.dim);
}

static void test_parse_rejects(void)
{
    pdmx_msg_t m;
    const char *bad[] = {
        "", "nope", "[1,2]", "{}", "{\"type\":5}", "{\"type\":\"dance\"}",
        "{\"type\":\"set\"}",
        "{\"type\":\"set\",\"master\":\"200\"}",
        "{\"type\":\"set\",\"blackout\":1}",
        "{\"type\":\"set\",\"rgbw\":[1,2,3,4]}",                  /* spot missing */
        "{\"type\":\"set\",\"spot\":4,\"dim\":1}",
        "{\"type\":\"set\",\"spot\":-1,\"dim\":1}",
        "{\"type\":\"set\",\"spot\":1.5,\"dim\":1}",
        "{\"type\":\"set\",\"spot\":\"ALL\",\"dim\":1}",
        "{\"type\":\"set\",\"spot\":0,\"rgbw\":[1,2,3]}",
        "{\"type\":\"set\",\"spot\":0,\"rgbw\":[1,2,3,\"4\"]}",
        "{\"type\":\"set\",\"spot\":0,\"rgbw\":{\"r\":1}}",
        "{\"type\":\"scene\",\"op\":\"rename\",\"name\":\"x\"}",
        "{\"type\":\"scene\",\"op\":\"save\"}",
        "{\"type\":\"scene\",\"op\":\"save\",\"name\":\"\"}",
        "{\"type\":\"config\"}",
        "{\"type\":\"config\",\"frame\":\"long\"}",
        "{\"type\":\"config\",\"addr\":\"1\"}",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        const char *err = parse(bad[i], &m);
        if (err == NULL) {
            TEST_FAIL_MESSAGE(bad[i]);
        }
    }
}

static void test_parse_scene_and_config(void)
{
    pdmx_msg_t m;
    TEST_ASSERT_NULL(parse("{\"type\":\"scene\",\"op\":\"delete\",\"name\":\"Gr\\u00fcn\"}", &m));
    TEST_ASSERT_EQUAL(PDMX_SCENE_DELETE, m.scene.op);
    TEST_ASSERT_EQUAL_STRING("Grün", m.scene.name);

    TEST_ASSERT_NULL(parse("{\"type\":\"config\",\"addr\":600,\"frame\":\"full\",\"interval\":10}", &m));
    TEST_ASSERT_TRUE(m.config.has_addr && m.config.has_frame && m.config.has_interval);
    TEST_ASSERT_EQUAL_UINT16(495, m.config.addr);

    pdmx_dmx_cfg_t c;
    pdmx_dmx_cfg_init(&c);
    TEST_ASSERT_TRUE(pdmx_dmx_cfg_apply(&c, &m));
    TEST_ASSERT_EQUAL_UINT16(495, c.addr);
    TEST_ASSERT_EQUAL(PDMX_FRAME_FULL, c.frame);
    TEST_ASSERT_EQUAL_UINT16(24, c.interval_ms);              /* clamped to frame length */

    TEST_ASSERT_NULL(parse("{\"type\":\"config\",\"frame\":\"full\"}", &m));
    TEST_ASSERT_FALSE(pdmx_dmx_cfg_apply(&c, &m));            /* unchanged */

    /* white calibration: default 255,255,255; without "spot" for all spots, at full scale */
    TEST_ASSERT_EQUAL_UINT8(255, c.white[1][1]);
    TEST_ASSERT_NULL(parse("{\"type\":\"config\",\"white\":[150,172.4,300]}", &m));
    TEST_ASSERT_TRUE(m.config.has_white && !m.config.has_addr);
    TEST_ASSERT_TRUE(pdmx_dmx_cfg_apply(&c, &m));
    const uint8_t want[3] = {150, 172, 255};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, c.white[0], 3);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, c.white[3], 3);
    TEST_ASSERT_FALSE(pdmx_dmx_cfg_apply(&c, &m));            /* the same values again: unchanged */
    TEST_ASSERT_EQUAL_UINT16(495, c.addr);                    /* other settings untouched */
    TEST_ASSERT_NOT_NULL(parse("{\"type\":\"config\",\"white\":[1,2]}", &m));
    TEST_ASSERT_NOT_NULL(parse("{\"type\":\"config\",\"white\":[1,2,\"x\"]}", &m));
    TEST_ASSERT_NOT_NULL(parse("{\"type\":\"config\",\"white\":7}", &m));
}

static void test_scene_names(void)
{
    TEST_ASSERT_TRUE(pdmx_scene_name_valid("Party"));
    TEST_ASSERT_TRUE(pdmx_scene_name_valid("Grün & Blau"));
    TEST_ASSERT_TRUE(pdmx_scene_name_valid("123456789012345678901234"));          /* 24 chars */
    TEST_ASSERT_FALSE(pdmx_scene_name_valid("1234567890123456789012345"));        /* 25 chars */
    TEST_ASSERT_TRUE(pdmx_scene_name_valid("ääääääääääääääääääääääää"));          /* 24 chars, 48 bytes */
    TEST_ASSERT_TRUE(pdmx_scene_name_valid("😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀")); /* 96 bytes */
    TEST_ASSERT_FALSE(pdmx_scene_name_valid(""));
    TEST_ASSERT_FALSE(pdmx_scene_name_valid("   "));
    TEST_ASSERT_FALSE(pdmx_scene_name_valid("a\tb"));
    TEST_ASSERT_FALSE(pdmx_scene_name_valid("a\x7f"));
    TEST_ASSERT_FALSE(pdmx_scene_name_valid("\xc3"));               /* truncated sequence */
    TEST_ASSERT_FALSE(pdmx_scene_name_valid("\xc3\x28"));           /* bad continuation */
    TEST_ASSERT_FALSE(pdmx_scene_name_valid("\xc0\xaf"));           /* overlong '/' */
    TEST_ASSERT_FALSE(pdmx_scene_name_valid("\xed\xa0\x80"));       /* surrogate */
    TEST_ASSERT_FALSE(pdmx_scene_name_valid("\xf4\x90\x80\x80"));   /* above U+10FFFF */
    TEST_ASSERT_FALSE(pdmx_scene_name_valid("\xff"));
}

static void test_apply_set(void)
{
    pdmx_light_t l = sample_light();
    pdmx_msg_t m;

    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"spot\":\"all\",\"dim\":100}", &m));
    TEST_ASSERT_TRUE(pdmx_light_apply(&l, &m));
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_UINT8(100, l.dims[i]);
    }
    TEST_ASSERT_EQUAL_UINT8(255, l.spot[0].c[0][0]);        /* colours untouched */
    TEST_ASSERT_FALSE(pdmx_light_apply(&l, &m));             /* same again: no change */

    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"spot\":3,\"rgbw\":[1,2,3,4]}", &m));
    TEST_ASSERT_TRUE(pdmx_light_apply(&l, &m));
    const uint8_t c3[4] = {1, 2, 3, 4};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(c3, l.spot[3].c[0], 4);
    TEST_ASSERT_EQUAL_UINT8(255, l.spot[2].c[0][2]);

    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"blackout\":true,\"strobe\":0}", &m));
    TEST_ASSERT_TRUE(pdmx_light_apply(&l, &m));
    TEST_ASSERT_TRUE(l.blackout);
    TEST_ASSERT_EQUAL_UINT8(0, l.strobe);
}

/* ---------- scenes ---------- */

static void test_scenes_save_load_delete(void)
{
    pdmx_scenes_t sc;
    memset(&sc, 0, sizeof(sc));
    pdmx_light_t l = sample_light();

    TEST_ASSERT_EQUAL_INT(0, pdmx_scene_save(&sc, "A", &l));
    l.master = 10;
    TEST_ASSERT_EQUAL_INT(1, pdmx_scene_save(&sc, "B", &l));
    l.master = 20;
    TEST_ASSERT_EQUAL_INT(0, pdmx_scene_save(&sc, "A", &l));    /* overwrite keeps slot */
    TEST_ASSERT_EQUAL_UINT8(20, sc.slot[0].master);

    pdmx_light_t x;
    pdmx_light_init(&x);
    x.blackout = true;
    x.strobe = 99;
    TEST_ASSERT_TRUE(pdmx_scene_load(&sc, "A", &x));
    TEST_ASSERT_EQUAL_UINT8(20, x.master);
    TEST_ASSERT_FALSE(x.blackout);
    TEST_ASSERT_EQUAL_UINT8(99, x.strobe);                       /* strobe untouched */
    TEST_ASSERT_EQUAL_MEMORY(l.spot, x.spot, sizeof(l.spot));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(l.dims, x.dims, 4);
    TEST_ASSERT_FALSE(pdmx_scene_load(&sc, "missing", &x));

    TEST_ASSERT_EQUAL_INT(0, pdmx_scene_delete(&sc, "A"));
    TEST_ASSERT_EQUAL_INT(-1, pdmx_scene_delete(&sc, "A"));
    TEST_ASSERT_EQUAL_INT(0, pdmx_scene_save(&sc, "C", &l));    /* free slot reused */

    /* listing follows creation order: B before C although C sits in slot 0 */
    char *js = pdmx_json_scenes(&sc);
    cJSON *root = cJSON_Parse(js);
    cJSON *list = cJSON_GetObjectItem(root, "scenes");
    TEST_ASSERT_EQUAL_INT(2, cJSON_GetArraySize(list));
    TEST_ASSERT_EQUAL_STRING("B", cJSON_GetObjectItem(cJSON_GetArrayItem(list, 0), "name")->valuestring);
    TEST_ASSERT_EQUAL_STRING("C", cJSON_GetObjectItem(cJSON_GetArrayItem(list, 1), "name")->valuestring);
    cJSON_Delete(root);
    free(js);
}

static void test_scenes_limit(void)
{
    pdmx_scenes_t sc;
    memset(&sc, 0, sizeof(sc));
    pdmx_light_t l = sample_light();
    char name[8];
    for (int i = 0; i < PDMX_MAX_SCENES; i++) {
        snprintf(name, sizeof(name), "S%d", i);
        TEST_ASSERT_EQUAL_INT(i, pdmx_scene_save(&sc, name, &l));
    }
    TEST_ASSERT_EQUAL_INT(-1, pdmx_scene_save(&sc, "one more", &l));
    TEST_ASSERT_EQUAL_INT(5, pdmx_scene_save(&sc, "S5", &l));    /* overwriting still works */
}

static void list_names(const pdmx_scenes_t *sc, char *out)
{
    int order[PDMX_MAX_SCENES];
    int n = pdmx_scene_order(sc, order);
    out[0] = 0;
    for (int k = 0; k < n; k++) {
        strcat(out, sc->slot[order[k]].name);
    }
}

static void test_scene_move(void)
{
    pdmx_scenes_t sc;
    memset(&sc, 0, sizeof(sc));
    pdmx_light_t l = sample_light();
    char buf[64];
    pdmx_scene_save(&sc, "A", &l);
    pdmx_scene_save(&sc, "B", &l);
    pdmx_scene_save(&sc, "C", &l);
    pdmx_scene_save(&sc, "D", &l);
    pdmx_scene_delete(&sc, "A");                 /* gap: seq 1..3 in slots 1..3 */
    pdmx_scene_save(&sc, "E", &l);               /* slot 0, seq 4 */
    list_names(&sc, buf);
    TEST_ASSERT_EQUAL_STRING("BCDE", buf);

    /* first move renumbers everything to 0..n-1 */
    int32_t ch = pdmx_scene_move(&sc, "E", 0);
    list_names(&sc, buf);
    TEST_ASSERT_EQUAL_STRING("EBCD", buf);
    TEST_ASSERT_EQUAL_HEX32(1u << 0, ch);           /* only E (slot 0) got a new seq */

    /* afterwards one step forward or back changes exactly two slots */
    ch = pdmx_scene_move(&sc, "C", 1);
    list_names(&sc, buf);
    TEST_ASSERT_EQUAL_STRING("ECBD", buf);
    TEST_ASSERT_EQUAL_HEX32((1u << 1) | (1u << 2), ch);  /* B in slot 1, C in slot 2 */
    ch = pdmx_scene_move(&sc, "C", 2);
    list_names(&sc, buf);
    TEST_ASSERT_EQUAL_STRING("EBCD", buf);
    TEST_ASSERT_EQUAL_HEX32((1u << 1) | (1u << 2), ch);

    /* clamped targets, same place, unknown name */
    pdmx_scene_move(&sc, "E", 99);
    list_names(&sc, buf);
    TEST_ASSERT_EQUAL_STRING("BCDE", buf);
    pdmx_scene_move(&sc, "D", -5);
    list_names(&sc, buf);
    TEST_ASSERT_EQUAL_STRING("DBCE", buf);
    TEST_ASSERT_EQUAL_HEX32(0, pdmx_scene_move(&sc, "D", 0));
    TEST_ASSERT_EQUAL_INT32(-1, pdmx_scene_move(&sc, "X", 0));

    /* equal seq (e.g. after a power cut while writing): ties go by slot index, move repairs them */
    sc.slot[1].seq = sc.slot[3].seq = 7;          /* B (slot 1) and D (slot 3) */
    list_names(&sc, buf);
    TEST_ASSERT_EQUAL_STRING("CEBD", buf);       /* C=2, E=3, then B,D at 7 by slot */
    pdmx_scene_move(&sc, "D", 2);
    list_names(&sc, buf);
    TEST_ASSERT_EQUAL_STRING("CEDB", buf);
    for (int i = 0; i < PDMX_MAX_SCENES; i++) {
        for (int k = i + 1; k < PDMX_MAX_SCENES; k++) {
            if (sc.slot[i].used && sc.slot[k].used) {
                TEST_ASSERT_NOT_EQUAL(sc.slot[i].seq, sc.slot[k].seq);
            }
        }
    }

    /* the JSON list uses the same order, and the order survives a pack/unpack round trip */
    char *js = pdmx_json_scenes(&sc);
    cJSON *root = cJSON_Parse(js);
    cJSON *list = cJSON_GetObjectItem(root, "scenes");
    TEST_ASSERT_EQUAL_STRING("D", cJSON_GetObjectItem(cJSON_GetArrayItem(list, 2), "name")->valuestring);
    cJSON_Delete(root);
    free(js);
    pdmx_scenes_t copy;
    memset(&copy, 0, sizeof(copy));
    for (int i = 0; i < PDMX_MAX_SCENES; i++) {
        if (sc.slot[i].used) {
            uint8_t blob[PDMX_SCENE_BLOB_MAX];
            size_t n = pdmx_scene_pack(&sc.slot[i], blob, sizeof(blob));
            TEST_ASSERT_TRUE(pdmx_scene_unpack(blob, n, &copy.slot[i]));
        }
    }
    char buf2[64];
    list_names(&copy, buf2);
    TEST_ASSERT_EQUAL_STRING(buf, buf2);
}

static void test_parse_scene_move_and_values(void)
{
    pdmx_msg_t m;
    TEST_ASSERT_NULL(parse("{\"type\":\"scene\",\"op\":\"move\",\"name\":\"A\",\"to\":3}", &m));
    TEST_ASSERT_EQUAL(PDMX_SCENE_MOVE, m.scene.op);
    TEST_ASSERT_TRUE(m.scene.has_to);
    TEST_ASSERT_EQUAL_INT(3, m.scene.to);
    TEST_ASSERT_FALSE(m.scene.has_values);
    TEST_ASSERT_NULL(parse("{\"type\":\"scene\",\"op\":\"move\",\"name\":\"A\",\"to\":40}", &m));
    TEST_ASSERT_EQUAL_INT(15, m.scene.to);                    /* clamped */

    TEST_ASSERT_NULL(parse("{\"type\":\"scene\",\"op\":\"move\",\"name\":\"A\",\"to\":-3}", &m));
    TEST_ASSERT_EQUAL_INT(0, m.scene.to);                     /* clamped */
    TEST_ASSERT_NULL(parse("{\"type\":\"scene\",\"op\":\"move\",\"name\":\"A\",\"to\":2.6}", &m));
    TEST_ASSERT_EQUAL_INT(3, m.scene.to);                     /* rounded */

    TEST_ASSERT_NULL(parse("{\"type\":\"scene\",\"op\":\"save\",\"name\":\"A\"}", &m));
    TEST_ASSERT_FALSE(m.scene.has_values || m.scene.has_to);

    TEST_ASSERT_NULL(parse("{\"type\":\"scene\",\"op\":\"save\",\"name\":\"A\",\"to\":1,\"master\":200,"
                           "\"spots\":[[1,2,3,4],[5,6,7,8],[9,10,11,12],[13,14,15,16]],\"dims\":[255,128,0,1]}", &m));
    TEST_ASSERT_TRUE(m.scene.has_values && m.scene.has_to);
    TEST_ASSERT_EQUAL_UINT8(200, m.scene.master);
    TEST_ASSERT_EQUAL_UINT8(12, m.scene.spot[2].c[0][3]);
    TEST_ASSERT_EQUAL_UINT8(1, m.scene.spot[2].n);
    TEST_ASSERT_EQUAL_UINT8(128, m.scene.dims[1]);

    const char *bad[] = {
        "{\"type\":\"scene\",\"op\":\"move\",\"name\":\"A\"}",                     /* move needs to */
        "{\"type\":\"scene\",\"op\":\"move\",\"name\":\"A\",\"to\":\"x\"}",
        "{\"type\":\"scene\",\"op\":\"load\",\"name\":\"A\",\"to\":1}",
        "{\"type\":\"scene\",\"op\":\"delete\",\"name\":\"A\",\"to\":1}",
        "{\"type\":\"scene\",\"op\":\"save\",\"name\":\"A\",\"master\":1}",       /* incomplete values */
        "{\"type\":\"scene\",\"op\":\"save\",\"name\":\"A\",\"master\":1,\"spots\":[[1,2,3,4]],\"dims\":[1,2,3,4]}",
        "{\"type\":\"scene\",\"op\":\"save\",\"name\":\"A\",\"master\":1,"
        "\"spots\":[[1,2,3],[5,6,7,8],[9,10,11,12],[13,14,15,16]],\"dims\":[1,2,3,4]}",
        "{\"type\":\"scene\",\"op\":\"delete\",\"name\":\"A\",\"master\":1,"
        "\"spots\":[[1,2,3,4],[5,6,7,8],[9,10,11,12],[13,14,15,16]],\"dims\":[1,2,3,4]}",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        TEST_ASSERT_NOT_NULL_MESSAGE(parse(bad[i], &m), bad[i]);
    }
}

static void test_scene_rename(void)
{
    pdmx_scenes_t sc;
    memset(&sc, 0, sizeof(sc));
    pdmx_light_t l = sample_light();
    pdmx_scene_save(&sc, "A", &l);
    pdmx_scene_save(&sc, "B", &l);
    sc.slot[0].master = 7;
    TEST_ASSERT_EQUAL_INT(0, pdmx_scene_rename(&sc, "A", "Abend"));
    TEST_ASSERT_EQUAL_INT(-1, pdmx_scene_find(&sc, "A"));
    TEST_ASSERT_EQUAL_INT(0, pdmx_scene_find(&sc, "Abend"));
    TEST_ASSERT_EQUAL_UINT8(7, sc.slot[0].master);              /* content and position stay */
    TEST_ASSERT_EQUAL_INT(-2, pdmx_scene_rename(&sc, "Abend", "B"));
    TEST_ASSERT_EQUAL_INT(-1, pdmx_scene_rename(&sc, "X", "Y"));
    TEST_ASSERT_EQUAL_INT(1, pdmx_scene_rename(&sc, "B", "B"));   /* same name: fine */
    /* a shorter name leaves no rest of the old one behind (pack writes the stored bytes) */
    pdmx_scene_rename(&sc, "Abend", "Ab");
    uint8_t buf[PDMX_SCENE_BLOB_MAX];
    pdmx_scene_t r;
    TEST_ASSERT_TRUE(pdmx_scene_unpack(buf, pdmx_scene_pack(&sc.slot[0], buf, sizeof(buf)), &r));
    TEST_ASSERT_EQUAL_STRING("Ab", r.name);

    pdmx_msg_t m;
    TEST_ASSERT_NULL(parse("{\"type\":\"scene\",\"op\":\"rename\",\"name\":\"A\",\"new\":\"Gr\u00fcn\"}", &m));
    TEST_ASSERT_EQUAL(PDMX_SCENE_RENAME, m.scene.op);
    TEST_ASSERT_EQUAL_STRING("Grün", m.scene.new_name);
    TEST_ASSERT_NOT_NULL(parse("{\"type\":\"scene\",\"op\":\"rename\",\"name\":\"A\"}", &m));
    TEST_ASSERT_NOT_NULL(parse("{\"type\":\"scene\",\"op\":\"rename\",\"name\":\"A\",\"new\":\"  \"}", &m));
    TEST_ASSERT_NOT_NULL(parse("{\"type\":\"scene\",\"op\":\"load\",\"name\":\"A\",\"new\":\"B\"}", &m));
}

static void test_scene_move_edges(void)
{
    pdmx_scenes_t sc;
    memset(&sc, 0, sizeof(sc));
    pdmx_light_t l = sample_light();
    char name[8], buf[64];

    /* a single scene: every move is a no-op */
    pdmx_scene_save(&sc, "A", &l);
    TEST_ASSERT_EQUAL_HEX32(0, pdmx_scene_move(&sc, "A", 5));
    pdmx_scene_delete(&sc, "A");

    /* all 16 slots used: the highest bit of the mask is still a slot, not an error */
    for (int i = 0; i < PDMX_MAX_SCENES; i++) {
        snprintf(name, sizeof(name), "%c", 'a' + i);
        TEST_ASSERT_EQUAL_INT(i, pdmx_scene_save(&sc, name, &l));
    }
    int32_t ch = pdmx_scene_move(&sc, "p", 0);            /* last (slot 15) to the front */
    TEST_ASSERT_TRUE(ch > 0);
    TEST_ASSERT_EQUAL_HEX32(0xFFFF, ch);
    list_names(&sc, buf);
    TEST_ASSERT_EQUAL_STRING("pabcdefghijklmno", buf);
    ch = pdmx_scene_move(&sc, "p", 15);
    TEST_ASSERT_EQUAL_HEX32(0xFFFF, ch);
    list_names(&sc, buf);
    TEST_ASSERT_EQUAL_STRING("abcdefghijklmnop", buf);
}

/* A message of nested brackets must be refused by the parser's depth limit instead of
 * recursing through all of them (the web server task has a small stack). */
static void test_parse_deep_nesting(void)
{
    char deep[600];
    memset(deep, '[', sizeof(deep) - 1);
    deep[sizeof(deep) - 1] = 0;
    pdmx_msg_t m;
    TEST_ASSERT_NOT_NULL(parse(deep, &m));
    TEST_ASSERT_NULL(cJSON_Parse("[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]"));   /* 17 levels: over the limit */
    cJSON *ok = cJSON_Parse("[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]");            /* 16 levels */
    TEST_ASSERT_NOT_NULL(ok);
    cJSON_Delete(ok);
}

/* ---------- colour sequences ---------- */

static pdmx_seq_t two_colours(uint8_t fade)
{
    const uint8_t a[4] = {0, 0, 0, 0}, b[4] = {200, 100, 0, 20};
    pdmx_seq_t q;
    pdmx_seq_single(&q, a);
    q.n = 2;
    memcpy(q.c[1], b, 4);
    q.t_ms = 1000;
    q.fade = fade;
    return q;
}

static uint8_t red_at(const pdmx_seq_t *q, int64_t ms)
{
    uint8_t c[4];
    pdmx_seq_colour(q, ms * 1000, c);
    return c[0];
}

/* The owner's definition: fade = share of the time per colour spent blending in from the colour
 * before; 0 % = hard change, 100 % = blending all the time, 50 % = half blending, half holding. */
static void test_seq_fade_maths(void)
{
    pdmx_seq_t q = two_colours(0);
    TEST_ASSERT_EQUAL_UINT8(0, red_at(&q, 0));
    TEST_ASSERT_EQUAL_UINT8(0, red_at(&q, 999));
    TEST_ASSERT_EQUAL_UINT8(200, red_at(&q, 1000));          /* hard change */
    TEST_ASSERT_EQUAL_UINT8(0, red_at(&q, 2000));            /* and round again */

    q = two_colours(50);
    TEST_ASSERT_EQUAL_UINT8(0, red_at(&q, 1000));
    TEST_ASSERT_EQUAL_UINT8(100, red_at(&q, 1250));          /* half way after a quarter */
    TEST_ASSERT_EQUAL_UINT8(200, red_at(&q, 1500));          /* pure from half on */
    TEST_ASSERT_EQUAL_UINT8(200, red_at(&q, 1999));
    TEST_ASSERT_EQUAL_UINT8(200, red_at(&q, 2000));          /* fading back starts */
    TEST_ASSERT_EQUAL_UINT8(100, red_at(&q, 2250));

    q = two_colours(100);
    TEST_ASSERT_EQUAL_UINT8(0, red_at(&q, 1000));
    TEST_ASSERT_EQUAL_UINT8(100, red_at(&q, 1500));
    TEST_ASSERT_EQUAL_UINT8(199, red_at(&q, 1995));          /* never holds */

    /* all four channels, the longest time, a negative position */
    q = two_colours(50);
    q.t_ms = PDMX_SEQ_T_MAX_MS;
    uint8_t c[4];
    pdmx_seq_colour(&q, (int64_t)PDMX_SEQ_T_MAX_MS * 1000 + 15000000, c);   /* a quarter in */
    const uint8_t half[4] = {100, 50, 0, 10};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(half, c, 4);
    pdmx_seq_colour(&q, -5, c);                               /* treated as the start: */
    TEST_ASSERT_EQUAL_UINT8(200, c[0]);                       /* colour 1 fades in from the last one */

    /* one colour: always that colour */
    q.n = 1;
    pdmx_seq_colour(&q, 123456789, c);
    TEST_ASSERT_EQUAL_UINT8(0, c[0]);
}

static void test_seq_output(void)
{
    pdmx_light_t l = sample_light();
    l.spot[0] = two_colours(0);
    l.master = 255;
    int64_t pos[4] = {1500000, 0, 0, 0};
    uint8_t ch[18];
    pdmx_compute_channels(&l, pos, NULL, ch);
    TEST_ASSERT_EQUAL_UINT8(200, ch[1]);                       /* running: second colour */
    pdmx_compute_channels(&l, NULL, NULL, ch);
    TEST_ASSERT_EQUAL_UINT8(0, ch[1]);                         /* no clock: the selected colour */
    l.play = false;
    pdmx_compute_channels(&l, pos, NULL, ch);
    TEST_ASSERT_EQUAL_UINT8(0, ch[1]);                         /* stopped: the selected colour */
    l.cur[0] = 1;
    pdmx_compute_channels(&l, pos, NULL, ch);
    TEST_ASSERT_EQUAL_UINT8(200, ch[1]);
    l.play = true;
    l.dims[0] = 128;
    l.master = 77;                                             /* overall level changes while running */
    pdmx_compute_channels(&l, pos, NULL, ch);
    TEST_ASSERT_EQUAL_UINT8(77, ch[0]);
    TEST_ASSERT_EQUAL_UINT8(100, ch[1]);                       /* running colour, spot brightness applied */
    TEST_ASSERT_EQUAL_UINT8(60, ch[7]);                        /* spot 2 (one colour) unchanged */
}

static void test_parse_seq(void)
{
    pdmx_msg_t m;
    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"spot\":2,\"seq\":{\"c\":[\"ff000000\",\"00FF00aa\"],\"t\":400,\"f\":0},\"cur\":1}", &m));
    TEST_ASSERT_TRUE(m.set.has_seq && m.set.has_cur && !m.set.has_rgbw);
    TEST_ASSERT_EQUAL_INT(2, m.set.spot);
    TEST_ASSERT_EQUAL_UINT8(2, m.set.seq.n);
    TEST_ASSERT_EQUAL_UINT8(0xaa, m.set.seq.c[1][3]);
    TEST_ASSERT_EQUAL_UINT16(400, m.set.seq.t_ms);
    TEST_ASSERT_EQUAL_UINT8(1, m.set.cur);

    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"play\":false}", &m));
    TEST_ASSERT_TRUE(m.set.has_play && !m.set.play);
    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"spot\":0,\"seq\":{\"c\":[\"00000000\"],\"t\":5,\"f\":300}}", &m));
    TEST_ASSERT_EQUAL_UINT16(PDMX_SEQ_T_MIN_MS, m.set.seq.t_ms);   /* clamped */
    TEST_ASSERT_EQUAL_UINT8(100, m.set.seq.fade);

    const char *bad[] = {
        "{\"type\":\"set\",\"spot\":0,\"seq\":{\"c\":[],\"t\":400,\"f\":0}}",            /* no colour */
        "{\"type\":\"set\",\"spot\":0,\"seq\":{\"c\":[\"00\",\"11\"],\"t\":400,\"f\":0}}",
        "{\"type\":\"set\",\"spot\":0,\"seq\":{\"c\":[\"0000000g\"],\"t\":400,\"f\":0}}",
        "{\"type\":\"set\",\"spot\":0,\"seq\":{\"c\":[\"00000000\"],\"f\":0}}",           /* no time */
        "{\"type\":\"set\",\"spot\":0,\"seq\":{\"c\":[\"00000000\",\"00000000\",\"00000000\",\"00000000\","
        "\"00000000\",\"00000000\",\"00000000\",\"00000000\",\"00000000\"],\"t\":400,\"f\":0}}",   /* 9 colours */
        "{\"type\":\"set\",\"spot\":0,\"rgbw\":[1,2,3,4],\"seq\":{\"c\":[\"00000000\"],\"t\":400,\"f\":0}}",
        "{\"type\":\"set\",\"seq\":{\"c\":[\"00000000\"],\"t\":400,\"f\":0}}",           /* no spot */
        "{\"type\":\"set\",\"spot\":0,\"cur\":\"x\"}",
        "{\"type\":\"set\",\"play\":1}",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        TEST_ASSERT_NOT_NULL_MESSAGE(parse(bad[i], &m), bad[i]);
    }

    /* undo of a scene with sequences */
    TEST_ASSERT_NULL(parse("{\"type\":\"scene\",\"op\":\"save\",\"name\":\"A\",\"master\":9,\"dims\":[1,2,3,4],\"seq\":["
                           "{\"c\":[\"01020304\",\"05060708\"],\"t\":1500,\"f\":50},{\"c\":[\"ffffffff\"],\"t\":2000,\"f\":50},"
                           "{\"c\":[\"00000000\"],\"t\":2000,\"f\":50},{\"c\":[\"00000000\"],\"t\":2000,\"f\":50}]}", &m));
    TEST_ASSERT_TRUE(m.scene.has_values);
    TEST_ASSERT_EQUAL_UINT8(2, m.scene.spot[0].n);
    TEST_ASSERT_EQUAL_UINT8(8, m.scene.spot[0].c[1][3]);
    TEST_ASSERT_NOT_NULL(parse("{\"type\":\"scene\",\"op\":\"save\",\"name\":\"A\",\"master\":9,\"dims\":[1,2,3,4],"
                               "\"spots\":[[1,2,3,4],[1,2,3,4],[1,2,3,4],[1,2,3,4]],\"seq\":[]}", &m));   /* both forms */
}

static void test_apply_seq(void)
{
    pdmx_light_t l = sample_light();
    pdmx_msg_t m;
    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"spot\":\"all\",\"seq\":{\"c\":[\"ff000000\",\"00ff0000\",\"0000ff00\"],\"t\":400,\"f\":0},\"cur\":2}", &m));
    TEST_ASSERT_TRUE(pdmx_light_apply(&l, &m));
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_UINT8(3, l.spot[i].n);
        TEST_ASSERT_EQUAL_UINT8(2, l.cur[i]);
    }
    TEST_ASSERT_FALSE(pdmx_light_apply(&l, &m));               /* same again: no change */

    /* a colour change goes to the selected colour of each spot */
    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"spot\":1,\"rgbw\":[1,2,3,4]}", &m));
    TEST_ASSERT_TRUE(pdmx_light_apply(&l, &m));
    const uint8_t c[4] = {1, 2, 3, 4};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(c, l.spot[1].c[2], 4);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(c, pdmx_spot_colour(&l, 1), 4);
    TEST_ASSERT_EQUAL_UINT8(255, l.spot[1].c[0][0]);           /* the others stay */

    /* a shorter sequence pulls the selection back */
    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"spot\":1,\"seq\":{\"c\":[\"ff000000\"],\"t\":400,\"f\":0}}", &m));
    TEST_ASSERT_TRUE(pdmx_light_apply(&l, &m));
    TEST_ASSERT_EQUAL_UINT8(0, l.cur[1]);
    TEST_ASSERT_EQUAL_UINT8(0, l.spot[1].c[2][0]);             /* unused colours are zero */
    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"spot\":1,\"cur\":5}", &m));
    pdmx_light_apply(&l, &m);
    TEST_ASSERT_EQUAL_UINT8(0, l.cur[1]);

    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"play\":false}", &m));
    TEST_ASSERT_TRUE(pdmx_light_apply(&l, &m));
    TEST_ASSERT_FALSE(l.play);
    TEST_ASSERT_FALSE(pdmx_spot_runs(&l, 0));

    /* loading a scene selects the first colours and plays */
    pdmx_scenes_t sc;
    memset(&sc, 0, sizeof(sc));
    pdmx_scene_save(&sc, "S", &l);
    l.cur[0] = 1;
    TEST_ASSERT_TRUE(pdmx_scene_load(&sc, "S", &l));
    TEST_ASSERT_EQUAL_UINT8(0, l.cur[0]);
    TEST_ASSERT_TRUE(l.play);
    TEST_ASSERT_TRUE(pdmx_spot_runs(&l, 0));
}

static void test_json_seq(void)
{
    pdmx_light_t l = sample_light();
    l.spot[2] = two_colours(25);
    l.cur[2] = 1;
    const uint32_t pos[4] = {0, 0, 1234, 0};
    char *js = pdmx_json_state(&l, NULL, pos);
    cJSON *root = cJSON_Parse(js);
    cJSON *q = cJSON_GetArrayItem(cJSON_GetObjectItem(root, "seq"), 2);
    TEST_ASSERT_EQUAL_INT(2, cJSON_GetArraySize(cJSON_GetObjectItem(q, "c")));
    TEST_ASSERT_EQUAL_STRING("c8640014", cJSON_GetArrayItem(cJSON_GetObjectItem(q, "c"), 1)->valuestring);
    TEST_ASSERT_EQUAL_INT(1000, cJSON_GetObjectItem(q, "t")->valueint);
    TEST_ASSERT_EQUAL_INT(25, cJSON_GetObjectItem(q, "f")->valueint);
    TEST_ASSERT_EQUAL_INT(1, cJSON_GetArrayItem(cJSON_GetObjectItem(root, "cur"), 2)->valueint);
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(root, "play")));
    TEST_ASSERT_EQUAL_INT(1234, cJSON_GetArrayItem(cJSON_GetObjectItem(root, "pos"), 2)->valueint);
    /* "spots" keeps the selected colours */
    TEST_ASSERT_EQUAL_INT(200, cJSON_GetArrayItem(cJSON_GetArrayItem(cJSON_GetObjectItem(root, "spots"), 2), 0)->valueint);
    cJSON_Delete(root);
    free(js);
}

/* The largest scene list must stay a readable message of bounded size. */
static void test_json_scenes_largest(void)
{
    pdmx_scenes_t sc;
    memset(&sc, 0, sizeof(sc));
    pdmx_light_t l = sample_light();
    for (int i = 0; i < 4; i++) {
        l.spot[i].n = PDMX_SEQ_MAX;
        l.spot[i].t_ms = 60000;
        l.spot[i].fade = 100;
    }
    char name[100];
    for (int k = 0; k < PDMX_MAX_SCENES; k++) {
        snprintf(name, sizeof(name), "%02d😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀", k);
        TEST_ASSERT_EQUAL_INT(k, pdmx_scene_save(&sc, name, &l));
    }
    char *js = pdmx_json_scenes(&sc);
    TEST_ASSERT_NOT_NULL(js);
    size_t len = strlen(js);
    TEST_ASSERT_TRUE_MESSAGE(len < 12000, "scene list too large");
    cJSON *root = cJSON_Parse(js);
    TEST_ASSERT_NOT_NULL(root);
    cJSON *list = cJSON_GetObjectItem(root, "scenes");
    TEST_ASSERT_EQUAL_INT(PDMX_MAX_SCENES, cJSON_GetArraySize(list));
    cJSON *q = cJSON_GetArrayItem(cJSON_GetObjectItem(cJSON_GetArrayItem(list, 15), "seq"), 3);
    TEST_ASSERT_EQUAL_INT(PDMX_SEQ_MAX, cJSON_GetArraySize(cJSON_GetObjectItem(q, "c")));
    cJSON_Delete(root);
    free(js);

    memset(&sc, 0, sizeof(sc));
    js = pdmx_json_scenes(&sc);
    TEST_ASSERT_EQUAL_STRING("{\"type\":\"state\",\"scenes\":[]}", js);
    free(js);
}

/* Every list size must fit its buffer exactly (ASan catches a write behind it). */
static void test_json_scenes_all_sizes(void)
{
    pdmx_light_t l = sample_light();
    for (int i = 0; i < 4; i++) {
        l.spot[i].n = PDMX_SEQ_MAX;
    }
    char name[32];
    for (int count = 1; count <= 6; count++) {
        for (int len = 1; len <= PDMX_SCENE_NAME_CHARS; len++) {
            pdmx_scenes_t sc;
            memset(&sc, 0, sizeof(sc));
            for (int k = 0; k < count; k++) {
                memset(name, 'a' + k, (size_t)len);
                name[len] = 0;
                pdmx_scene_save(&sc, name, &l);
            }
            char *js = pdmx_json_scenes(&sc);
            TEST_ASSERT_NOT_NULL(js);
            cJSON *root = cJSON_Parse(js);
            TEST_ASSERT_EQUAL_INT(count, cJSON_GetArraySize(cJSON_GetObjectItem(root, "scenes")));
            cJSON_Delete(root);
            free(js);
        }
    }
}

/* ---------- storage format ---------- */

static void test_state_blob(void)
{
    pdmx_light_t l = sample_light(), r;
    l.blackout = true;
    l.play = false;
    l.spot[1].n = 3;                             /* a sequence */
    l.spot[1].c[1][2] = 77;
    l.spot[1].c[2][0] = 9;
    l.spot[1].t_ms = 400;
    l.spot[1].fade = 0;
    l.cur[1] = 2;
    uint8_t buf[PDMX_STATE_BLOB_MAX];
    size_t n = pdmx_state_pack(&l, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_size_t(4 + 8 + 4 * 8 + 8, n);   /* head, 3 single colours, one of 3 */
    TEST_ASSERT_TRUE(pdmx_state_unpack(buf, n, &r));
    TEST_ASSERT_EQUAL_UINT8(l.master, r.master);
    TEST_ASSERT_TRUE(r.blackout);
    TEST_ASSERT_FALSE(r.play);
    TEST_ASSERT_EQUAL_UINT8(0, r.strobe);                        /* never restored */
    TEST_ASSERT_EQUAL_MEMORY(l.spot, r.spot, sizeof(l.spot));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(l.cur, r.cur, 4);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(l.dims, r.dims, 4);

    TEST_ASSERT_EQUAL_size_t(0, pdmx_state_pack(&l, buf, PDMX_STATE_BLOB_MAX - 1));
    TEST_ASSERT_FALSE(pdmx_state_unpack(buf, n - 1, &r));        /* wrong length */
    TEST_ASSERT_FALSE(pdmx_state_unpack(buf, n + 1, &r));
    buf[0] = 99;
    TEST_ASSERT_FALSE(pdmx_state_unpack(buf, n, &r));            /* unknown version */
    buf[0] = PDMX_STATE_BLOB_VERSION;
    buf[2] = 7;
    TEST_ASSERT_FALSE(pdmx_state_unpack(buf, n, &r));            /* corrupt flag */
    buf[2] = 1;
    buf[12] = 9;                                                 /* spot 1: 9 colours */
    TEST_ASSERT_FALSE(pdmx_state_unpack(buf, n, &r));

    /* the largest state fits */
    for (int i = 0; i < 4; i++) {
        l.spot[i].n = PDMX_SEQ_MAX;
    }
    TEST_ASSERT_EQUAL_size_t(PDMX_STATE_BLOB_MAX, pdmx_state_pack(&l, buf, sizeof(buf)));
}

/* Data written by the first firmware (no sequences) must still load. */
static void test_state_blob_v1(void)
{
    const uint8_t v1[23] = {1, 230, 0, 255, 96, 0, 0, 255, 0, 60, 40, 0, 90, 255, 0, 255, 140, 40, 120,
                            255, 255, 200, 255};
    pdmx_light_t r;
    TEST_ASSERT_TRUE(pdmx_state_unpack(v1, sizeof(v1), &r));
    TEST_ASSERT_EQUAL_UINT8(230, r.master);
    TEST_ASSERT_FALSE(r.blackout);
    TEST_ASSERT_TRUE(r.play);
    TEST_ASSERT_EQUAL_UINT8(1, r.spot[1].n);
    TEST_ASSERT_EQUAL_UINT8(40, r.spot[1].c[0][3]);
    TEST_ASSERT_EQUAL_UINT16(PDMX_SEQ_T_DEFAULT_MS, r.spot[1].t_ms);
    TEST_ASSERT_EQUAL_UINT8(200, r.dims[2]);
    TEST_ASSERT_FALSE(pdmx_state_unpack(v1, sizeof(v1) - 1, &r));
}

static void test_scene_blob(void)
{
    pdmx_scenes_t sc;
    memset(&sc, 0, sizeof(sc));
    pdmx_light_t l = sample_light();
    pdmx_scene_save(&sc, "Grün", &l);
    sc.slot[0].seq = 0x01020304;

    uint8_t buf[PDMX_SCENE_BLOB_MAX];
    size_t n = pdmx_scene_pack(&sc.slot[0], buf, sizeof(buf));
    TEST_ASSERT_TRUE(n > 0);
    pdmx_scene_t r;
    TEST_ASSERT_TRUE(pdmx_scene_unpack(buf, n, &r));
    TEST_ASSERT_TRUE(r.used);
    TEST_ASSERT_EQUAL_UINT32(0x01020304, r.seq);
    TEST_ASSERT_EQUAL_STRING("Grün", r.name);
    TEST_ASSERT_EQUAL_MEMORY(l.spot, r.spot, sizeof(l.spot));

    TEST_ASSERT_FALSE(pdmx_scene_unpack(buf, n - 1, &r));        /* truncated */
    buf[n - 1] = 0x01;                                           /* control character in name */
    TEST_ASSERT_FALSE(pdmx_scene_unpack(buf, n, &r));
    buf[0] = 3;
    TEST_ASSERT_FALSE(pdmx_scene_unpack(buf, n, &r));            /* unknown version */

    /* version 1 (no sequences): order 7, master 200, 4 colours, dims, name "Alt" */
    const uint8_t v1[] = {1, 7, 0, 0, 0, 200, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                          255, 128, 64, 32, 3, 'A', 'l', 't'};
    TEST_ASSERT_TRUE(pdmx_scene_unpack(v1, sizeof(v1), &r));
    TEST_ASSERT_EQUAL_UINT32(7, r.seq);
    TEST_ASSERT_EQUAL_STRING("Alt", r.name);
    TEST_ASSERT_EQUAL_UINT8(1, r.spot[3].n);
    TEST_ASSERT_EQUAL_UINT8(16, r.spot[3].c[0][3]);
    TEST_ASSERT_EQUAL_UINT8(32, r.dims[3]);
    TEST_ASSERT_FALSE(pdmx_scene_unpack(v1, sizeof(v1) - 1, &r));

    pdmx_scene_t empty;
    memset(&empty, 0, sizeof(empty));
    TEST_ASSERT_EQUAL_size_t(0, pdmx_scene_pack(&empty, buf, sizeof(buf)));

    /* longest name and the most colours fit the maximum blob size */
    memset(&sc, 0, sizeof(sc));
    for (int i = 0; i < 4; i++) {
        l.spot[i].n = PDMX_SEQ_MAX;
    }
    pdmx_scene_save(&sc, "😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀", &l);
    TEST_ASSERT_EQUAL_size_t(PDMX_SCENE_BLOB_MAX, pdmx_scene_pack(&sc.slot[0], buf, sizeof(buf)));
}

/* ---------- server messages ---------- */

static void test_json_state(void)
{
    pdmx_light_t l = sample_light();
    uint8_t ch[18];
    pdmx_compute_channels(&l, NULL, NULL, ch);
    char *js = pdmx_json_state(&l, ch, NULL);
    cJSON *root = cJSON_Parse(js);
    TEST_ASSERT_NOT_NULL(root);
    TEST_ASSERT_EQUAL_STRING("state", cJSON_GetObjectItem(root, "type")->valuestring);
    TEST_ASSERT_EQUAL_INT(230, cJSON_GetObjectItem(root, "master")->valueint);
    TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItem(root, "blackout")));
    TEST_ASSERT_EQUAL_INT(4, cJSON_GetArraySize(cJSON_GetObjectItem(root, "spots")));
    TEST_ASSERT_EQUAL_INT(60, cJSON_GetArrayItem(cJSON_GetArrayItem(cJSON_GetObjectItem(root, "spots"), 1), 2)->valueint);
    TEST_ASSERT_EQUAL_INT(200, cJSON_GetArrayItem(cJSON_GetObjectItem(root, "dims"), 2)->valueint);
    cJSON *dmx = cJSON_GetObjectItem(root, "dmx");
    TEST_ASSERT_EQUAL_INT(18, cJSON_GetArraySize(dmx));
    TEST_ASSERT_EQUAL_INT(71, cJSON_GetArrayItem(dmx, 10)->valueint);
    cJSON_Delete(root);
    free(js);

    js = pdmx_json_state(&l, NULL, NULL);
    root = cJSON_Parse(js);
    TEST_ASSERT_NULL(cJSON_GetObjectItem(root, "dmx"));
    cJSON_Delete(root);
    free(js);
}

static void test_json_info_and_error(void)
{
    pdmx_info_t in = {.version = "0.1.0", .ip = "192.168.4.1", .has_rssi = false, .has_temp = true,
                      .temp = 43.46f, .uptime_s = 3720, .fps = 99.96f, .ssid = "Heim\"netz", .mode = "apsta"};
    pdmx_dmx_cfg_init(&in.cfg);
    in.cfg.white[3][1] = 172;
    in.cfg.white_level[3] = 99;
    char *js = pdmx_json_info(&in);
    cJSON *root = cJSON_Parse(js);
    TEST_ASSERT_NOT_NULL(root);
    cJSON *o = cJSON_GetObjectItem(root, "info");
    TEST_ASSERT_TRUE(cJSON_IsNull(cJSON_GetObjectItem(o, "rssi")));
    TEST_ASSERT_EQUAL_DOUBLE(43.5, cJSON_GetObjectItem(o, "temp")->valuedouble);
    TEST_ASSERT_EQUAL_DOUBLE(100.0, cJSON_GetObjectItem(o, "fps")->valuedouble);
    TEST_ASSERT_EQUAL_STRING("Heim\"netz", cJSON_GetObjectItem(o, "ssid")->valuestring);
    TEST_ASSERT_EQUAL_STRING("apsta", cJSON_GetObjectItem(o, "mode")->valuestring);
    TEST_ASSERT_EQUAL_STRING("short", cJSON_GetObjectItem(o, "frame")->valuestring);
    TEST_ASSERT_EQUAL_INT(10, cJSON_GetObjectItem(o, "interval")->valueint);
    cJSON *wh = cJSON_GetObjectItem(o, "white");         /* one mix per spot */
    TEST_ASSERT_EQUAL_INT(4, cJSON_GetArraySize(wh));
    TEST_ASSERT_EQUAL_INT(3, cJSON_GetArraySize(cJSON_GetArrayItem(wh, 3)));
    TEST_ASSERT_EQUAL_INT(172, cJSON_GetArrayItem(cJSON_GetArrayItem(wh, 3), 1)->valueint);
    TEST_ASSERT_EQUAL_INT(255, cJSON_GetArrayItem(cJSON_GetArrayItem(wh, 0), 1)->valueint);
    TEST_ASSERT_EQUAL_INT(99, cJSON_GetArrayItem(cJSON_GetObjectItem(o, "white_level"), 3)->valueint);
    TEST_ASSERT_EQUAL_INT(1, cJSON_GetObjectItem(o, "addr")->valueint);
    cJSON_Delete(root);
    free(js);

    in.has_temp = false;
    js = pdmx_json_info(&in);
    root = cJSON_Parse(js);
    TEST_ASSERT_NULL(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "info"), "temp"));
    cJSON_Delete(root);
    free(js);

    js = pdmx_json_error("scenes_full", "At most 16 scenes.");
    TEST_ASSERT_EQUAL_STRING("{\"type\":\"error\",\"code\":\"scenes_full\",\"msg\":\"At most 16 scenes.\"}", js);
    free(js);
}

/* the same examples are checked in the page (tools/page_test.py), so both formulas stay equal */
static void test_white_balance(void)
{
    static const uint8_t ex[][6] = {
        {255, 255, 255, 218, 255, 169}, {255, 0, 0, 255, 0, 0}, {255, 180, 180, 229, 180, 119},
        {0, 255, 255, 0, 255, 255}, {100, 255, 255, 85, 255, 221}, {10, 20, 30, 9, 20, 27}, {0, 0, 0, 0, 0, 0},
    };
    const uint8_t w[3] = {218, 255, 169};
    for (size_t k = 0; k < sizeof(ex) / sizeof(ex[0]); k++) {
        uint8_t c[3] = {ex[k][0], ex[k][1], ex[k][2]};
        pdmx_white_correct(w, c);
        TEST_ASSERT_EQUAL_UINT8_ARRAY(&ex[k][3], c, 3);
    }
    uint8_t c[3] = {200, 100, 50};
    const uint8_t none[3] = {255, 255, 255}, zero[3] = {0, 0, 0};
    pdmx_white_correct(none, c);
    TEST_ASSERT_EQUAL_UINT8(200, c[0]); TEST_ASSERT_EQUAL_UINT8(100, c[1]); TEST_ASSERT_EQUAL_UINT8(50, c[2]);
    pdmx_white_correct(zero, c);                        /* unusable calibration: no change */
    pdmx_white_correct(NULL, c);
    TEST_ASSERT_EQUAL_UINT8(200, c[0]); TEST_ASSERT_EQUAL_UINT8(50, c[2]);

    /* in the output: before the spot brightness, the white LEDs untouched */
    pdmx_light_t l;
    pdmx_light_init(&l);
    const uint8_t white4[4] = {255, 255, 255, 40};
    pdmx_seq_single(&l.spot[0], white4);
    l.master = 255;
    l.dims[0] = 128;
    uint8_t ch[PDMX_FIXTURE_CHANNELS];
    const uint8_t ws[PDMX_SPOTS][3] = {{218, 255, 169}, {255, 255, 255}, {255, 255, 255}, {255, 255, 255}};
    pdmx_compute_channels(&l, NULL, ws, ch);
    TEST_ASSERT_EQUAL_UINT8((218 * 128 + 127) / 255, ch[1]);
    TEST_ASSERT_EQUAL_UINT8(128, ch[2]);
    TEST_ASSERT_EQUAL_UINT8((169 * 128 + 127) / 255, ch[3]);
    TEST_ASSERT_EQUAL_UINT8((40 * 128 + 127) / 255, ch[4]);

    /* comparison: the chosen spot shows the mix as it is, the others their white LEDs, master full */
    uint8_t u[PDMX_UNIVERSE];
    const uint8_t mix[3] = {169, 198, 131};
    pdmx_render_compare(2, mix, 10, u);
    const uint8_t want[PDMX_FIXTURE_CHANNELS] = {255, 0, 0, 0, 255, 0, 0, 0, 255, 169, 198, 131, 0, 0, 0, 0, 255, 0};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want, &u[9], PDMX_FIXTURE_CHANNELS);
    TEST_ASSERT_EQUAL_UINT8(0, u[8]);

    /* stored at full scale with its level; an older page sends the mix at its brightness */
    pdmx_dmx_cfg_t cfg;
    pdmx_dmx_cfg_init(&cfg);
    pdmx_msg_t m;
    TEST_ASSERT_NULL(pdmx_msg_parse("{\"type\":\"config\",\"white\":[169,198,131]}", 39, &m));
    TEST_ASSERT_TRUE(pdmx_dmx_cfg_apply(&cfg, &m));
    for (int s = 0; s < PDMX_SPOTS; s++) {              /* without "spot": all spots */
        TEST_ASSERT_EQUAL_UINT8(218, cfg.white[s][0]); TEST_ASSERT_EQUAL_UINT8(255, cfg.white[s][1]);
        TEST_ASSERT_EQUAL_UINT8(169, cfg.white[s][2]); TEST_ASSERT_EQUAL_UINT8(198, cfg.white_level[s]);
    }
    const char *js = "{\"type\":\"config\",\"spot\":2,\"white\":[9,10,7],\"white_level\":10}";
    TEST_ASSERT_NULL(pdmx_msg_parse(js, strlen(js), &m));
    TEST_ASSERT_TRUE(pdmx_dmx_cfg_apply(&cfg, &m));
    TEST_ASSERT_EQUAL_UINT8(230, cfg.white[2][0]); TEST_ASSERT_EQUAL_UINT8(255, cfg.white[2][1]); TEST_ASSERT_EQUAL_UINT8(179, cfg.white[2][2]);
    TEST_ASSERT_EQUAL_UINT8(10, cfg.white_level[2]);
    TEST_ASSERT_EQUAL_UINT8(218, cfg.white[1][0]); TEST_ASSERT_EQUAL_UINT8(198, cfg.white_level[3]);   /* others stay */
    js = "{\"type\":\"config\",\"spot\":4,\"white\":[1,2,3]}";
    TEST_ASSERT_NOT_NULL(pdmx_msg_parse(js, strlen(js), &m));
    js = "{\"type\":\"config\",\"spot\":1.5,\"white\":[1,2,3]}";
    TEST_ASSERT_NOT_NULL(pdmx_msg_parse(js, strlen(js), &m));
    js = "{\"type\":\"config\",\"white_level\":\"x\"}";
    TEST_ASSERT_NOT_NULL(pdmx_msg_parse(js, strlen(js), &m));

    /* comparison message */
    js = "{\"type\":\"cal\",\"spot\":3,\"show\":[1,2,3]}";
    TEST_ASSERT_NULL(pdmx_msg_parse(js, strlen(js), &m));
    TEST_ASSERT_EQUAL(PDMX_MSG_CAL, m.type);
    TEST_ASSERT_TRUE(m.cal.show);
    TEST_ASSERT_EQUAL(3, m.cal.spot);
    TEST_ASSERT_EQUAL_UINT8(3, m.cal.rgb[2]);
    js = "{\"type\":\"cal\",\"spot\":7,\"show\":[1,2,3]}";
    TEST_ASSERT_NOT_NULL(pdmx_msg_parse(js, strlen(js), &m));
    js = "{\"type\":\"cal\",\"show\":null}";
    TEST_ASSERT_NULL(pdmx_msg_parse(js, strlen(js), &m));
    TEST_ASSERT_FALSE(m.cal.show);
    js = "{\"type\":\"cal\"}";
    TEST_ASSERT_NOT_NULL(pdmx_msg_parse(js, strlen(js), &m));
    js = "{\"type\":\"cal\",\"show\":[1,2]}";
    TEST_ASSERT_NOT_NULL(pdmx_msg_parse(js, strlen(js), &m));
    js = "{\"type\":\"config\"}";
    TEST_ASSERT_EQUAL_STRING("Message without content.", pdmx_msg_parse(js, strlen(js), &m));
}

static void test_host_name(void)
{
    const char *n = "pocket-dmx";
    TEST_ASSERT_TRUE(pdmx_host_name_ok("pocket-dmx", n));
    TEST_ASSERT_TRUE(pdmx_host_name_ok("pocket-dmx.local", n));
    TEST_ASSERT_TRUE(pdmx_host_name_ok("Pocket-DMX.LOCAL:80", n));
    TEST_ASSERT_TRUE(pdmx_host_name_ok("pocket-dmx.local.", n));
    TEST_ASSERT_TRUE(pdmx_host_name_ok("pocket-dmx.fritz.box", n));
    TEST_ASSERT_TRUE(pdmx_host_name_ok("pocket-dmx.home.arpa", n));
    TEST_ASSERT_TRUE(pdmx_host_name_ok("pocket-dmx.lan", n));
    /* a rebinding page uses a domain of its own */
    TEST_ASSERT_FALSE(pdmx_host_name_ok("pocket-dmx.evil.example", n));
    TEST_ASSERT_FALSE(pdmx_host_name_ok("pocket-dmx.local.evil.example", n));
    TEST_ASSERT_FALSE(pdmx_host_name_ok("pocket-dmx.box.evil.example", n));
    TEST_ASSERT_FALSE(pdmx_host_name_ok("pocket-dmx.box", n));          /* .box is a public ending */
    TEST_ASSERT_FALSE(pdmx_host_name_ok("[fe80::1]:80", n));
    TEST_ASSERT_FALSE(pdmx_host_name_ok("pocket-dmxx.local", n));
    TEST_ASSERT_FALSE(pdmx_host_name_ok("evil.example", n));
    TEST_ASSERT_FALSE(pdmx_host_name_ok("", n));
    TEST_ASSERT_FALSE(pdmx_host_name_ok(NULL, n));
    char longer[200];
    memset(longer, 'a', sizeof(longer) - 1);
    longer[sizeof(longer) - 1] = '\0';
    TEST_ASSERT_FALSE(pdmx_host_name_ok(longer, n));
}

static void test_image_check(void)
{
    uint8_t b[PDMX_IMG_HEAD_LEN] = {0};
    b[0] = 0xE9; b[1] = 6; b[12] = 9; b[13] = 0;
    b[32] = 0x32; b[33] = 0x54; b[34] = 0xCD; b[35] = 0xAB;
    strcpy((char *)b + 48, "0.1.0");
    strcpy((char *)b + 80, "esp32-pocket-dmx");
    TEST_ASSERT_EQUAL(PDMX_IMG_OK, pdmx_image_check(b, sizeof(b), "esp32-pocket-dmx"));
    TEST_ASSERT_EQUAL(PDMX_IMG_MORE, pdmx_image_check(b, sizeof(b) - 1, "esp32-pocket-dmx"));
    TEST_ASSERT_EQUAL(PDMX_IMG_BAD, pdmx_image_check(b, sizeof(b), "other-project"));
    uint8_t c[sizeof(b)];
    memcpy(c, b, sizeof(b)); c[0] = 0xFF;                      /* e.g. a JPEG */
    TEST_ASSERT_EQUAL(PDMX_IMG_BAD, pdmx_image_check(c, sizeof(c), "esp32-pocket-dmx"));
    memcpy(c, b, sizeof(b)); c[12] = 0;                         /* plain ESP32 */
    TEST_ASSERT_EQUAL(PDMX_IMG_BAD, pdmx_image_check(c, sizeof(c), "esp32-pocket-dmx"));
    memcpy(c, b, sizeof(b)); c[32] = 0;                         /* no app description */
    TEST_ASSERT_EQUAL(PDMX_IMG_BAD, pdmx_image_check(c, sizeof(c), "esp32-pocket-dmx"));
    memcpy(c, b, sizeof(b)); memset(c + 80, 'x', 32);           /* name without end */
    TEST_ASSERT_EQUAL(PDMX_IMG_BAD, pdmx_image_check(c, sizeof(c), "esp32-pocket-dmx"));
    memcpy(c, b, sizeof(b)); c[1] = 0;                          /* no segments */
    TEST_ASSERT_EQUAL(PDMX_IMG_BAD, pdmx_image_check(c, sizeof(c), "esp32-pocket-dmx"));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_channels_layout);
    RUN_TEST(test_channels_blackout_keeps_state);
    RUN_TEST(test_dim_rounding_matches_page);
    RUN_TEST(test_universe_addresses);
    RUN_TEST(test_frame_slots_and_interval);
    RUN_TEST(test_parse_set_fields);
    RUN_TEST(test_parse_rejects);
    RUN_TEST(test_parse_scene_and_config);
    RUN_TEST(test_scene_names);
    RUN_TEST(test_apply_set);
    RUN_TEST(test_scenes_save_load_delete);
    RUN_TEST(test_scenes_limit);
    RUN_TEST(test_scene_move);
    RUN_TEST(test_parse_scene_move_and_values);
    RUN_TEST(test_scene_move_edges);
    RUN_TEST(test_scene_rename);
    RUN_TEST(test_parse_deep_nesting);
    RUN_TEST(test_seq_fade_maths);
    RUN_TEST(test_seq_output);
    RUN_TEST(test_parse_seq);
    RUN_TEST(test_apply_seq);
    RUN_TEST(test_json_seq);
    RUN_TEST(test_json_scenes_largest);
    RUN_TEST(test_json_scenes_all_sizes);
    RUN_TEST(test_state_blob);
    RUN_TEST(test_state_blob_v1);
    RUN_TEST(test_scene_blob);
    RUN_TEST(test_json_state);
    RUN_TEST(test_json_info_and_error);
    RUN_TEST(test_host_name);
    RUN_TEST(test_white_balance);
    RUN_TEST(test_image_check);
    return UNITY_END();
}
