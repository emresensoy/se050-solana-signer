// SteBriTra Solana signer firmware: line-based command console on native USB.
// Responses start with "OK " or "ERR "; any other line (ESP log, events) is informational.

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <inttypes.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "hal/usb_serial_jtag_ll.h"

#include "board.h"
#include "status_led.h"
#include "se050.h"
#include "display.h"
#include "button.h"
#include "ui.h"
#include "solana_tx.h"

#define FW_VERSION   "0.6.0"
#define LINE_MAX_LEN 4096
#define CONFIRM_TIMEOUT_MS 30000

static const char *TAG = "signer";

static i2c_master_bus_handle_t s_i2c_bus;
static bool s_display_ok;

static void show_ready(void)
{
    uint8_t pub[SE050_ED25519_PUBKEY_LEN];
    ui_ready(se050_get_pubkey(pub) == ESP_OK ? pub : NULL);
}

// Console input reads the USB Serial/JTAG RX FIFO directly. Neither IDF 6.1.1 path works here:
// the interrupt driver hangs in an interrupt storm at install, and the driverless VFS read in
// O_NONBLOCK mode always reports 0 bytes available. Polling the FIFO is lossless: the host is
// NAKed while the 64-byte FIFO is full. Output still goes through stdout (driverless VFS).
static size_t console_read(char *buf, size_t size)
{
    return usb_serial_jtag_ll_read_rxfifo((uint8_t *)buf, size);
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

static void hex_encode(char *out, const uint8_t *in, size_t len)
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < len; i++) {
        out[2 * i] = digits[in[i] >> 4];
        out[2 * i + 1] = digits[in[i] & 0x0f];
    }
    out[2 * len] = '\0';
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Decode hex into out; returns the byte count, or -1 on bad input or when it does not fit.
static int hex_decode(uint8_t *out, size_t out_size, const char *hex)
{
    size_t len = strlen(hex);
    if (len % 2 != 0 || len / 2 > out_size) {
        return -1;
    }
    for (size_t i = 0; i < len / 2; i++) {
        int hi = hex_nibble(hex[2 * i]);
        int lo = hex_nibble(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            return -1;
        }
        out[i] = (uint8_t)(hi << 4 | lo);
    }
    return (int)(len / 2);
}

static void cmd_info(void)
{
    se050_info_t info;
    if (se050_get_info(&info) != ESP_OK) {
        reply("ERR se050 not available");
        return;
    }
    char uid[2 * SE050_UID_LEN + 1];
    hex_encode(uid, info.uid, sizeof(info.uid));
    reply("OK applet=%u.%u.%u config=%02x%02x securebox=%02x%02x uid=%s", info.version[0], info.version[1],
          info.version[2], info.version[3], info.version[4], info.version[5], info.version[6], uid);
}

static void cmd_keygen(void)
{
    bool created = false;
    esp_err_t err = se050_keygen(&created);
    if (err == ESP_ERR_INVALID_RESPONSE) {
        status_led_set(STATUS_ERROR);
        reply("ERR object 0x%08" PRIx32 " exists but is not an Ed25519 key pair", (uint32_t)SE050_SIGNER_KEY_ID);
        return;
    }
    if (err != ESP_OK) {
        status_led_set(STATUS_ERROR);
        reply("ERR keygen failed");
        return;
    }
    status_led_set(STATUS_READY);
    show_ready();
    reply("OK %s 0x%08" PRIx32, created ? "created" : "exists", (uint32_t)SE050_SIGNER_KEY_ID);
}

static void cmd_pubkey(void)
{
    uint8_t pub[SE050_ED25519_PUBKEY_LEN];
    esp_err_t err = se050_get_pubkey(pub);
    if (err == ESP_ERR_NOT_FOUND) {
        reply("ERR no key, run KEYGEN");
        return;
    }
    if (err != ESP_OK) {
        status_led_set(STATUS_ERROR);
        reply("ERR pubkey read failed");
        return;
    }
    char hex[2 * SE050_ED25519_PUBKEY_LEN + 1];
    hex_encode(hex, pub, sizeof(pub));
    reply("OK %s", hex);
}

static void cmd_sign(const char *arg)
{
    static uint8_t msg[SE050_EDDSA_MAX_MSG_LEN];
    if (!arg || !*arg) {
        reply("ERR usage: SIGN <hex message>");
        return;
    }
    if (strlen(arg) > 2 * sizeof(msg)) {
        reply("ERR message longer than %d bytes", SE050_EDDSA_MAX_MSG_LEN);
        return;
    }
    int len = hex_decode(msg, sizeof(msg), arg);
    if (len <= 0) {
        reply("ERR bad hex");
        return;
    }

    // Nothing is signed that the user has not seen and approved on the device.
    if (!s_display_ok) {
        reply("ERR display not available, refusing to sign");
        return;
    }
    uint8_t pub[SE050_ED25519_PUBKEY_LEN];
    esp_err_t err = se050_get_pubkey(pub);
    if (err != ESP_OK) {
        reply(err == ESP_ERR_NOT_FOUND ? "ERR no key, run KEYGEN" : "ERR pubkey read failed");
        return;
    }
    // Only messages the firmware can show in full are signed.
    solana_tx_t tx;
    const char *why = solana_tx_decode(msg, (size_t)len, pub, &tx);
    if (why) {
        status_led_set(STATUS_ERROR);
        ui_rejected(why);
        reply("ERR unsupported message: %s", why);
        return;
    }

    status_led_set(STATUS_BUSY);
    ui_confirm_sol(tx.lamports, tx.to);
    button_flush();
    button_event_t ev = button_wait(pdMS_TO_TICKS(CONFIRM_TIMEOUT_MS));
    if (ev != BUTTON_SHORT) {
        const bool timeout = (ev == BUTTON_NONE);
        status_led_set(STATUS_ERROR);
        ui_rejected(timeout ? "Timeout" : "By user");
        reply(timeout ? "ERR not approved within 30 s" : "ERR rejected on the device");
        return;
    }

    uint8_t sig[SE050_ED25519_SIG_LEN];
    err = se050_sign(msg, (size_t)len, sig);
    if (err != ESP_OK) {
        status_led_set(STATUS_ERROR);
        ui_error(err == ESP_ERR_NOT_FOUND ? "No key, run KEYGEN" : "SE050 sign failed");
        reply(err == ESP_ERR_NOT_FOUND ? "ERR no key, run KEYGEN" : "ERR sign failed");
        return;
    }
    status_led_set(STATUS_OK);
    ui_signed();
    char hex[2 * SE050_ED25519_SIG_LEN + 1];
    hex_encode(hex, sig, sizeof(sig));
    reply("OK %s", hex);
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
    } else if (strcmp(cmd, "INFO") == 0) {
        cmd_info();
    } else if (strcmp(cmd, "KEYGEN") == 0) {
        cmd_keygen();
    } else if (strcmp(cmd, "PUBKEY") == 0) {
        cmd_pubkey();
    } else if (strcmp(cmd, "SIGN") == 0) {
        cmd_sign(arg);
    } else if (strcmp(cmd, "I2CSCAN") == 0) {
        cmd_i2cscan();
    } else if (strcmp(cmd, "HELP") == 0) {
        reply("OK PING VERSION INFO KEYGEN PUBKEY SIGN I2CSCAN HELP");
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
        char buf[64];
        size_t n = console_read(buf, sizeof(buf));
        if (n == 0) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        for (size_t i = 0; i < n; i++) {
            char c = buf[i];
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
                line[len++] = c;
            } else {
                overflow = true;
            }
        }
    }
}

void app_main(void)
{
    if (status_led_init() != ESP_OK) {
        ESP_LOGE(TAG, "status LED init failed");
    }
    if (i2c_init() != ESP_OK) {
        ESP_LOGE(TAG, "I2C init failed");
        status_led_set(STATUS_ERROR);
    } else if (se050_open(s_i2c_bus, BOARD_SE050_I2C_ADDR) != ESP_OK) {
        ESP_LOGE(TAG, "SE050 session open failed");
        status_led_set(STATUS_ERROR);
    } else {
        status_led_set(STATUS_READY);
    }

    s_display_ok = (display_init() == ESP_OK);
    if (s_display_ok) {
        show_ready();
    } else {
        ESP_LOGE(TAG, "display init failed: SIGN is disabled");
    }
    button_init();

    printf("stebritra-signer " FW_VERSION " ready\n");
    fflush(stdout);
    console_loop();
}
