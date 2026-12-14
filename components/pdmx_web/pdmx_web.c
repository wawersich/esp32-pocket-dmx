#include "pdmx_web.h"
#include "pdmx_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "pdmx_net.h"

#define MAX_SOCKETS   12
#define WS_MAX_LEN    2048     /* largest client message: undo of a scene with 8 colours per spot (~1 KB) */
#define BODY_MAX_LEN  512

static const char *TAG = "web";

static httpd_handle_t s_server;
static pdmx_web_config_t s_cfg;

/* ---------- sending (always from the web server task) ---------- */

typedef struct {
    int fd;                    /* -1 = all WebSocket clients */
    char *json;
} send_job_t;

static void send_frame(int fd, const char *json)
{
    httpd_ws_frame_t f = {
        .type = HTTPD_WS_TYPE_TEXT,
        .payload = (uint8_t *)json,
        .len = strlen(json),
        .final = true,
    };
    if (httpd_ws_send_frame_async(s_server, fd, &f) != ESP_OK) {
        /* a phone that stopped reading would cost up to send_wait_timeout on every broadcast */
        ESP_LOGW(TAG, "send to %d failed, closing it", fd);
        httpd_sess_trigger_close(s_server, fd);
    }
}

static void send_work(void *arg)
{
    send_job_t *job = arg;
    if (job->fd >= 0) {
        if (httpd_ws_get_fd_info(s_server, job->fd) == HTTPD_WS_CLIENT_WEBSOCKET) {
            send_frame(job->fd, job->json);
        }
    } else if (job->fd == -1) {
        /* ask the server for its current sockets: fds get reused after LRU purging */
        size_t n = MAX_SOCKETS;
        int fds[MAX_SOCKETS];
        if (httpd_get_client_list(s_server, &n, fds) == ESP_OK) {
            for (size_t i = 0; i < n; i++) {
                if (httpd_ws_get_fd_info(s_server, fds[i]) == HTTPD_WS_CLIENT_WEBSOCKET) {
                    send_frame(fds[i], job->json);
                }
            }
        }
    }
    free(job->json);
    free(job);
}

static bool queue_send(int fd, char *json)
{
    if (!json) {
        return false;
    }
    send_job_t *job = malloc(sizeof(*job));
    if (!s_server || !job) {
        free(job);
        free(json);
        return false;
    }
    job->fd = fd;
    job->json = json;
    if (httpd_queue_work(s_server, send_work, job) != ESP_OK) {
        free(job->json);
        free(job);
        return false;
    }
    return true;
}

bool pdmx_web_send(int fd, char *json)
{
    return queue_send(fd < 0 ? -2 : fd, json);   /* never turn a bad fd into a broadcast */
}

bool pdmx_web_broadcast(char *json)
{
    return queue_send(-1, json);
}

/* ---------- helpers ---------- */

static esp_err_t send_json(httpd_req_t *req, const char *status, const char *json)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, json);
}

/* Requests must name this node in Host: a rebinding attacker's page uses its own name. */
static bool for_this_node(httpd_req_t *req)
{
    char host[64];
    return httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) == ESP_OK && pdmx_net_is_own_host(host);
}

static esp_err_t refuse(httpd_req_t *req)
{
    httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Forbidden");
    return ESP_FAIL;
}

/* POSTs must carry JSON: a foreign web page cannot send that without the browser asking us first. */
static bool is_json_post(httpd_req_t *req)
{
    char ct[48];
    return httpd_req_get_hdr_value_str(req, "Content-Type", ct, sizeof(ct)) == ESP_OK &&
           strncmp(ct, "application/json", 16) == 0;
}

static char *read_body(httpd_req_t *req)
{
    if (req->content_len == 0 || req->content_len > BODY_MAX_LEN) {
        return NULL;
    }
    char *buf = malloc(req->content_len + 1);
    size_t got = 0;
    while (buf && got < req->content_len) {
        int r = httpd_req_recv(req, buf + got, req->content_len - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            free(buf);
            return NULL;
        }
        got += (size_t)r;
    }
    if (buf) {
        buf[got] = '\0';
    }
    return buf;
}

/* ---------- handlers ---------- */

static esp_err_t index_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, (const char *)s_cfg.index_gz, (ssize_t)s_cfg.index_gz_len);
}

static bool same_origin(httpd_req_t *req)
{
    char origin[128], host[64];
    esp_err_t err = httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof(origin));
    if (err == ESP_ERR_NOT_FOUND) {
        return true;                       /* not sent by a browser page (e.g. a test tool) */
    }
    if (err != ESP_OK || httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK) {
        return false;                      /* also refuses origins too long to compare */
    }
    const char *o = strstr(origin, "://");
    return o && strcmp(o + 3, host) == 0;
}

/* Before the WebSocket handshake: a page from another site must not control the lamp. */
static esp_err_t ws_pre_handshake(httpd_req_t *req)
{
    if (!for_this_node(req) || !same_origin(req)) {
        ESP_LOGW(TAG, "WebSocket from a foreign page refused");
        return ESP_FAIL;
    }
    return ESP_OK;
}

static void ws_open_work(void *arg)
{
    int fd = (int)(intptr_t)arg;
    if (s_cfg.on_ws_open && httpd_ws_get_fd_info(s_server, fd) == HTTPD_WS_CLIENT_WEBSOCKET) {
        s_cfg.on_ws_open(fd);
    }
}

/* After the handshake: the first messages go out once this callback returned. */
static esp_err_t ws_post_handshake(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);
    if (httpd_queue_work(req->handle, ws_open_work, (void *)(intptr_t)fd) != ESP_OK) {
        ESP_LOGW(TAG, "web server busy, closing new WebSocket %d", fd);
        return ESP_FAIL;                   /* the page reconnects by itself */
    }
    return ESP_OK;
}

/* Called for each WebSocket data frame (never for the handshake). */
static esp_err_t ws_handler(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);
    httpd_ws_frame_t f = {0};
    esp_err_t err = httpd_ws_recv_frame(req, &f, 0);
    if (err != ESP_OK) {
        return err;
    }
    if (f.len > WS_MAX_LEN) {
        return ESP_FAIL;                   /* closes the connection */
    }
    uint8_t *buf = calloc(1, f.len + 1);
    if (!buf) {
        return ESP_ERR_NO_MEM;
    }
    f.payload = buf;
    err = f.len ? httpd_ws_recv_frame(req, &f, f.len) : ESP_OK;
    if (err == ESP_OK && f.type == HTTPD_WS_TYPE_TEXT && s_cfg.on_ws_message) {
        s_cfg.on_ws_message(fd, (const char *)buf, f.len);
    }
    free(buf);
    return err;
}

static esp_err_t scan_get(httpd_req_t *req)
{
    if (!for_this_node(req)) {
        return refuse(req);
    }
    char q[32], v[4];
    bool cached = httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK &&
                  httpd_query_key_value(q, "cached", v, sizeof(v)) == ESP_OK && strcmp(v, "1") == 0;
    pdmx_net_ap_t aps[20];
    int n = pdmx_net_scan(!cached, aps, 20);

    cJSON *arr = cJSON_CreateArray();
    for (int i = 0; arr && i < n; i++) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "ssid", aps[i].ssid);
        cJSON_AddNumberToObject(o, "rssi", aps[i].rssi);
        cJSON_AddItemToArray(arr, o);
    }
    char *js = arr ? cJSON_PrintUnformatted(arr) : NULL;
    cJSON_Delete(arr);
    esp_err_t err = send_json(req, "200 OK", js ? js : "[]");
    free(js);
    return err;
}

static esp_err_t wifi_post(httpd_req_t *req)
{
    if (!for_this_node(req)) {
        return refuse(req);
    }
    if (!is_json_post(req)) {
        return send_json(req, "415 Unsupported Media Type", "{\"ok\":false}");
    }
    char *body = read_body(req);
    cJSON *root = body ? cJSON_Parse(body) : NULL;
    free(body);
    const cJSON *ssid = cJSON_GetObjectItemCaseSensitive(root, "ssid");
    const cJSON *pass = cJSON_GetObjectItemCaseSensitive(root, "pass");
    const char *msg = NULL, *code = NULL;
    if (!cJSON_IsString(ssid) || strlen(ssid->valuestring) == 0 || strlen(ssid->valuestring) > 32) {
        code = "bad_ssid";
        msg = "Invalid network name.";
    } else if (pass && !cJSON_IsString(pass)) {
        code = "bad_pass";
        msg = "Invalid password.";
    } else {
        size_t pl = pass ? strlen(pass->valuestring) : 0;
        bool hex = pl == 64 && strspn(pass->valuestring, "0123456789abcdefABCDEF") == 64;
        if (pl != 0 && (pl < 8 || (pl > 63 && !hex))) {
            code = "pass_length";
            msg = "The password must be 8 to 63 characters long.";
        }
    }
    esp_err_t err;
    if (msg) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddBoolToObject(o, "ok", false);
        cJSON_AddStringToObject(o, "code", code);
        cJSON_AddStringToObject(o, "msg", msg);
        char *js = cJSON_PrintUnformatted(o);
        err = send_json(req, "400 Bad Request", js ? js : "{\"ok\":false}");
        free(js);
        cJSON_Delete(o);
    } else {
        /* stored now; the node switches networks a moment after this answer went out */
        if (pdmx_net_set_credentials(ssid->valuestring, pass ? pass->valuestring : "") == ESP_OK) {
            err = send_json(req, "200 OK", "{\"ok\":true}");
        } else {
            err = send_json(req, "500 Internal Server Error",
                            "{\"ok\":false,\"code\":\"store_wifi\",\"msg\":\"Could not store on the node.\"}");
        }
    }
    cJSON_Delete(root);
    return err;
}

static esp_err_t selftest_post(httpd_req_t *req)
{
    if (!for_this_node(req)) {
        return refuse(req);
    }
    if (!is_json_post(req)) {
        return send_json(req, "415 Unsupported Media Type", "{\"ok\":false}");
    }
    char *js = s_cfg.on_selftest ? s_cfg.on_selftest() : NULL;
    esp_err_t err = send_json(req, "200 OK", js ? js : "{\"ok\":false,\"result\":\"not_run\",\"code\":\"selftest_unavailable\",\"msg\":\"Self-test not available.\"}");
    free(js);
    return err;
}

static esp_err_t reboot_post(httpd_req_t *req)
{
    if (!for_this_node(req)) {
        return refuse(req);
    }
    if (!is_json_post(req)) {
        return send_json(req, "415 Unsupported Media Type", "{\"ok\":false}");
    }
    esp_err_t err = send_json(req, "200 OK", "{\"ok\":true}");
    if (s_cfg.on_reboot) {
        s_cfg.on_reboot();
    }
    return err;
}

/* ---------- firmware update over WiFi ---------- */

#define OTA_BUF_LEN       4096
#define OTA_MAX_TIMEOUTS  6                /* x recv_wait_timeout (5 s) without data: give up */

static bool s_ota_done;                    /* new firmware is set to boot: no further update until restart */

/* Receive up to `len` bytes; 0 = the sender closed, <0 = error or too many timeouts. */
static int ota_recv(httpd_req_t *req, char *buf, size_t len)
{
    for (int timeouts = 0;;) {
        int r = httpd_req_recv(req, buf, len);
        if (r != HTTPD_SOCK_ERR_TIMEOUT) {
            return r;
        }
        if (++timeouts >= OTA_MAX_TIMEOUTS) {
            return -1;
        }
    }
}

/* Read and drop the rest of the upload, so that a refusal reaches the browser: answering with unread
 * data left makes the connection reset, and the browser then only sees "connection lost". */
static bool ota_drain(httpd_req_t *req, char *buf, size_t left)
{
    while (left > 0) {
        int r = ota_recv(req, buf, left < OTA_BUF_LEN ? left : OTA_BUF_LEN);
        if (r <= 0) {
            return false;
        }
        left -= (size_t)r;
    }
    return true;
}

static esp_err_t ota_answer(httpd_req_t *req, const char *status, const char *code, const char *msg)
{
    char js[160];
    snprintf(js, sizeof(js), "{\"ok\":false,\"code\":\"%s\",\"msg\":\"%s\"}", code, msg);
    ESP_LOGW(TAG, "update refused: %s", msg);
    return send_json(req, status, js);
}

/* Refuse after reading the rest; if the rest cannot be read, the connection is closed instead. */
static esp_err_t ota_refuse(httpd_req_t *req, char *buf, size_t left, const char *status, const char *code, const char *msg)
{
    bool drained = ota_drain(req, buf, left);
    free(buf);
    if (!drained) {
        ESP_LOGW(TAG, "update refused (%s), upload broke off", msg);
        return ESP_FAIL;
    }
    return ota_answer(req, status, code, msg);
}

/* POST /api/ota: the body is a firmware file of this project (application/octet-stream). Anyone who
 * reaches the page may update (owner, 2026-12-14); foreign web pages cannot: Host must be the node,
 * Origin must match, and the content type needs a CORS preflight the node never grants. */
static esp_err_t ota_post(httpd_req_t *req)
{
    if (!for_this_node(req) || !same_origin(req)) {
        return refuse(req);
    }
    char ct[40];
    if (httpd_req_get_hdr_value_str(req, "Content-Type", ct, sizeof(ct)) != ESP_OK ||
        strncmp(ct, "application/octet-stream", 24) != 0) {
        return send_json(req, "415 Unsupported Media Type", "{\"ok\":false}");
    }
    size_t total = req->content_len;
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (total == 0) {
        return ota_answer(req, "411 Length Required", "bad_image", "No file or no length.");
    }
    if (!part || total > part->size) {
        ota_answer(req, "413 Content Too Large", "too_big", "File larger than the firmware area.");
        return ESP_FAIL;                   /* far too much to read: close */
    }
    char *buf = malloc(OTA_BUF_LEN);       /* the server task has only 8 KB of stack */
    if (!buf) {
        return ota_answer(req, "500 Internal Server Error", "ota_failed", "Out of memory.");
    }
    if (s_ota_done) {
        return ota_refuse(req, buf, total, "409 Conflict", "ota_busy", "An update is done, the node restarts.");
    }

    /* collect the start of the file before anything is written */
    size_t got = 0, need = total < PDMX_IMG_HEAD_LEN ? total : PDMX_IMG_HEAD_LEN;
    while (got < need) {
        int r = ota_recv(req, buf + got, need - got);
        if (r <= 0) {
            free(buf);
            return ESP_FAIL;
        }
        got += (size_t)r;
    }
    if (pdmx_image_check((const uint8_t *)buf, got, esp_app_get_description()->project_name) != PDMX_IMG_OK) {
        return ota_refuse(req, buf, total - got, "400 Bad Request", "bad_image", "Not a firmware for this node.");
    }

    esp_ota_handle_t h;
    esp_err_t err = esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &h);
    if (err == ESP_ERR_OTA_ROLLBACK_INVALID_STATE) {
        /* the running firmware is still on trial (see app.c): it must be confirmed first */
        return ota_refuse(req, buf, total - got, "409 Conflict", "ota_busy", "The running firmware is still on trial.");
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin: %s", esp_err_to_name(err));
        return ota_refuse(req, buf, total - got, "500 Internal Server Error", "ota_failed", "Could not start writing.");
    }
    ESP_LOGI(TAG, "update: %u bytes to %s", (unsigned)total, part->label);
    size_t done = 0;
    for (;;) {
        if (got > 0) {
            err = esp_ota_write(h, buf, got);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_write: %s", esp_err_to_name(err));
                esp_ota_abort(h);
                return ota_refuse(req, buf, total - done - got, "500 Internal Server Error", "ota_failed", "Writing failed.");
            }
            done += got;
            got = 0;
        }
        if (done >= total) {
            break;
        }
        size_t want = total - done < OTA_BUF_LEN ? total - done : OTA_BUF_LEN;
        int r = ota_recv(req, buf, want);
        if (r <= 0) {
            ESP_LOGW(TAG, "update broke off after %u of %u bytes", (unsigned)done, (unsigned)total);
            esp_ota_abort(h);
            free(buf);
            return ESP_FAIL;
        }
        got = (size_t)r;
    }
    free(buf);
    err = esp_ota_end(h);                  /* checks the whole image (checksum and hash) */
    if (err == ESP_ERR_OTA_VALIDATE_FAILED) {
        return ota_answer(req, "400 Bad Request", "damaged", "The file is damaged.");
    }
    if (err == ESP_OK) {
        err = esp_ota_set_boot_partition(part);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "finishing the update: %s", esp_err_to_name(err));
        return ota_answer(req, "500 Internal Server Error", "ota_failed", "Could not finish the update.");
    }
    s_ota_done = true;
    ESP_LOGI(TAG, "update written, restarting");
    err = send_json(req, "200 OK", "{\"ok\":true}");
    if (s_cfg.on_reboot) {
        s_cfg.on_reboot();                 /* stores pending settings, then restarts */
    }
    return err;
}

/* Captive portal: requests meant for other servers are sent to our page. */
static esp_err_t not_found(httpd_req_t *req, httpd_err_code_t code)
{
    char host[64];
    if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) == ESP_OK && !pdmx_net_is_own_host(host)) {
        httpd_resp_set_status(req, "302 Found");
        httpd_resp_set_hdr(req, "Location", "http://" PDMX_NET_AP_IP "/");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        return httpd_resp_send(req, NULL, 0);
    }
    httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Not found");
    return ESP_FAIL;
}

esp_err_t pdmx_web_start(const pdmx_web_config_t *cfg)
{
    s_cfg = *cfg;
    httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
    hc.stack_size = 8192;                  /* cJSON in handlers */
    hc.max_open_sockets = MAX_SOCKETS;
    hc.lru_purge_enable = true;            /* phones open many connections in the captive portal */
    hc.max_uri_handlers = 12;
    hc.keep_alive_enable = true;
    hc.send_wait_timeout = 1;              /* a sleeping phone must not hold up the others for long */
    hc.recv_wait_timeout = 5;
    ESP_RETURN_ON_ERROR(httpd_start(&s_server, &hc), TAG, "start");

    const httpd_uri_t uris[] = {
        {.uri = "/", .method = HTTP_GET, .handler = index_get},
        {.uri = "/ws", .method = HTTP_GET, .handler = ws_handler, .is_websocket = true,
         .ws_pre_handshake_cb = ws_pre_handshake, .ws_post_handshake_cb = ws_post_handshake},
        {.uri = "/api/wifi/scan", .method = HTTP_GET, .handler = scan_get},
        {.uri = "/api/wifi", .method = HTTP_POST, .handler = wifi_post},
        {.uri = "/api/selftest", .method = HTTP_POST, .handler = selftest_post},
        {.uri = "/api/reboot", .method = HTTP_POST, .handler = reboot_post},
        {.uri = "/api/ota", .method = HTTP_POST, .handler = ota_post},
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        ESP_RETURN_ON_ERROR(httpd_register_uri_handler(s_server, &uris[i]), TAG, "uri %s", uris[i].uri);
    }
    httpd_register_err_handler(s_server, HTTPD_404_NOT_FOUND, not_found);
    ESP_LOGI(TAG, "web server running");
    return ESP_OK;
}
