# NXP Plug&Trust middleware (nxp/, git submodule, v04.08.02) built for ESP-IDF:
# SE050C (applet 03_XX), T=1 over I2C, plain session, no host crypto.
# Source list follows nxp/simw_lib.cmake without the Linux, OpenSSL and keystore parts;
# port/ supplies the I2C, timer and reset layer and the feature header.

set(N nxp)
set(H ${N}/hostlib/hostLib)

idf_component_register(
    SRCS
        "port/se05x_port.c"
        "${N}/sss/src/fsl_sss_apis.c"
        "${N}/sss/src/fsl_sss_util_asn1_der.c"
        "${N}/sss/src/se05x/fsl_sss_se05x_apis.c"
        "${N}/sss/src/se05x/fsl_sss_se05x_mw.c"
        "${N}/sss/src/se05x/fsl_sss_se05x_policy.c"
        "${H}/libCommon/infra/global_platf.c"
        "${H}/libCommon/infra/sm_apdu.c"
        "${H}/libCommon/infra/sm_connect.c"
        "${H}/libCommon/infra/sm_errors.c"
        "${H}/libCommon/infra/sm_printf.c"
        "${H}/libCommon/log/nxLog.c"
        "${H}/libCommon/smCom/smCom.c"
        "${H}/libCommon/smCom/smComT1oI2C.c"
        "${H}/libCommon/smCom/T1oI2C/phNxpEse_Api.c"
        "${H}/libCommon/smCom/T1oI2C/phNxpEsePal_i2c.c"
        "${H}/libCommon/smCom/T1oI2C/phNxpEseProto7816_3.c"
        "${H}/se05x/src/se05x_ECC_curves.c"
        "${H}/se05x/src/se05x_mw.c"
        "${H}/se05x/src/se05x_tlv.c"
        "${H}/se05x_03_xx_xx/se05x_APDU.c"
    INCLUDE_DIRS
        "port"
        "${N}/sss/inc"
        "${N}/sss/port/default"
        "${N}/sss/ex/inc"
        "${H}/inc"
        "${H}/libCommon/infra"
        "${H}/libCommon/smCom"
        "${H}/libCommon/smCom/T1oI2C"
        "${H}/libCommon/log"
        "${H}/se05x_03_xx_xx"
        "${H}/platform/inc"
    REQUIRES esp_driver_i2c
)

target_compile_definitions(${COMPONENT_LIB} PUBLIC
    SSS_USE_FTR_FILE
    SMCOM_T1oI2C
    T1oI2C
    T1oI2C_UM11225
    T1OI2C_RETRY_ON_I2C_FAILED
)
# Vendor code: keep its warnings from failing the build.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error -Wno-unused-variable -Wno-unused-function)
