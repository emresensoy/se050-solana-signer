#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

#define SE050_UID_LEN     18
#define SE050_VERSION_LEN 7
#define SE050_ED25519_PUBKEY_LEN 32

// Fixed SE050 object ID of the signer's Ed25519 key pair ("SB" = SteBriTra).
#define SE050_SIGNER_KEY_ID 0x53420001u

typedef struct {
    uint8_t version[SE050_VERSION_LEN];  // major, minor, patch, applet config (2), secure box (2)
    uint8_t uid[SE050_UID_LEN];
} se050_info_t;

// Open a plain T=1oI2C session to the SE050 on the given bus.
esp_err_t se050_open(i2c_master_bus_handle_t bus, uint8_t addr);
esp_err_t se050_get_info(se050_info_t *info);

// Generate the Ed25519 key pair inside the SE050 unless it already exists.
// *created is true when a new key was generated, false when an existing Ed25519 key was found.
esp_err_t se050_keygen(bool *created);

// Public key of the signer key in RFC 8032 encoding (32 bytes).
// ESP_ERR_NOT_FOUND when no key exists yet.
esp_err_t se050_get_pubkey(uint8_t pubkey[SE050_ED25519_PUBKEY_LEN]);
