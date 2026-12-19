# EserLink Core Board v1.0 – pin map used by the signer

Traced from `ESER_PCB.kicad_sch` (rev 1.0, 2026-11-15) to U1 ESP32-S3-WROOM-1-N16R8.

| Function        | GPIO | Module pin | Net / parts                                        |
|-----------------|------|-----------|----------------------------------------------------|
| I2C SDA         | 8    | U1.12     | `I2C_SDA` → SE050 U5.9, J5.4, 4.7k R9 to 3V3       |
| I2C SCL         | 9    | U1.17     | `I2C_SCL` → SE050 U5.10, J5.3, 4.7k R10 to 3V3     |
| Status LED DIN  | 7    | U1.7      | `STATUS_LED` → R8 100R → `LED_DIN` → WS2812B D5.4  |
| USER button     | 6    | U1.6      | `USER_BTN`, SW3 to GND, 10k R7 pull-up, 100nF C13  |
| TFT CS          | 39   | U1.32     | `TFT_CS` → J11.3, 10k R31 pull-up                  |
| TFT DC          | 38   | U1.31     | `TFT_DC` → J11.5                                   |
| TFT RESET       | 41   | U1.34     | `TFT_RST` → J11.4                                  |
| TFT backlight   | 40   | U1.33     | `TFT_BL` → R32 → Q3 → Q4 P-MOS → R35 → J11.8       |
| SPI MOSI        | 11   | U1.19     | `SPI_MOSI` → J11.6, LoRa U6.14                     |
| SPI SCK         | 12   | U1.20     | `SPI_SCK` → J11.7, LoRa U6.12                      |
| SPI MISO        | 13   | U1.21     | `SPI_MISO` → LoRa U6.13 only                       |
| USB D- / D+     | 19/20| U1.13/14  | 22R R3/R4 → USB-C J2, ESD U3                       |

Notes
- SE050C1 (U5, SE050C1HQ1/Z01SCZ): 7-bit I2C address 0x48. ENA (U5.11) and RST_N (U5.14) are tied
  to +3V3, so the firmware cannot hard-reset the secure element; recovery is a power cycle.
- WS2812B VDD is +5V_LED through a 1N4148W (D6), so 3.3 V data meets VIH.
- GPIO35/36/37 belong to the octal PSRAM and are not used.
