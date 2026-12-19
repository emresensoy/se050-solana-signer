#include "se050.h"

#include <string.h>

#include "fsl_sss_api.h"
#include "fsl_sss_se05x_apis.h"
#include "fsl_sss_util_asn1_der.h"
#include "se05x_APDU.h"
#include "se05x_port.h"

static sss_se05x_session_t s_session;
static sss_se05x_key_store_t s_key_store;
static bool s_open;

esp_err_t se050_open(i2c_master_bus_handle_t bus, uint8_t addr)
{
    se05x_port_init(bus, addr);

    SE_Connect_Ctx_t conn = {0};
    conn.connType = kType_SE_Conn_Type_T1oI2C;
    conn.portName = NULL;
    conn.auth.authType = kSSS_AuthType_None;

    sss_status_t st = sss_session_open((sss_session_t *)&s_session, kType_SSS_SE_SE05x, 0,
                                       kSSS_ConnectionType_Plain, &conn);
    if (st != kStatus_SSS_Success) {
        return ESP_FAIL;
    }
    if (sss_key_store_context_init((sss_key_store_t *)&s_key_store, (sss_session_t *)&s_session) !=
            kStatus_SSS_Success ||
        sss_key_store_allocate((sss_key_store_t *)&s_key_store, __LINE__) != kStatus_SSS_Success) {
        return ESP_FAIL;
    }
    s_open = true;
    return ESP_OK;
}

static esp_err_t key_exists(bool *exists)
{
    SE05x_Result_t result = kSE05x_Result_NA;
    if (Se05x_API_CheckObjectExists(&s_session.s_ctx, SE050_SIGNER_KEY_ID, &result) != SM_OK) {
        return ESP_FAIL;
    }
    *exists = (result == kSE05x_Result_SUCCESS);
    return ESP_OK;
}

// Bind a key object to the existing signer key and check that it is an Ed25519 key pair.
static esp_err_t load_key(sss_object_t *key)
{
    if (sss_key_object_init(key, (sss_key_store_t *)&s_key_store) != kStatus_SSS_Success ||
        sss_key_object_get_handle(key, SE050_SIGNER_KEY_ID) != kStatus_SSS_Success) {
        return ESP_FAIL;
    }
    if (key->cipherType != kSSS_CipherType_EC_TWISTED_ED || key->objectType != kSSS_KeyPart_Pair) {
        return ESP_ERR_INVALID_RESPONSE;  // the ID holds some other object
    }
    return ESP_OK;
}

// Existing signer key, or ESP_ERR_NOT_FOUND when KEYGEN has not run yet.
static esp_err_t open_signer_key(sss_object_t *key)
{
    bool exists;
    esp_err_t err = key_exists(&exists);
    if (err != ESP_OK) {
        return err;
    }
    return exists ? load_key(key) : ESP_ERR_NOT_FOUND;
}

esp_err_t se050_keygen(bool *created)
{
    if (!s_open) {
        return ESP_ERR_INVALID_STATE;
    }
    bool exists;
    esp_err_t err = key_exists(&exists);
    if (err != ESP_OK) {
        return err;
    }
    sss_object_t key;
    if (exists) {
        *created = false;
        return load_key(&key);
    }
    if (sss_key_object_init(&key, (sss_key_store_t *)&s_key_store) != kStatus_SSS_Success ||
        sss_key_object_allocate_handle(&key, SE050_SIGNER_KEY_ID, kSSS_KeyPart_Pair, kSSS_CipherType_EC_TWISTED_ED,
                                       SE050_ED25519_PUBKEY_LEN, kKeyObject_Mode_Persistent) != kStatus_SSS_Success ||
        sss_key_store_generate_key((sss_key_store_t *)&s_key_store, &key, 256, NULL) != kStatus_SSS_Success) {
        return ESP_FAIL;
    }
    *created = true;
    return ESP_OK;
}

esp_err_t se050_get_pubkey(uint8_t pubkey[SE050_ED25519_PUBKEY_LEN])
{
    if (!s_open) {
        return ESP_ERR_INVALID_STATE;
    }
    sss_object_t key;
    esp_err_t err = open_signer_key(&key);
    if (err != ESP_OK) {
        return err;
    }
    // SE050 stores Ed25519 public keys little-endian; sss_key_store_get_key() reverses them into
    // RFC 8032 byte order and prepends the SPKI header.
    const size_t hdr_len = der_ecc_twisted_ed_25519_header_len;
    uint8_t der[64];
    size_t der_len = sizeof(der);
    size_t bits = 0;
    if (sss_key_store_get_key((sss_key_store_t *)&s_key_store, &key, der, &der_len, &bits) != kStatus_SSS_Success ||
        der_len != hdr_len + SE050_ED25519_PUBKEY_LEN ||
        memcmp(der, gecc_der_header_twisted_ed_25519, hdr_len) != 0) {
        return ESP_FAIL;
    }
    memcpy(pubkey, der + hdr_len, SE050_ED25519_PUBKEY_LEN);
    return ESP_OK;
}

esp_err_t se050_sign(const uint8_t *msg, size_t msg_len, uint8_t sig[SE050_ED25519_SIG_LEN])
{
    if (!s_open) {
        return ESP_ERR_INVALID_STATE;
    }
    if (msg_len == 0 || msg_len > SE050_EDDSA_MAX_MSG_LEN) {
        return ESP_ERR_INVALID_SIZE;
    }
    sss_object_t key;
    esp_err_t err = open_signer_key(&key);
    if (err != ESP_OK) {
        return err;
    }
    // kAlgorithm_SSS_SHA512 selects ED25519PURE_SHA_512: the SE050 hashes the whole message itself.
    // The SE050 returns R and S little-endian; sss_se05x_asymmetric_sign() reverses each 32-byte
    // half into RFC 8032 order.
    sss_se05x_asymmetric_t ctx;
    if (sss_se05x_asymmetric_context_init(&ctx, &s_session, (sss_se05x_object_t *)&key, kAlgorithm_SSS_SHA512,
                                          kMode_SSS_Sign) != kStatus_SSS_Success) {
        return ESP_FAIL;
    }
    size_t sig_len = SE050_ED25519_SIG_LEN;
    sss_status_t st = sss_se05x_asymmetric_sign(&ctx, msg, msg_len, sig, &sig_len);
    sss_se05x_asymmetric_context_free(&ctx);
    return (st == kStatus_SSS_Success && sig_len == SE050_ED25519_SIG_LEN) ? ESP_OK : ESP_FAIL;
}

esp_err_t se050_get_info(se050_info_t *info)
{
    if (!s_open) {
        return ESP_ERR_INVALID_STATE;
    }
    size_t len = sizeof(info->version);
    if (Se05x_API_GetVersion(&s_session.s_ctx, info->version, &len) != SM_OK || len != SE050_VERSION_LEN) {
        return ESP_FAIL;
    }
    len = sizeof(info->uid);
    if (Se05x_API_ReadObject(&s_session.s_ctx, kSE05x_AppletResID_UNIQUE_ID, 0, SE050_UID_LEN, info->uid, &len) !=
            SM_OK ||
        len != SE050_UID_LEN) {
        return ESP_FAIL;
    }
    return ESP_OK;
}
