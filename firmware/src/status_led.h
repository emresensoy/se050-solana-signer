#pragma once

#include "esp_err.h"

typedef enum {
    STATUS_OFF,
    STATUS_READY,   // blue
    STATUS_BUSY,    // yellow (signing)
    STATUS_OK,      // green
    STATUS_ERROR,   // red
} status_t;

esp_err_t status_led_init(void);
void status_led_set(status_t status);
