// ESP-IDF platform layer for the NXP Plug&Trust T=1oI2C stack:
// I2C (i2c_a7.h), sleep (sm_timer.h) and SE05x reset (ax_reset.h / se05x_reset_apis.h).

#include <stddef.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "rom/ets_sys.h"

#include "se05x_port.h"
#include "i2c_a7.h"
#include "sm_timer.h"
#include "ax_reset.h"
#include "se05x_reset_apis.h"

#define SE05X_I2C_FREQ_HZ    400000
#define SE05X_I2C_TIMEOUT_MS 100

static const char *TAG = "se05x_port";

static i2c_master_bus_handle_t s_bus;
static uint8_t s_addr;

void se05x_port_init(i2c_master_bus_handle_t bus, uint8_t addr)
{
    s_bus = bus;
    s_addr = addr;
    // The SE05x NACKs its address while it is busy; the T=1 layer polls through that.
    // Keep the I2C driver from logging every expected NACK.
    esp_log_level_set("i2c.master", ESP_LOG_NONE);
}

/* ---- i2c_a7.h ---- */

i2c_error_t axI2CInit(void **conn_ctx, const char *pDevName)
{
    (void)pDevName;
    if (!s_bus || !conn_ctx) {
        return I2C_FAILED;
    }
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = s_addr,
        .scl_speed_hz = SE05X_I2C_FREQ_HZ,
    };
    i2c_master_dev_handle_t dev;
    if (i2c_master_bus_add_device(s_bus, &cfg, &dev) != ESP_OK) {
        ESP_LOGE(TAG, "add device 0x%02x failed", s_addr);
        return I2C_FAILED;
    }
    *conn_ctx = dev;
    return I2C_OK;
}

void axI2CTerm(void *conn_ctx, int mode)
{
    (void)mode;
    if (conn_ctx) {
        i2c_master_bus_rm_device((i2c_master_dev_handle_t)conn_ctx);
    }
}

static i2c_error_t map_err(esp_err_t err)
{
    switch (err) {
    case ESP_OK:                return I2C_OK;
    case ESP_ERR_INVALID_STATE: return I2C_NACK_ON_ADDRESS;  // NACK: SE05x busy
    case ESP_ERR_TIMEOUT:       return I2C_TIME_OUT;
    default:                    return I2C_FAILED;
    }
}

i2c_error_t axI2CWrite(void *conn_ctx, unsigned char bus, unsigned char addr, unsigned char *pTx,
                       unsigned short txLen)
{
    (void)bus;
    (void)addr;
    if (!conn_ctx || !pTx) {
        return I2C_FAILED;
    }
    return map_err(i2c_master_transmit((i2c_master_dev_handle_t)conn_ctx, pTx, txLen, SE05X_I2C_TIMEOUT_MS));
}

i2c_error_t axI2CRead(void *conn_ctx, unsigned char bus, unsigned char addr, unsigned char *pRx,
                      unsigned short rxLen)
{
    (void)bus;
    (void)addr;
    if (!conn_ctx || !pRx) {
        return I2C_FAILED;
    }
    return map_err(i2c_master_receive((i2c_master_dev_handle_t)conn_ctx, pRx, rxLen, SE05X_I2C_TIMEOUT_MS));
}

/* ---- sm_timer.h ---- */

uint32_t sm_initSleep(void)
{
    return 0;
}

void sm_sleep(uint32_t msec)
{
    TickType_t ticks = pdMS_TO_TICKS(msec);
    vTaskDelay(ticks ? ticks : 1);
}

void sm_usleep(uint32_t microsec)
{
    if (microsec >= 1000 * portTICK_PERIOD_MS) {
        sm_sleep(microsec / 1000);
    } else {
        ets_delay_us(microsec);
    }
}

/* ---- ax_reset.h / se05x_reset_apis.h ----
 * EserLink Core Board v1.0 ties SE050 ENA and RST_N to +3V3: there is no reset line to drive.
 * Recovery uses the T=1 soft reset (S-block) only.
 */

void axReset_HostConfigure(void) {}
void axReset_HostUnconfigure(void) {}
void axReset_ResetPulseDUT(int reset_logic) { (void)reset_logic; }
void axReset_PowerDown(int reset_logic) { (void)reset_logic; }
void axReset_PowerUp(int reset_logic) { (void)reset_logic; }

void se05x_ic_reset(uint32_t applet_version)
{
    (void)applet_version;
    smComT1oI2C_ComReset(NULL);
    sm_usleep(3000);
}
