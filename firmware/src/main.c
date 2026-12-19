// SteBriTra Solana signer firmware: line-based command console on native USB.
// Responses start with "OK " or "ERR "; any other line (ESP log, events) is informational.

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_log.h"

#include "board.h"
#include "status_led.h"

#define FW_VERSION   "0.1.0"
#define LINE_MAX_LEN 4096
#define I2C_FREQ_HZ  400000

static const char *TAG = "signer";

static i2c_master_bus_handle_t s_i2c_bus;

static void console_init(void)
{
    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    cfg.rx_buffer_size = 1024;
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&cfg));
    usb_serial_jtag_vfs_use_driver();  // blocking stdin/stdout through the driver
    setvbuf(stdin, NULL, _IONBF, 0);
}

static esp_err_t i2c_init(void)
{
    const i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = BOARD_I2C_SDA,
        .scl_io_num = BOARD_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = false,  // R9/R10 4.7k on board
    };
    return i2c_new_master_bus(&cfg, &s_i2c_bus);
}

static void button_task(void *arg)
{
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << BOARD_USER_BTN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,  // R7 10k on board
    };
    gpio_config(&io);
    int last = 1;
    for (;;) {
        int level = gpio_get_level(BOARD_USER_BTN);
        if (level != last) {
            last = level;
            printf("EVT BTN %s\n", level ? "UP" : "DOWN");
            fflush(stdout);
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

static void reply(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void reply(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    fflush(stdout);
}

static void cmd_i2cscan(void)
{
    char found[128] = "";
    size_t len = 0;
    for (uint16_t addr = 0x08; addr < 0x78; addr++) {
        if (i2c_master_probe(s_i2c_bus, addr, 20) == ESP_OK && len < sizeof(found) - 6) {
            len += snprintf(found + len, sizeof(found) - len, " 0x%02X", addr);
        }
    }
    reply("OK I2C%s", len ? found : " none");
}

static void handle_line(char *line)
{
    char *cmd = line;
    char *arg = strchr(line, ' ');
    if (arg) {
        *arg++ = '\0';
    }
    for (char *p = cmd; *p; p++) {
        *p = (char)toupper((unsigned char)*p);
    }

    if (strcmp(cmd, "PING") == 0) {
        reply("OK PONG");
    } else if (strcmp(cmd, "VERSION") == 0) {
        reply("OK stebritra-signer " FW_VERSION);
    } else if (strcmp(cmd, "I2CSCAN") == 0) {
        cmd_i2cscan();
    } else if (strcmp(cmd, "HELP") == 0) {
        reply("OK PING VERSION I2CSCAN HELP");
    } else {
        reply("ERR unknown command");
    }
}

static void console_loop(void)
{
    static char line[LINE_MAX_LEN];
    size_t len = 0;
    bool overflow = false;
    for (;;) {
        int c = getchar();
        if (c == EOF) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        if (c == '\r' || c == '\n') {
            if (overflow) {
                reply("ERR line too long");
            } else if (len > 0) {
                line[len] = '\0';
                handle_line(line);
            }
            len = 0;
            overflow = false;
        } else if (len < sizeof(line) - 1) {
            line[len++] = (char)c;
        } else {
            overflow = true;
        }
    }
}

void app_main(void)
{
    console_init();

    if (status_led_init() != ESP_OK) {
        ESP_LOGE(TAG, "status LED init failed");
    }
    if (i2c_init() != ESP_OK) {
        ESP_LOGE(TAG, "I2C init failed");
        status_led_set(STATUS_ERROR);
    } else {
        status_led_set(STATUS_READY);
    }

    xTaskCreate(button_task, "btn", 2048, NULL, 5, NULL);

    printf("stebritra-signer " FW_VERSION " ready\n");
    fflush(stdout);
    console_loop();
}
