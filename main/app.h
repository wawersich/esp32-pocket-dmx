/* Application: owns the light state and connects DMX, storage, network and web. */
#pragma once

#include "esp_err.h"

/* Start everything; called once from app_main. */
esp_err_t app_start(void);
