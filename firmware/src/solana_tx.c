#include "solana_tx.h"

#include <stdbool.h>
#include <string.h>

#define KEY_LEN 32

// System Program ID 11111111111111111111111111111111 is 32 zero bytes.
static const uint8_t SYSTEM_PROGRAM[KEY_LEN] = {0};
#define SYSTEM_IX_TRANSFER 2

typedef struct {
    const uint8_t *p;
    size_t left;
} reader_t;

static bool read_u8(reader_t *r, uint8_t *v)
{
    if (r->left < 1) {
        return false;
    }
    *v = *r->p++;
    r->left--;
    return true;
}

static bool read_bytes(reader_t *r, size_t n, const uint8_t **v)
{
    if (r->left < n) {
        return false;
    }
    *v = r->p;
    r->p += n;
    r->left -= n;
    return true;
}

// Solana "compact-u16" (shortvec): 7 bits per byte, little-endian, at most 3 bytes.
static bool read_compact_u16(reader_t *r, uint16_t *v)
{
    uint32_t value = 0;
    for (int i = 0; i < 3; i++) {
        uint8_t b;
        if (!read_u8(r, &b)) {
            return false;
        }
        value |= (uint32_t)(b & 0x7f) << (7 * i);
        if (!(b & 0x80)) {
            if (value > 0xffff || (i > 0 && b == 0)) {  // overflow or non-canonical encoding
                return false;
            }
            *v = (uint16_t)value;
            return true;
        }
    }
    return false;
}

static uint64_t le64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) {
        v = v << 8 | p[i];
    }
    return v;
}

const char *solana_tx_decode(const uint8_t *msg, size_t len, const uint8_t signer[32], solana_tx_t *out)
{
    reader_t r = {msg, len};
    uint8_t num_signers, ro_signed, ro_unsigned;
    if (!read_u8(&r, &num_signers) || !read_u8(&r, &ro_signed) || !read_u8(&r, &ro_unsigned)) {
        return "Too short";
    }
    if (num_signers & 0x80) {
        return "Versioned message";
    }
    if (num_signers != 1 || ro_signed != 0) {
        return "Other signers";
    }

    uint16_t num_keys;
    const uint8_t *keys;
    if (!read_compact_u16(&r, &num_keys) || num_keys < 1 || ro_unsigned >= num_keys ||
        !read_bytes(&r, (size_t)num_keys * KEY_LEN, &keys)) {
        return "Bad account list";
    }
    if (memcmp(keys, signer, KEY_LEN) != 0) {
        return "Not this signer";
    }
    const uint8_t *blockhash;
    if (!read_bytes(&r, KEY_LEN, &blockhash)) {  // recent blockhash: not shown, not checked
        return "Too short";
    }
    (void)blockhash;

    uint16_t num_ix;
    if (!read_compact_u16(&r, &num_ix)) {
        return "Too short";
    }
    if (num_ix != 1) {
        return "Unsupported tx";
    }
    uint8_t program_idx;
    uint16_t num_accounts, data_len;
    const uint8_t *accounts, *data;
    if (!read_u8(&r, &program_idx) || !read_compact_u16(&r, &num_accounts) ||
        !read_bytes(&r, num_accounts, &accounts) || !read_compact_u16(&r, &data_len) ||
        !read_bytes(&r, data_len, &data)) {
        return "Bad instruction";
    }
    if (r.left != 0) {
        return "Trailing bytes";
    }
    if (program_idx >= num_keys) {
        return "Bad instruction";
    }
    for (uint16_t i = 0; i < num_accounts; i++) {
        if (accounts[i] >= num_keys) {
            return "Bad instruction";
        }
    }

    const uint8_t *program = keys + (size_t)program_idx * KEY_LEN;
    if (memcmp(program, SYSTEM_PROGRAM, KEY_LEN) == 0) {
        // Transfer: data = u32 LE 2 || u64 LE lamports; accounts = [from (signer), to].
        if (data_len != 12 || data[0] != SYSTEM_IX_TRANSFER || data[1] || data[2] || data[3]) {
            return "Unsupported tx";
        }
        if (num_accounts != 2 || accounts[0] != 0 || accounts[1] == 0) {
            return "Bad transfer";
        }
        out->kind = SOLANA_TX_SOL_TRANSFER;
        out->lamports = le64(data + 4);
        memcpy(out->to, keys + (size_t)accounts[1] * KEY_LEN, KEY_LEN);
        return NULL;
    }
    return "Unknown program";
}
