#include "usbd_cdc_if_hooks.h"
#include "usb_cdc_service.h"

#if defined(STM32G0B1xx) && BQ28Z_ENABLE_USB_PROTO
#include "usbd_cdc_if.h"

#ifndef APP_RX_DATA_SIZE
#define APP_RX_DATA_SIZE 64u
#endif

extern USBD_HandleTypeDef hUsbDeviceFS;

static uint8_t s_usbd_rx_buf[APP_RX_DATA_SIZE];

static int8_t cdc_init_fs(void) {
    USBD_CDC_SetRxBuffer(&hUsbDeviceFS, s_usbd_rx_buf);
    app_usb_cdc_reset_callback();
    return (int8_t)USBD_OK;
}

static int8_t cdc_deinit_fs(void) {
    app_usb_cdc_reset_callback();
    return (int8_t)USBD_OK;
}

static int8_t cdc_control_fs(uint8_t cmd, uint8_t *pbuf, uint16_t length) {
    (void)cmd;
    (void)pbuf;
    (void)length;
    return (int8_t)USBD_OK;
}

static int8_t cdc_receive_fs(uint8_t *buf, uint32_t *len) {
    if (buf && len && *len > 0u) {
        app_usb_cdc_rx_callback(buf, *len);
    }
    USBD_CDC_SetRxBuffer(&hUsbDeviceFS, s_usbd_rx_buf);
    (void)USBD_CDC_ReceivePacket(&hUsbDeviceFS);
    return (int8_t)USBD_OK;
}

static int8_t cdc_transmit_cplt_fs(uint8_t *buf, uint32_t *len, uint8_t epnum) {
    (void)buf;
    (void)len;
    (void)epnum;
    app_usb_cdc_tx_cplt_callback();
    return (int8_t)USBD_OK;
}

USBD_CDC_ItfTypeDef USBD_Interface_fops_FS = {
    cdc_init_fs,
    cdc_deinit_fs,
    cdc_control_fs,
    cdc_receive_fs,
    cdc_transmit_cplt_fs
};

uint8_t CDC_Transmit_FS(uint8_t *buf, uint16_t len) {
    USBD_CDC_HandleTypeDef *hcdc = (USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;
    if (!hcdc || hcdc->TxState != 0u) {
        return (uint8_t)USBD_BUSY;
    }
    USBD_CDC_SetTxBuffer(&hUsbDeviceFS, buf, len);
    return USBD_CDC_TransmitPacket(&hUsbDeviceFS);
}

uint8_t bq28z_usbd_cdc_transmit(const uint8_t *buf, uint16_t len) {
    /* ST USBD_CDC_SetTxBuffer takes non-const pointer; buffer is read-only during IN DMA */
    return CDC_Transmit_FS((uint8_t *)(uintptr_t)buf, len);
}
#else
uint8_t bq28z_usbd_cdc_transmit(const uint8_t *buf, uint16_t len) {
    (void)buf;
    (void)len;
    return 1u;
}
#endif
