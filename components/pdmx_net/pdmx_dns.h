#pragma once

#define PDMX_DNS_ANSWER_IP "192.168.4.1"

/* Start the captive-portal DNS server once; it keeps running (harmless without the setup WLAN). */
void pdmx_dns_start(void);
