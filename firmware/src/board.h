// EserLink Core Board v1.0 pin map.
// Source: ESER_PCB.kicad_sch (rev 1.0, 2026-11-15), nets traced to U1 ESP32-S3-WROOM-1.
// GPIO35/36/37 are used by the octal PSRAM inside the N16R8 module: never touch them.
#pragma once

#include "driver/gpio.h"

// I2C bus: SE050C1 (U5) + J5 I2C header, 4.7k pull-ups (R9/R10) to +3V3
#define BOARD_I2C_SDA        GPIO_NUM_8   // U1.12 IO8  -> U5.9  I2C_SDA
#define BOARD_I2C_SCL        GPIO_NUM_9   // U1.17 IO9  -> U5.10 I2C_SCL
#define BOARD_SE050_I2C_ADDR 0x48         // SE050C1 default 7-bit address
// SE050 ENA (U5.11) and RST_N (U5.14) are tied to +3V3: no GPIO reset/enable line.

// WS2812B status LED (D5), data through R8 100R, VDD from +5V_LED via D6
#define BOARD_LED_DIN        GPIO_NUM_7   // U1.7 IO7 STATUS_LED -> R8 -> D5.4 DIN

// USER button (SW3), active low, 10k pull-up (R7) + 100nF (C13)
#define BOARD_USER_BTN       GPIO_NUM_6   // U1.6 IO6

// SPI TFT header J11 (shared SPI bus with LoRa U6)
#define BOARD_SPI_MOSI       GPIO_NUM_11  // U1.19 IO11
#define BOARD_SPI_SCK        GPIO_NUM_12  // U1.20 IO12
#define BOARD_SPI_MISO       GPIO_NUM_13  // U1.21 IO13 (LoRa only, not on J11)
#define BOARD_TFT_CS         GPIO_NUM_39  // U1.32 IO39, 10k pull-up R31
#define BOARD_TFT_DC         GPIO_NUM_38  // U1.31 IO38
#define BOARD_TFT_RST        GPIO_NUM_41  // U1.34 IO41
#define BOARD_TFT_BL         GPIO_NUM_40  // U1.33 IO40 -> Q3 -> Q4 high-side switch

// Native USB (USB Serial/JTAG console): IO19 = USB_D-, IO20 = USB_D+ (22R R3/R4)
