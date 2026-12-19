#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Decoder for the Solana transaction messages the signer agrees to sign. Anything that does not
// match one of the known shapes exactly is rejected, so the screen always shows what is signed.
//
// Known shapes (legacy messages, the board's key is the only signer and the fee payer):
//  - SOL transfer:   [System Transfer(board -> to)]
//  - Token transfer: [ATA CreateIdempotent(payer board, wallet `to`, mint),
//                     Token TransferChecked(-> that ATA, authority board)]
//    The ATA program fails the transaction unless the account is the associated token account
//    of `to` for the mint, so the chain binds the wallet shown on screen to the destination.
//    Only mints in the firmware's table are accepted (devnet USDC).

typedef enum {
    SOLANA_TX_SOL_TRANSFER,
    SOLANA_TX_TOKEN_TRANSFER,
} solana_tx_kind_t;

typedef struct {
    solana_tx_kind_t kind;
    const char *symbol;  // "SOL", "USDC"
    uint8_t decimals;
    uint64_t amount;     // base units (lamports, token units)
    uint8_t to[32];      // recipient wallet
} solana_tx_t;

// Returns NULL on success, otherwise a short reason for the rejection.
const char *solana_tx_decode(const uint8_t *msg, size_t len, const uint8_t signer[32], solana_tx_t *out);
