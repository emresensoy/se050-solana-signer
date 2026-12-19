#include "status_led.h"

#include "board.h"
#include "led_strip.h"

#define LED_LEVEL 40  // 0-255, keeps the LED readable without glare

static led_strip_handle_t s_strip;

esp_err_t status_led_init(void)
{
    const led_strip_config_t strip_cfg = {
        .strip_gpio_num = BOARD_LED_DIN,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };
    const led_strip_rmt_config_t rmt_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,
    };
    esp_err_t err = led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s_strip);
    if (err == ESP_OK) {
        status_led_set(STATUS_OFF);
    }
    return err;
}

void status_led_set(status_t status)
{
    if (!s_strip) {
        return;
    }
    uint8_t r = 0, g = 0, b = 0;
    switch (status) {
    case STATUS_READY: b = LED_LEVEL; break;
    case STATUS_BUSY:  r = LED_LEVEL; g = LED_LEVEL * 3 / 4; break;
    case STATUS_OK:    g = LED_LEVEL; break;
    case STATUS_ERROR: r = LED_LEVEL; break;
    case STATUS_OFF:   break;
    }
    led_strip_set_pixel(s_strip, 0, r, g, b);
    led_strip_refresh(s_strip);
}
