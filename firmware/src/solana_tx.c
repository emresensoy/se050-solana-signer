#include "solana_tx.h"

#include <string.h>

#define KEY_LEN 32
#define MAX_IX  2

// System Program ID 11111111111111111111111111111111 is 32 zero bytes.
static const uint8_t SYSTEM_PROGRAM[KEY_LEN] = {0};
static const uint8_t TOKEN_PROGRAM[KEY_LEN] = {
    0x06, 0xdd, 0xf6, 0xe1, 0xd7, 0x65, 0xa1, 0x93, 0xd9, 0xcb, 0xe1, 0x46, 0xce, 0xeb, 0x79, 0xac,
    0x1c, 0xb4, 0x85, 0xed, 0x5f, 0x5b, 0x37, 0x91, 0x3a, 0x8c, 0xf5, 0x85, 0x7e, 0xff, 0x00, 0xa9,
};  // TokenkegQfeZyiNwAJbNbGKPFXCWuBvf9Ss623VQ5DA
static const uint8_t ATA_PROGRAM[KEY_LEN] = {
    0x8c, 0x97, 0x25, 0x8f, 0x4e, 0x24, 0x89, 0xf1, 0xbb, 0x3d, 0x10, 0x29, 0x14, 0x8e, 0x0d, 0x83,
    0x0b, 0x5a, 0x13, 0x99, 0xda, 0xff, 0x10, 0x84, 0x04, 0x8e, 0x7b, 0xd8, 0xdb, 0xe9, 0xf8, 0x59,
};  // ATokenGPvbdGVxr1b2hvZbsiqW5xWH25efTNsLJA8knL

typedef struct {
    uint8_t mint[KEY_LEN];
    const char *symbol;
    uint8_t decimals;
} known_mint_t;

static const known_mint_t KNOWN_MINTS[] = {
    {{0x3b, 0x44, 0x2c, 0xb3, 0x91, 0x21, 0x57, 0xf1, 0x3a, 0x93, 0x3d, 0x01, 0x34, 0x28, 0x2d, 0x03,
      0x2b, 0x5f, 0xfe, 0xcd, 0x01, 0xa2, 0xdb, 0xf1, 0xb7, 0x79, 0x06, 0x08, 0xdf, 0x00, 0x2e, 0xa7},
     "USDC", 6},  // 4zMMC9srt5Ri5X14GAgXhaHii3GnPAEERYPJgZJDncDU (devnet USDC)
};

#define SYSTEM_IX_TRANSFER       2  // u32 LE
#define TOKEN_IX_TRANSFER_CHECKED 12
#define ATA_IX_CREATE_IDEMPOTENT 1

typedef struct {
    const uint8_t *p;
    size_t left;
} reader_t;

typedef struct {
    uint8_t program;
    uint16_t num_accounts;
    const uint8_t *accounts;
    uint16_t data_len;
    const uint8_t *data;
} ix_t;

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

static const char *decode_sol_transfer(const uint8_t *keys, const ix_t *ix, solana_tx_t *out)
{
    // data = u32 LE 2 || u64 LE lamports; accounts = [from (signer), to].
    const uint8_t *d = ix->data;
    if (ix->data_len != 12 || d[0] != SYSTEM_IX_TRANSFER || d[1] || d[2] || d[3]) {
        return "Unsupported tx";
    }
    if (ix->num_accounts != 2 || ix->accounts[0] != 0 || ix->accounts[1] == 0) {
        return "Bad transfer";
    }
    out->kind = SOLANA_TX_SOL_TRANSFER;
    out->symbol = "SOL";
    out->decimals = 9;
    out->amount = le64(d + 4);
    memcpy(out->to, keys + (size_t)ix->accounts[1] * KEY_LEN, KEY_LEN);
    return NULL;
}

static const char *decode_token_transfer(const uint8_t *keys, const ix_t *create, const ix_t *xfer, solana_tx_t *out)
{
#define KEY(idx) (keys + (size_t)(idx) * KEY_LEN)
    // CreateIdempotent: data = [1]; accounts = [payer, ata, wallet, mint, system program, token program].
    if (create->data_len != 1 || create->data[0] != ATA_IX_CREATE_IDEMPOTENT || create->num_accounts != 6) {
        return "Bad ATA create";
    }
    const uint8_t *ca = create->accounts;
    if (ca[0] != 0 || memcmp(KEY(ca[4]), SYSTEM_PROGRAM, KEY_LEN) != 0 ||
        memcmp(KEY(ca[5]), TOKEN_PROGRAM, KEY_LEN) != 0) {
        return "Bad ATA create";
    }
    // TransferChecked: data = [12] || u64 LE amount || u8 decimals;
    // accounts = [source, mint, destination, authority] (single authority, no multisig).
    if (xfer->data_len != 10 || xfer->data[0] != TOKEN_IX_TRANSFER_CHECKED || xfer->num_accounts != 4) {
        return "Unsupported token ix";
    }
    const uint8_t *ta = xfer->accounts;
    if (ta[3] != 0) {
        return "Bad token authority";
    }
    // The destination must be the account CreateIdempotent checks for the wallet and mint.
    if (ta[2] != ca[1] || ta[1] != ca[3]) {
        return "Bad token recipient";
    }
    const known_mint_t *mint = NULL;
    for (size_t i = 0; i < sizeof(KNOWN_MINTS) / sizeof(KNOWN_MINTS[0]); i++) {
        if (memcmp(KEY(ta[1]), KNOWN_MINTS[i].mint, KEY_LEN) == 0) {
            mint = &KNOWN_MINTS[i];
        }
    }
    if (!mint) {
        return "Unknown token";
    }
    if (xfer->data[9] != mint->decimals) {
        return "Bad decimals";
    }
    out->kind = SOLANA_TX_TOKEN_TRANSFER;
    out->symbol = mint->symbol;
    out->decimals = mint->decimals;
    out->amount = le64(xfer->data + 1);
    memcpy(out->to, KEY(ca[2]), KEY_LEN);
    return NULL;
#undef KEY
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
    if (num_ix < 1 || num_ix > MAX_IX) {
        return "Unsupported tx";
    }
    ix_t ix[MAX_IX];
    for (uint16_t n = 0; n < num_ix; n++) {
        ix_t *x = &ix[n];
        if (!read_u8(&r, &x->program) || !read_compact_u16(&r, &x->num_accounts) ||
            !read_bytes(&r, x->num_accounts, &x->accounts) || !read_compact_u16(&r, &x->data_len) ||
            !read_bytes(&r, x->data_len, &x->data)) {
            return "Bad instruction";
        }
        if (x->program >= num_keys) {
            return "Bad instruction";
        }
        for (uint16_t i = 0; i < x->num_accounts; i++) {
            if (x->accounts[i] >= num_keys) {
                return "Bad instruction";
            }
        }
    }
    if (r.left != 0) {
        return "Trailing bytes";
    }

    const uint8_t *program0 = keys + (size_t)ix[0].program * KEY_LEN;
    if (num_ix == 1 && memcmp(program0, SYSTEM_PROGRAM, KEY_LEN) == 0) {
        return decode_sol_transfer(keys, &ix[0], out);
    }
    if (num_ix == 2 && memcmp(program0, ATA_PROGRAM, KEY_LEN) == 0 &&
        memcmp(keys + (size_t)ix[1].program * KEY_LEN, TOKEN_PROGRAM, KEY_LEN) == 0) {
        return decode_token_transfer(keys, &ix[0], &ix[1], out);
    }
    return "Unknown program";
}
