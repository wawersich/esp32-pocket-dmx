#include "app.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"

static const char *TAG = "main";

static const char *reset_reason(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_POWERON:  return "power on";
    case ESP_RST_SW:       return "restart by software";
    case ESP_RST_PANIC:    return "crash (see core dump)";
    case ESP_RST_INT_WDT:  return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT:      return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_USB:      return "USB reset";
    default:               return "other";
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "esp32-pocket-dmx %s, reset reason: %s", esp_app_get_description()->version,
             reset_reason(esp_reset_reason()));
    esp_err_t err = app_start();
    if (err != ESP_OK) {
        /* no restart loop: a restart would not fix it and only interrupts the output */
        ESP_LOGE(TAG, "start failed: %s", esp_err_to_name(err));
    }
}
