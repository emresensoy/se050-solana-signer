#pragma once

#include <stdint.h>
#include "driver/i2c_master.h"

// Give the Plug&Trust platform layer the I2C bus and 7-bit address of the SE05x.
// Call once before sss_session_open().
void se05x_port_init(i2c_master_bus_handle_t bus, uint8_t addr);
