#include "ui.h"

#include <stdio.h>
#include <string.h>

#include "display.h"

#define HEADER_H 22
#define LINE_H   13  // small font is 12 px high
#define COLS     (DISPLAY_W / 6)

static void header(const char *title, uint16_t bg, uint16_t fg)
{
    display_fill(COLOR_BLACK);
    display_rect(0, 0, DISPLAY_W, HEADER_H, bg);
    int w = (int)strlen(title) * font_large.width;
    display_text((DISPLAY_W - w) / 2, (HEADER_H - font_large.height) / 2, title, &font_large, fg, bg);
}

static void text(int y, const char *s, uint16_t color)
{
    display_text(2, y, s, &font_small, color, COLOR_BLACK);
}

static void text_center(int y, const char *s, uint16_t color)
{
    int w = (int)strlen(s) * font_small.width;
    display_text((DISPLAY_W - w) / 2, y, s, &font_small, color, COLOR_BLACK);
}

// Print s over as many lines as needed; returns the y below the last line.
static int text_wrap(int y, const char *s, uint16_t color)
{
    char line[COLS + 1];
    for (size_t off = 0, len = strlen(s); off < len; off += COLS, y += LINE_H) {
        size_t n = len - off < COLS ? len - off : COLS;
        memcpy(line, s + off, n);
        line[n] = '\0';
        text(y, line, color);
    }
    return y;
}

void base58_encode32(char *out, const uint8_t in[32])
{
    static const char alphabet[] = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
    uint8_t digits[45] = {0};  // base58 digits, least significant first
    size_t ndigits = 0;
    for (size_t i = 0; i < 32; i++) {
        unsigned carry = in[i];
        for (size_t j = 0; j < ndigits; j++) {
            carry += (unsigned)digits[j] << 8;
            digits[j] = carry % 58;
            carry /= 58;
        }
        while (carry) {
            digits[ndigits++] = carry % 58;
            carry /= 58;
        }
    }
    size_t n = 0;
    for (size_t i = 0; i < 32 && in[i] == 0; i++) {
        out[n++] = '1';
    }
    while (ndigits) {
        out[n++] = alphabet[digits[--ndigits]];
    }
    out[n] = '\0';
}

void ui_ready(const uint8_t *pubkey)
{
    header("SE050 Signer", COLOR_BLUE, COLOR_WHITE);
    text_center(28, "Solana signer", COLOR_WHITE);
    text_center(42, "NXP SE050 Ed25519", COLOR_GREY);
    if (pubkey) {
        char addr[45];
        base58_encode32(addr, pubkey);
        text(66, "Address", COLOR_GREY);
        text_wrap(80, addr, COLOR_WHITE);
    } else {
        text_center(72, "No key yet", COLOR_YELLOW);
        text_center(86, "run KEYGEN", COLOR_YELLOW);
    }
    text_center(DISPLAY_H - 2 * LINE_H, "devnet", COLOR_ORANGE);
    text_center(DISPLAY_H - LINE_H, "ready", COLOR_GREEN);
    display_flush();
}

// Fixed-point amount without trailing zeros, e.g. 1500000000 with 9 decimals -> "1.5".
static void format_amount(char *out, size_t size, uint64_t units, int decimals)
{
    uint64_t scale = 1;
    for (int i = 0; i < decimals; i++) {
        scale *= 10;
    }
    uint64_t whole = units / scale, frac = units % scale;
    int n = snprintf(out, size, "%llu", (unsigned long long)whole);
    if (frac && n > 0 && (size_t)n < size) {
        char digits[24];
        snprintf(digits, sizeof(digits), "%0*llu", decimals, (unsigned long long)frac);
        for (int i = decimals - 1; i > 0 && digits[i] == '0'; i--) {
            digits[i] = '\0';
        }
        snprintf(out + n, size - (size_t)n, ".%s", digits);
    }
}

static void footer(void)
{
    text(DISPLAY_H - 2 * LINE_H, "Press: SIGN", COLOR_GREEN);
    text(DISPLAY_H - LINE_H, "Hold 2s: REJECT", COLOR_RED);
}

void ui_confirm_transfer(const solana_tx_t *tx)
{
    char amount[32], addr[45], buf[24];
    format_amount(amount, sizeof(amount), tx->amount, tx->decimals);
    base58_encode32(addr, tx->to);

    snprintf(buf, sizeof(buf), "SEND %s?", tx->symbol);
    header(buf, COLOR_YELLOW, COLOR_BLACK);
    snprintf(buf, sizeof(buf), "Amount (%s)", tx->symbol);
    text(26, buf, COLOR_GREY);
    const font_t *f = strlen(amount) * font_large.width <= DISPLAY_W - 2 ? &font_large : &font_small;
    display_text(2, 39, amount, f, COLOR_WHITE, COLOR_BLACK);
    text(62, "To", COLOR_GREY);
    int y = text_wrap(75, addr, COLOR_WHITE);
    if (tx->kind == SOLANA_TX_TOKEN_TRANSFER) {
        // CreateIdempotent: the board pays the token account rent if the recipient has none.
        text(y, "+rent if no account", COLOR_GREY);
    }
    footer();
    display_flush();
}

void ui_signed(void)
{
    header("SIGNED", COLOR_GREEN, COLOR_BLACK);
    text_center(40, "Signature sent", COLOR_WHITE);
    text_center(54, "to the host", COLOR_WHITE);
    display_flush();
}

void ui_rejected(const char *reason)
{
    header("REJECTED", COLOR_RED, COLOR_WHITE);
    text_center(40, reason, COLOR_WHITE);
    text_center(54, "Nothing signed", COLOR_WHITE);
    display_flush();
}

void ui_error(const char *what)
{
    header("ERROR", COLOR_RED, COLOR_WHITE);
    text_wrap(40, what, COLOR_WHITE);
    display_flush();
}
