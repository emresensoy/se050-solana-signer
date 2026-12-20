#include "display.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_log.h"

#include "board.h"

// Settings verified for this panel on the EserLink board (in an earlier ESP-IDF project for this board):
// controller memory is 132 x 162, the visible 128 x 160 starts at column 2, row 1; MADCTL 0x00
// (portrait, RGB order); no inversion; SPI mode 0 at 16 MHz.
#define ST7735_MADCTL   0x00
#define ST7735_X_OFFSET 2
#define ST7735_Y_OFFSET 1
#define ST7735_GRAM_W   132
#define ST7735_GRAM_H   162
#define ST7735_SPI_HZ   (16 * 1000 * 1000)

static const char *TAG = "display";

static esp_lcd_panel_io_handle_t s_io;
static SemaphoreHandle_t s_flush_done;
// Big-endian RGB565, as the panel expects it on the wire.
static uint16_t s_fb[DISPLAY_W * DISPLAY_H];

static inline uint16_t swap16(uint16_t c)
{
    return (uint16_t)(c << 8 | c >> 8);
}

static bool on_color_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *data, void *ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_flush_done, &woken);
    return woken == pdTRUE;
}

static void cmd(uint8_t c, const uint8_t *params, size_t len)
{
    esp_lcd_panel_io_tx_param(s_io, c, params, len);
}

#define CMD(c, ...)                                     \
    do {                                                \
        static const uint8_t p_[] = {__VA_ARGS__};      \
        cmd((c), p_, sizeof(p_));                       \
    } while (0)

static void set_window(int x0, int y0, int x1, int y1)
{
    const uint8_t ca[] = {0, (uint8_t)x0, 0, (uint8_t)x1};
    const uint8_t ra[] = {0, (uint8_t)y0, 0, (uint8_t)y1};
    cmd(0x2A, ca, sizeof(ca));  // CASET
    cmd(0x2B, ra, sizeof(ra));  // RASET
}

// Stream len bytes of pixel data; the first chunk carries RAMWR, the rest continue the write.
static void write_pixels(const void *data, size_t len, bool first)
{
    esp_lcd_panel_io_tx_color(s_io, first ? 0x2C : -1, data, len);
    xSemaphoreTake(s_flush_done, pdMS_TO_TICKS(500));
}

static void st7735_init(void)
{
    cmd(0x01, NULL, 0);  // SWRESET
    vTaskDelay(pdMS_TO_TICKS(150));
    cmd(0x11, NULL, 0);  // SLPOUT
    vTaskDelay(pdMS_TO_TICKS(150));
    CMD(0x3A, 0x05);           // COLMOD 16 bit
    CMD(0x36, ST7735_MADCTL);  // MADCTL
    cmd(0x20, NULL, 0);        // INVOFF
    cmd(0x13, NULL, 0);        // NORON
    cmd(0x29, NULL, 0);        // DISPON
    vTaskDelay(pdMS_TO_TICKS(20));

    // Clear the whole controller memory, also the columns and rows outside the visible area.
    memset(s_fb, 0, sizeof(s_fb));
    set_window(0, 0, ST7735_GRAM_W - 1, ST7735_GRAM_H - 1);
    size_t left = ST7735_GRAM_W * ST7735_GRAM_H * 2;
    for (bool first = true; left > 0; first = false) {
        size_t n = left < sizeof(s_fb) ? left : sizeof(s_fb);
        write_pixels(s_fb, n, first);
        left -= n;
    }
}

esp_err_t display_init(void)
{
    s_flush_done = xSemaphoreCreateBinary();
    if (!s_flush_done) {
        return ESP_ERR_NO_MEM;
    }

    const gpio_config_t out = {
        .pin_bit_mask = 1ULL << BOARD_TFT_RST | 1ULL << BOARD_TFT_BL,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&out);
    gpio_set_level(BOARD_TFT_BL, 0);

    // The bus is shared with the LoRa radio (its NSS has a pull-up and stays deselected).
    const spi_bus_config_t bus = {
        .mosi_io_num = BOARD_SPI_MOSI,
        .miso_io_num = BOARD_SPI_MISO,
        .sclk_io_num = BOARD_SPI_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = sizeof(s_fb),
    };
    esp_err_t err = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        return err;
    }
    const esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = BOARD_TFT_CS,
        .dc_gpio_num = BOARD_TFT_DC,
        .spi_mode = 0,
        .pclk_hz = ST7735_SPI_HZ,
        .trans_queue_depth = 4,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .on_color_trans_done = on_color_done,
    };
    err = esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_cfg, &s_io);
    if (err != ESP_OK) {
        return err;
    }

    gpio_set_level(BOARD_TFT_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(BOARD_TFT_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));
    st7735_init();

    gpio_set_level(BOARD_TFT_BL, 1);  // R32 -> Q3 -> Q4: high turns the backlight on
    ESP_LOGI(TAG, "ST7735 %dx%d ready", DISPLAY_W, DISPLAY_H);
    return ESP_OK;
}

void display_rect(int x, int y, int w, int h, uint16_t color)
{
    const uint16_t c = swap16(color);
    for (int yy = y < 0 ? 0 : y; yy < y + h && yy < DISPLAY_H; yy++) {
        for (int xx = x < 0 ? 0 : x; xx < x + w && xx < DISPLAY_W; xx++) {
            s_fb[yy * DISPLAY_W + xx] = c;
        }
    }
}

void display_fill(uint16_t color)
{
    display_rect(0, 0, DISPLAY_W, DISPLAY_H, color);
}

int display_text(int x, int y, const char *text, const font_t *font, uint16_t fg, uint16_t bg)
{
    const uint16_t f = swap16(fg), b = swap16(bg);
    for (; *text; text++, x += font->width) {
        unsigned char ch = (unsigned char)*text;
        if (ch < 0x20 || ch > 0x7E) {
            ch = '?';
        }
        const uint8_t *glyph = font->bits + (size_t)(ch - 0x20) * font->height * font->row_bytes;
        for (int row = 0; row < font->height; row++) {
            int py = y + row;
            if (py < 0 || py >= DISPLAY_H) {
                continue;
            }
            for (int col = 0; col < font->width; col++) {
                int px = x + col;
                if (px < 0 || px >= DISPLAY_W) {
                    continue;
                }
                bool on = glyph[row * font->row_bytes + col / 8] & (0x80 >> (col % 8));
                s_fb[py * DISPLAY_W + px] = on ? f : b;
            }
        }
    }
    return x;
}

void display_flush(void)
{
    if (!s_io) {
        return;
    }
    set_window(ST7735_X_OFFSET, ST7735_Y_OFFSET, ST7735_X_OFFSET + DISPLAY_W - 1, ST7735_Y_OFFSET + DISPLAY_H - 1);
    write_pixels(s_fb, sizeof(s_fb), true);
}
