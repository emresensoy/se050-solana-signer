#pragma once

#include <stdint.h>

// Fixed-width bitmap font covering ASCII 0x20..0x7E, MSB first, row_bytes per row.
typedef struct {
    uint8_t width;
    uint8_t height;
    uint8_t row_bytes;
    const uint8_t *bits;
} font_t;

extern const font_t font_small;  // 6x12
extern const font_t font_large;  // 8x16 bold
