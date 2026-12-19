#pragma once

#include <stddef.h>
#include <stdint.h>

// Decoder for the Solana transaction messages the signer agrees to sign. Anything that does not
// match one of the known shapes exactly is rejected, so the screen always shows what is signed.

typedef enum {
    SOLANA_TX_SOL_TRANSFER,  // one System Program Transfer from the signer
} solana_tx_kind_t;

typedef struct {
    solana_tx_kind_t kind;
    uint64_t lamports;
    uint8_t to[32];
} solana_tx_t;

// Decode a legacy message whose only signer and fee payer is `signer`.
// Returns NULL on success, otherwise a short reason for the rejection.
const char *solana_tx_decode(const uint8_t *msg, size_t len, const uint8_t signer[32], solana_tx_t *out);
