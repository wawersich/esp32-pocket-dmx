/*
 * Minimal DNS server for the captive portal: every A query is answered with the
 * node's setup-WLAN address, other query types get an empty answer.
 * Pattern from the ESP-IDF example protocols/http_server/captive_portal.
 */
#include "pdmx_dns.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"

#define DNS_PORT     53
#define DNS_MAX_LEN  512
#define QTYPE_A      1
#define QCLASS_IN    1

static const char *TAG = "dns";

static int build_answer(const uint8_t *q, int len, uint8_t *out, uint32_t ip)
{
    if (len < 12 || (q[2] & 0x80) || (q[2] & 0x78)) {
        return -1;                         /* too short, a response, or not a standard query */
    }
    if (((q[4] << 8) | q[5]) < 1) {
        return -1;                         /* no question */
    }
    /* walk the first question's name */
    int p = 12;
    while (p < len && q[p] != 0) {
        if ((q[p] & 0xC0) != 0) {
            return -1;                     /* no compression expected in a question */
        }
        p += q[p] + 1;
    }
    p++;                                   /* zero label */
    if (p + 4 > len) {
        return -1;
    }
    uint16_t qtype = (uint16_t)((q[p] << 8) | q[p + 1]);
    uint16_t qclass = (uint16_t)((q[p + 2] << 8) | q[p + 3]);
    p += 4;

    memcpy(out, q, (size_t)p);             /* header + first question only */
    bool answer = qtype == QTYPE_A && qclass == QCLASS_IN;
    out[2] = 0x84 | (q[2] & 0x01);         /* response, authoritative, keep RD */
    out[3] = 0x00;                         /* no error */
    out[4] = 0;
    out[5] = 1;                            /* one question */
    out[6] = 0;
    out[7] = answer ? 1 : 0;
    memset(&out[8], 0, 4);                 /* no authority / additional records */
    if (!answer) {
        return p;
    }
    const uint8_t rr[] = {
        0xC0, 0x0C,                        /* name: pointer to the question */
        0x00, QTYPE_A, 0x00, QCLASS_IN,
        0x00, 0x00, 0x00, 0x3C,            /* TTL 60 s */
        0x00, 0x04,
    };
    memcpy(&out[p], rr, sizeof(rr));
    p += sizeof(rr);
    memcpy(&out[p], &ip, 4);               /* already in network byte order */
    return p + 4;
}

static void dns_task(void *arg)
{
    uint32_t ip = inet_addr(PDMX_DNS_ANSWER_IP);
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "socket failed");
        vTaskDelete(NULL);
        return;
    }
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(DNS_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind failed");
        close(sock);
        vTaskDelete(NULL);
        return;
    }
    static uint8_t rx[DNS_MAX_LEN], tx[DNS_MAX_LEN + 16];
    for (;;) {
        struct sockaddr_in from;
        socklen_t fl = sizeof(from);
        int n = recvfrom(sock, rx, sizeof(rx), 0, (struct sockaddr *)&from, &fl);
        if (n <= 0) {
            continue;
        }
        if ((ntohl(from.sin_addr.s_addr) & 0xFFFFFF00) != (ntohl(ip) & 0xFFFFFF00)) {
            continue;                      /* only devices in the setup WLAN get answers */
        }
        int m = build_answer(rx, n, tx, ip);
        if (m > 0) {
            sendto(sock, tx, (size_t)m, 0, (struct sockaddr *)&from, fl);
        }
    }
}

void pdmx_dns_start(void)
{
    static bool started;
    if (!started) {
        started = xTaskCreate(dns_task, "dns", 3072, NULL, 4, NULL) == pdPASS;
    }
}
