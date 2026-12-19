#pragma once

#include <stddef.h>
#include <stdint.h>

// Screens on the ST7735. pubkey == NULL means no signer key exists yet.
void ui_ready(const uint8_t *pubkey);
// Approval screen for a message the firmware cannot decode: length and SHA-256 prefix.
void ui_confirm_raw(size_t len, const uint8_t sha256[32]);
void ui_signed(void);
void ui_rejected(const char *reason);
void ui_error(const char *what);

// Base58 (Bitcoin alphabet) of a 32-byte key, as Solana prints addresses. out needs 45 bytes.
void base58_encode32(char *out, const uint8_t in[32]);
