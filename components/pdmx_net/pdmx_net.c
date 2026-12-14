#include "pdmx_net.h"
#include "pdmx_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mdns.h"
#include "pdmx_dns.h"
#include "pdmx_store.h"

static const char *TAG = "net";

#define FALLBACK_BOOT_US    (15LL * 1000000)   /* no home network after power-up -> own WLAN */
#define FALLBACK_AFTER_US   (60LL * 1000000)   /* home network lost while running (e.g. router restart) */
#define RETRY_FAST_US       (3LL * 1000000)    /* retry interval while the own WLAN is off */
#define RETRY_SLOW_US       (30LL * 1000000)   /* retry interval while the own WLAN is on */
/* The radio can listen on one channel at a time. The own WLAN runs on the home network's channel,
 * so looking for the home network there costs the phones nothing; searching all channels takes the
 * radio away for ~3 s and drops their connections. With a phone in the own WLAN that is done rarely,
 * only to notice a router that changed its channel. */
#define FULL_SCAN_US        (300LL * 1000000)
#define AP_GRACE_US         (30LL * 1000000)   /* own WLAN stays on after connecting */
#define CONNECT_TIMEOUT_US  (20LL * 1000000)
#define NEW_CREDS_DELAY_US  (1500LL * 1000)
#define SCAN_CACHE_MAX      20

typedef enum {
    EV_STA_START,
    EV_STA_DISCONNECTED,
    EV_GOT_IP,
    EV_NEW_CREDS,
    EV_SCAN_INITIAL,
    EV_AP_JOIN,
} net_event_t;

static QueueHandle_t s_queue;
static SemaphoreHandle_t s_mutex;          /* guards the fields below and the scan cache */
static SemaphoreHandle_t s_scan_mutex;     /* one scan at a time (net task or web server) */
static esp_netif_t *s_sta, *s_ap;

static bool s_has_creds;
static char s_ssid[PDMX_SSID_MAX + 1];
static char s_pass[PDMX_PASS_MAX + 1];
static uint8_t s_chan;
static bool s_connected;
static bool s_ap_on;
static char s_sta_ip[16];
static const char *s_err;                  /* reason of the last failed attempt, NULL after success */
static uint32_t s_creds_gen;               /* counts new credentials */
static uint32_t s_attempt_gen;             /* s_creds_gen when the running attempt started */
static bool s_switching;                   /* new credentials stored, not yet in use */
static volatile uint32_t s_gen;            /* counts status changes, for the page's live status */

static pdmx_net_ap_t s_cache[SCAN_CACHE_MAX];
static int s_cache_n;

/* only touched by the net task */
static bool s_connecting;
static int64_t s_t_connect_end, s_t_retry, s_t_fallback, s_t_ap_off, s_t_new_creds, s_t_full_scan;

static void post(net_event_t ev)
{
    if (s_queue) {
        xQueueSend(s_queue, &ev, 0);
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        post(EV_STA_START);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *d = data;
        ESP_LOGI(TAG, "home network: disconnected (reason %d)", d->reason);
        const char *err = "other";
        switch (d->reason) {
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_AUTH_FAIL:
        case WIFI_REASON_HANDSHAKE_TIMEOUT:
            err = "auth";                      /* almost always a wrong password */
            break;
        case WIFI_REASON_NO_AP_FOUND:
        case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
            err = "notfound";
            break;
        case WIFI_REASON_ASSOC_LEAVE:
            err = NULL;                        /* our own disconnect */
            break;
        default:
            break;
        }
        xSemaphoreTake(s_mutex, portMAX_DELAY);
        /* the failure of an attempt with older credentials says nothing about the new ones */
        if (err && err != s_err && s_attempt_gen == s_creds_gen) {
            s_err = err;
            s_gen++;
        }
        xSemaphoreGive(s_mutex);
        post(EV_STA_DISCONNECTED);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *g = data;
        xSemaphoreTake(s_mutex, portMAX_DELAY);
        snprintf(s_sta_ip, sizeof(s_sta_ip), IPSTR, IP2STR(&g->ip_info.ip));
        xSemaphoreGive(s_mutex);
        post(EV_GOT_IP);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        ESP_LOGI(TAG, "own WLAN: a device joined");
        post(EV_AP_JOIN);
    }
}

/* ---------- radio control (net task only) ---------- */

static void set_ap(bool on)
{
    if (on == s_ap_on) {
        return;
    }
    if (on) {
        wifi_config_t ap = {
            .ap = {
                .ssid = PDMX_NET_AP_SSID,
                .ssid_len = sizeof(PDMX_NET_AP_SSID) - 1,
                .channel = s_chan ? s_chan : 1,       /* same channel as the home network */
                .password = PDMX_NET_AP_PASS,
                .authmode = WIFI_AUTH_WPA2_PSK,
                .max_connection = 4,
            },
        };
        esp_wifi_set_mode(WIFI_MODE_APSTA);
        esp_wifi_set_config(WIFI_IF_AP, &ap);
        ESP_LOGI(TAG, "own WLAN on (channel %d)", ap.ap.channel);
    } else {
        esp_wifi_set_mode(WIFI_MODE_STA);
        ESP_LOGI(TAG, "own WLAN off");
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_ap_on = on;
    s_gen++;
    xSemaphoreGive(s_mutex);
}

static bool home_on_channel(void);

static int ap_phones(void)
{
    wifi_sta_list_t list;
    return s_ap_on && esp_wifi_ap_get_sta_list(&list) == ESP_OK ? list.num : 0;
}

/* full: search all channels (needed while the channel is unknown or the router may have moved) */
static void connect_sta_on(int64_t now, bool full)
{
    wifi_config_t sta = {0};
    /* the driver fields need no terminator: a 32-byte name or a 64-digit key fills them completely */
    memcpy(sta.sta.ssid, s_ssid, strnlen(s_ssid, sizeof(sta.sta.ssid)));
    memcpy(sta.sta.password, s_pass, strnlen(s_pass, sizeof(sta.sta.password)));
    sta.sta.channel = full ? 0 : s_chan;       /* known channel: no full scan */
    sta.sta.scan_method = WIFI_FAST_SCAN;
    sta.sta.threshold.authmode = WIFI_AUTH_OPEN;
    sta.sta.pmf_cfg.capable = true;
    esp_wifi_set_config(WIFI_IF_STA, &sta);
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_attempt_gen = s_creds_gen;
    xSemaphoreGive(s_mutex);
    esp_err_t err = esp_wifi_connect();
    ESP_LOGI(TAG, "connecting to \"%s\" (channel %d): %s", s_ssid, full ? 0 : s_chan, esp_err_to_name(err));
    s_connecting = err == ESP_OK;
    s_t_connect_end = now + CONNECT_TIMEOUT_US;
    s_t_retry = now + (s_ap_on ? RETRY_SLOW_US : RETRY_FAST_US);
}

static void connect_sta(int64_t now)
{
    connect_sta_on(now, s_chan == 0);
}

/* A retry while the own WLAN is on: on the known channel, and across all channels only when no phone
 * would notice, or every FULL_SCAN_US. */
static void retry_sta(int64_t now)
{
    bool phones = ap_phones() > 0;
    bool full_due = !phones || now >= s_t_full_scan;
    if (s_chan == 0 && !full_due) {
        s_t_retry = now + RETRY_SLOW_US;          /* channel unknown: nothing to do without disturbing them */
        return;
    }
    bool full = s_chan == 0 || full_due;
    if (full && phones) {
        s_t_full_scan = now + FULL_SCAN_US;
    }
    if (!full && !home_on_channel()) {
        s_t_retry = now + RETRY_SLOW_US;          /* not there: no connect attempt, it would search on */
        return;
    }
    connect_sta_on(now, full);
}

static void update_scan_cache(void)
{
    uint16_t n = 0;
    esp_wifi_scan_get_ap_num(&n);
    uint16_t want = n > 40 ? 40 : n;
    wifi_ap_record_t *rec = want ? calloc(want, sizeof(*rec)) : NULL;
    if (want && !rec) {
        esp_wifi_clear_ap_list();
        return;
    }
    if (rec) {
        esp_wifi_scan_get_ap_records(&want, rec);
    } else {
        esp_wifi_clear_ap_list();
    }

    pdmx_net_ap_t list[SCAN_CACHE_MAX];
    int cnt = 0;
    for (int i = 0; i < want; i++) {
        const char *ssid = (const char *)rec[i].ssid;
        if (ssid[0] == '\0') {
            continue;                          /* hidden network */
        }
        int k;
        for (k = 0; k < cnt && strcmp(list[k].ssid, ssid) != 0; k++) {
        }
        if (k < cnt) {
            if (rec[i].rssi > list[k].rssi) {
                list[k].rssi = rec[i].rssi;
            }
            continue;
        }
        if (cnt < SCAN_CACHE_MAX) {
            strlcpy(list[cnt].ssid, ssid, sizeof(list[cnt].ssid));
            list[cnt].rssi = rec[i].rssi;
            cnt++;
        }
    }
    free(rec);
    /* strongest first */
    for (int i = 1; i < cnt; i++) {
        for (int j = i; j > 0 && list[j].rssi > list[j - 1].rssi; j--) {
            pdmx_net_ap_t t = list[j];
            list[j] = list[j - 1];
            list[j - 1] = t;
        }
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    memcpy(s_cache, list, sizeof(list[0]) * (size_t)cnt);
    s_cache_n = cnt;
    xSemaphoreGive(s_mutex);
}

/* Is the home network on its known channel? A scan of that one channel keeps the radio there, unlike a
 * connect attempt, which goes on through all channels when the network is missing there. */
static bool home_on_channel(void)
{
    wifi_scan_config_t sc = {
        .ssid = (uint8_t *)s_ssid,
        .channel = s_chan,
        .show_hidden = false,
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
        .scan_time.active = {.min = 50, .max = 120},
    };
    uint16_t n = 0;
    xSemaphoreTake(s_scan_mutex, portMAX_DELAY);
    bool ok = esp_wifi_scan_start(&sc, true) == ESP_OK && esp_wifi_scan_get_ap_num(&n) == ESP_OK;
    esp_wifi_clear_ap_list();
    xSemaphoreGive(s_scan_mutex);
    return ok && n > 0;
}

static esp_err_t scan_now(void)
{
    wifi_scan_config_t sc = {
        .show_hidden = false,
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
        .scan_time.active = {.min = 50, .max = 120},
    };
    xSemaphoreTake(s_scan_mutex, portMAX_DELAY);
    esp_err_t err = esp_wifi_scan_start(&sc, true);
    if (err == ESP_OK) {
        update_scan_cache();
    } else {
        ESP_LOGW(TAG, "scan failed: %s", esp_err_to_name(err));
    }
    xSemaphoreGive(s_scan_mutex);
    return err;
}

static void apply_new_creds(int64_t now)
{
    char ssid[PDMX_SSID_MAX + 1], pass[PDMX_PASS_MAX + 1];
    uint8_t chan;
    if (!pdmx_store_load_wifi(ssid, pass, &chan)) {
        return;
    }
    if (s_connected && strcmp(ssid, s_ssid) == 0 && strcmp(pass, s_pass) == 0) {
        ESP_LOGI(TAG, "already in this home network, nothing to do");   /* e.g. "Verbinden" twice */
        xSemaphoreTake(s_mutex, portMAX_DELAY);
        s_switching = false;
        s_gen++;
        xSemaphoreGive(s_mutex);
        return;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    strlcpy(s_ssid, ssid, sizeof(s_ssid));
    strlcpy(s_pass, pass, sizeof(s_pass));
    s_chan = chan;
    s_has_creds = true;
    s_connected = false;
    s_err = NULL;                              /* a new attempt: no old failure */
    s_switching = false;
    s_gen++;
    xSemaphoreGive(s_mutex);
    esp_wifi_disconnect();
    s_connecting = false;
    s_t_ap_off = 0;
    if (!s_ap_on) {
        s_t_fallback = now + FALLBACK_AFTER_US;
    }
    connect_sta(now);
}

/* ---------- state machine ---------- */

static void handle(net_event_t ev, int64_t now)
{
    switch (ev) {
    case EV_STA_START:
        if (s_has_creds) {
            connect_sta(now);
        }
        break;

    case EV_STA_DISCONNECTED:
        s_connecting = false;
        if (s_connected) {
            xSemaphoreTake(s_mutex, portMAX_DELAY);
            s_connected = false;
            s_gen++;
            xSemaphoreGive(s_mutex);
            s_t_fallback = now + FALLBACK_AFTER_US;
            s_t_ap_off = 0;
            s_t_retry = now + RETRY_FAST_US;
        }
        break;

    case EV_GOT_IP: {
        s_connecting = false;
        wifi_ap_record_t info;
        if (esp_wifi_sta_get_ap_info(&info) == ESP_OK && info.primary != s_chan) {
            s_chan = info.primary;
            pdmx_store_save_wifi_channel(s_chan);
        }
        xSemaphoreTake(s_mutex, portMAX_DELAY);
        s_connected = true;
        s_err = NULL;
        s_gen++;
        xSemaphoreGive(s_mutex);
        s_t_fallback = 0;
        s_t_ap_off = s_ap_on ? now + AP_GRACE_US : 0;
        ESP_LOGI(TAG, "in home network \"%s\" as %s, channel %d", s_ssid, s_sta_ip, s_chan);
        break;
    }

    case EV_NEW_CREDS:
        /* applied a moment later, so the web answer reaches the phone before the radio may switch channel */
        s_t_new_creds = now + NEW_CREDS_DELAY_US;
        break;

    case EV_SCAN_INITIAL:
        scan_now();
        break;

    case EV_AP_JOIN:
        s_t_full_scan = now + FULL_SCAN_US;       /* a phone just joined: no full search right away */
        break;
    }
}

static void check_deadlines(int64_t now)
{
    if (s_t_new_creds && now >= s_t_new_creds) {
        s_t_new_creds = 0;
        apply_new_creds(now);
    }
    if (s_connecting && now >= s_t_connect_end) {
        ESP_LOGW(TAG, "connect attempt timed out");
        esp_wifi_disconnect();
        s_connecting = false;
    }
    if (s_has_creds && !s_connected && !s_ap_on && s_t_fallback && now >= s_t_fallback) {
        ESP_LOGW(TAG, "home network not reachable, opening the own WLAN as well");
        set_ap(true);
        s_t_fallback = 0;
        s_t_full_scan = now + FULL_SCAN_US;
        scan_now();                            /* network list ready for the settings page */
        s_t_retry = now + RETRY_SLOW_US;
    }
    if (s_has_creds && !s_connected && !s_connecting && !s_t_new_creds && now >= s_t_retry) {
        if (s_ap_on) {
            retry_sta(now);
        } else {
            connect_sta(now);
        }
    }
    if (s_connected && s_ap_on && s_t_ap_off && now >= s_t_ap_off) {
        set_ap(false);
        s_t_ap_off = 0;
    }
}

static void net_task(void *arg)
{
    for (;;) {
        net_event_t ev;
        bool got = xQueueReceive(s_queue, &ev, pdMS_TO_TICKS(1000)) == pdTRUE;
        int64_t now = esp_timer_get_time();
        if (got) {
            handle(ev, now);
        }
        check_deadlines(now);
    }
}

/* ---------- public ---------- */

esp_err_t pdmx_net_start(void)
{
    s_mutex = xSemaphoreCreateMutex();
    s_scan_mutex = xSemaphoreCreateMutex();
    s_queue = xQueueCreate(16, sizeof(net_event_t));
    ESP_RETURN_ON_FALSE(s_mutex && s_scan_mutex && s_queue, ESP_ERR_NO_MEM, TAG, "alloc");

    s_has_creds = pdmx_store_load_wifi(s_ssid, s_pass, &s_chan);

    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop");
    s_sta = esp_netif_create_default_wifi_sta();
    s_ap = esp_netif_create_default_wifi_ap();
    esp_netif_set_hostname(s_sta, PDMX_NET_HOSTNAME);

    /* phones that support DHCP option 114 open the page without probing */
    static char portal_uri[] = "http://" PDMX_NET_AP_IP "/";
    esp_netif_dhcps_stop(s_ap);
    esp_netif_dhcps_option(s_ap, ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI, portal_uri, strlen(portal_uri));
    esp_netif_dhcps_start(s_ap);

    wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&wc), TAG, "wifi init");
    esp_wifi_set_storage(WIFI_STORAGE_RAM);   /* credentials live only in our own NVS keys */
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL), TAG, "events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL), TAG, "events");

    esp_wifi_set_mode(WIFI_MODE_STA);
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "wifi start");
    esp_wifi_set_ps(WIFI_PS_NONE);             /* mains powered: fastest response */

    if (!s_has_creds) {
        ESP_LOGI(TAG, "no home network stored");
        set_ap(true);
        post(EV_SCAN_INITIAL);
    } else {
        ESP_LOGI(TAG, "home network \"%s\" stored", s_ssid);
        s_t_fallback = esp_timer_get_time() + FALLBACK_BOOT_US;
    }
    pdmx_dns_start();

    ESP_RETURN_ON_ERROR(mdns_init(), TAG, "mdns");
    mdns_hostname_set(PDMX_NET_HOSTNAME);
    mdns_instance_name_set("Pocket DMX");
    mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);

    ESP_RETURN_ON_FALSE(xTaskCreate(net_task, "net", 4096, NULL, 5, NULL) == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    return ESP_OK;
}

uint32_t pdmx_net_generation(void)
{
    return s_gen;
}

void pdmx_net_get_status(pdmx_net_status_t *st)
{
    memset(st, 0, sizeof(*st));
    if (!s_mutex) {                            /* not started yet */
        st->state = PDMX_NET_CONNECTING;
        st->mode = "sta";
        return;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    bool connected = s_connected && !s_switching, ap = s_ap_on, creds = s_has_creds;
    st->err = connected ? NULL : s_err;
    strlcpy(st->ssid, creds ? s_ssid : "", sizeof(st->ssid));
    strlcpy(st->ip, connected ? s_sta_ip : PDMX_NET_AP_IP, sizeof(st->ip));
    xSemaphoreGive(s_mutex);

    if (connected) {
        st->state = PDMX_NET_CONNECTED;
        st->mode = "sta";
        wifi_ap_record_t info;
        if (esp_wifi_sta_get_ap_info(&info) == ESP_OK) {
            st->has_rssi = true;
            st->rssi = info.rssi;
        }
    } else if (!creds) {
        st->state = PDMX_NET_SETUP;
        st->mode = "ap";
    } else if (ap) {
        st->state = PDMX_NET_FALLBACK;
        st->mode = "apsta";
    } else {
        st->state = PDMX_NET_CONNECTING;
        st->mode = "sta";
    }
}

int pdmx_net_scan(bool fresh, pdmx_net_ap_t *out, int max)
{
    if (fresh) {
        scan_now();                            /* on failure the last result is returned */
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    int n = s_cache_n < max ? s_cache_n : max;
    memcpy(out, s_cache, sizeof(out[0]) * (size_t)n);
    xSemaphoreGive(s_mutex);
    return n;
}

esp_err_t pdmx_net_set_credentials(const char *ssid, const char *pass)
{
    esp_err_t err = pdmx_store_save_wifi(ssid, pass);
    if (err == ESP_OK) {
        /* from now on no old failure may be reported: the page waits for the result of these */
        xSemaphoreTake(s_mutex, portMAX_DELAY);
        s_creds_gen++;
        s_err = NULL;
        /* until they are applied, "connected" would describe the old data, not the new ones */
        s_switching = !(s_connected && strcmp(ssid, s_ssid) == 0 && strcmp(pass, s_pass) == 0);
        s_gen++;
        xSemaphoreGive(s_mutex);
        post(EV_NEW_CREDS);
    }
    return err;
}

bool pdmx_net_is_own_host(const char *host)
{
    char h[64];
    strlcpy(h, host, sizeof(h));
    char *colon = strchr(h, ':');
    if (colon) {
        *colon = '\0';                         /* drop the port */
    }
    /* also "pocket-dmx.<router domain>" (e.g. pocket-dmx.fritz.box), but only known local ones:
     * "pocket-dmx.<any domain>" could be a DNS-rebinding page */
    if (pdmx_host_name_ok(h, PDMX_NET_HOSTNAME) || strcmp(h, PDMX_NET_AP_IP) == 0) {
        return true;
    }
    if (!s_mutex) {
        return false;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    bool own = s_connected && strcmp(h, s_sta_ip) == 0;
    xSemaphoreGive(s_mutex);
    return own;
}
