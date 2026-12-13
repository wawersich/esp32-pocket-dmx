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
    memcpy(l.spots, spots, sizeof(spots));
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
    pdmx_compute_channels(&l, ch);
    const uint8_t expect[18] = {230, 255, 96, 0, 0, 255, 0, 60, 40, 0, 71, 200, 0, 255, 140, 40, 120, 7};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, ch, 18);
}

static void test_channels_blackout_keeps_state(void)
{
    pdmx_light_t l = sample_light();
    l.blackout = true;
    uint8_t ch[18], zero[18] = {0};
    pdmx_compute_channels(&l, ch);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(zero, ch, 18);
    TEST_ASSERT_EQUAL_UINT8(230, l.master);
    l.blackout = false;
    pdmx_compute_channels(&l, ch);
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
            l.spots[0][0] = (uint8_t)v;
            l.dims[0] = (uint8_t)d;
            pdmx_compute_channels(&l, ch);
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

    pdmx_render_universe(&l, 1, u);
    TEST_ASSERT_EQUAL_UINT8(230, u[0]);
    TEST_ASSERT_EQUAL_UINT8(7, u[17]);
    TEST_ASSERT_EQUAL_UINT8(0, u[18]);

    pdmx_render_universe(&l, 100, u);
    TEST_ASSERT_EQUAL_UINT8(0, u[98]);
    TEST_ASSERT_EQUAL_UINT8(230, u[99]);
    TEST_ASSERT_EQUAL_UINT8(7, u[116]);
    TEST_ASSERT_EQUAL_UINT8(0, u[117]);

    pdmx_render_universe(&l, 495, u);
    TEST_ASSERT_EQUAL_UINT8(230, u[494]);
    TEST_ASSERT_EQUAL_UINT8(7, u[511]);

    pdmx_render_universe(&l, 496, u);          /* out of range: nothing, no overflow */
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
    TEST_ASSERT_EQUAL_UINT8(255, l.spots[0][0]);            /* colours untouched */
    TEST_ASSERT_FALSE(pdmx_light_apply(&l, &m));             /* same again: no change */

    TEST_ASSERT_NULL(parse("{\"type\":\"set\",\"spot\":3,\"rgbw\":[1,2,3,4]}", &m));
    TEST_ASSERT_TRUE(pdmx_light_apply(&l, &m));
    const uint8_t c3[4] = {1, 2, 3, 4};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(c3, l.spots[3], 4);
    TEST_ASSERT_EQUAL_UINT8(255, l.spots[2][2]);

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
    TEST_ASSERT_EQUAL_UINT8_ARRAY(l.spots, x.spots, 16);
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

/* ---------- storage format ---------- */

static void test_state_blob(void)
{
    pdmx_light_t l = sample_light(), r;
    l.blackout = true;
    uint8_t buf[64];
    size_t n = pdmx_state_pack(&l, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_size_t(PDMX_STATE_BLOB_SIZE, n);
    TEST_ASSERT_TRUE(pdmx_state_unpack(buf, n, &r));
    TEST_ASSERT_EQUAL_UINT8(l.master, r.master);
    TEST_ASSERT_TRUE(r.blackout);
    TEST_ASSERT_EQUAL_UINT8(0, r.strobe);                        /* never restored */
    TEST_ASSERT_EQUAL_UINT8_ARRAY(l.spots, r.spots, 16);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(l.dims, r.dims, 4);

    TEST_ASSERT_EQUAL_size_t(0, pdmx_state_pack(&l, buf, n - 1));
    TEST_ASSERT_FALSE(pdmx_state_unpack(buf, n - 1, &r));        /* wrong length */
    buf[0] = 99;
    TEST_ASSERT_FALSE(pdmx_state_unpack(buf, n, &r));            /* unknown version */
    buf[0] = PDMX_STATE_BLOB_VERSION;
    buf[2] = 7;
    TEST_ASSERT_FALSE(pdmx_state_unpack(buf, n, &r));            /* corrupt flag */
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
    TEST_ASSERT_EQUAL_UINT8_ARRAY(l.spots, r.spots, 16);

    TEST_ASSERT_FALSE(pdmx_scene_unpack(buf, n - 1, &r));        /* truncated */
    buf[n - 1] = 0x01;                                           /* control character in name */
    TEST_ASSERT_FALSE(pdmx_scene_unpack(buf, n, &r));
    buf[0] = 2;
    TEST_ASSERT_FALSE(pdmx_scene_unpack(buf, n, &r));            /* unknown version */

    pdmx_scene_t empty;
    memset(&empty, 0, sizeof(empty));
    TEST_ASSERT_EQUAL_size_t(0, pdmx_scene_pack(&empty, buf, sizeof(buf)));

    /* longest name fits the maximum blob size */
    memset(&sc, 0, sizeof(sc));
    pdmx_scene_save(&sc, "😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀", &l);
    TEST_ASSERT_EQUAL_size_t(PDMX_SCENE_BLOB_MAX, pdmx_scene_pack(&sc.slot[0], buf, sizeof(buf)));
}

/* ---------- server messages ---------- */

static void test_json_state(void)
{
    pdmx_light_t l = sample_light();
    uint8_t ch[18];
    pdmx_compute_channels(&l, ch);
    char *js = pdmx_json_state(&l, ch);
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

    js = pdmx_json_state(&l, NULL);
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
    TEST_ASSERT_EQUAL_INT(1, cJSON_GetObjectItem(o, "addr")->valueint);
    cJSON_Delete(root);
    free(js);

    in.has_temp = false;
    js = pdmx_json_info(&in);
    root = cJSON_Parse(js);
    TEST_ASSERT_NULL(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "info"), "temp"));
    cJSON_Delete(root);
    free(js);

    js = pdmx_json_error("Höchstens 16 Szenen.");
    TEST_ASSERT_EQUAL_STRING("{\"type\":\"error\",\"msg\":\"Höchstens 16 Szenen.\"}", js);
    free(js);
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
    RUN_TEST(test_state_blob);
    RUN_TEST(test_scene_blob);
    RUN_TEST(test_json_state);
    RUN_TEST(test_json_info_and_error);
    return UNITY_END();
}
