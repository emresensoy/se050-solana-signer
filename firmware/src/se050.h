#pragma once

#include <stddef.h>
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

#define SE050_UID_LEN     18
#define SE050_VERSION_LEN 7

typedef struct {
    uint8_t version[SE050_VERSION_LEN];  // major, minor, patch, applet config (2), secure box (2)
    uint8_t uid[SE050_UID_LEN];
} se050_info_t;

// Open a plain T=1oI2C session to the SE050 on the given bus.
esp_err_t se050_open(i2c_master_bus_handle_t bus, uint8_t addr);
esp_err_t se050_get_info(se050_info_t *info);
