#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "fonts/font.h"

// ST7735 1.8" 128x160 TFT on header J11, portrait (the orientation the other EserLink firmwares
// use). Drawing goes to a RAM frame buffer; display_flush() sends it to the panel.
#define DISPLAY_W 128
#define DISPLAY_H 160

// RGB565
#define COLOR_BLACK  0x0000
#define COLOR_WHITE  0xFFFF
#define COLOR_RED    0xF800
#define COLOR_GREEN  0x07E0
#define COLOR_BLUE   0x001F
#define COLOR_YELLOW 0xFFE0
#define COLOR_GREY   0x8410
#define COLOR_ORANGE 0xFD20

esp_err_t display_init(void);
void display_fill(uint16_t color);
void display_rect(int x, int y, int w, int h, uint16_t color);
// Draw text clipped to the screen; returns the x after the last glyph.
int display_text(int x, int y, const char *text, const font_t *font, uint16_t fg, uint16_t bg);
void display_flush(void);
