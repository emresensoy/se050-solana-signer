#include "se050.h"

#include <string.h>

#include "fsl_sss_api.h"
#include "fsl_sss_se05x_apis.h"
#include "se05x_APDU.h"
#include "se05x_port.h"

static sss_se05x_session_t s_session;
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
    s_open = (st == kStatus_SSS_Success);
    return s_open ? ESP_OK : ESP_FAIL;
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
