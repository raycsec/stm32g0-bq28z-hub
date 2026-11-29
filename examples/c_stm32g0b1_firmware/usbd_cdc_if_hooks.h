#ifndef USBD_CDC_IF_HOOKS_H
#define USBD_CDC_IF_HOOKS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Drop-in bridge between STM32CubeMX USB_DEVICE/App/usbd_cdc_if.c and
 * bq28z::usb_cdc (usb_cdc_service_t).
 *
 * Integration options:
 *   Option A (CubeMX-generated usbd_cdc_if.c):
 *     Call app_usb_cdc_rx_callback(Buf, *Len) inside CDC_Receive_FS(),
 *     app_usb_cdc_tx_cplt_callback() inside CDC_TransmitCplt_FS(), and
 *     app_usb_cdc_reset_callback() inside CDC_DeInit_FS().
 *   Option B (Standalone template):
 *     Enable -DBQ28Z_PROVIDE_USBD_CDC_HOOKS=ON to compile usbd_cdc_if_hooks.c
 *     providing USBD_Interface_fops_FS and CDC_Transmit_FS directly.
 */
uint8_t bq28z_usbd_cdc_transmit(const uint8_t *buf, uint16_t len);

#ifdef __cplusplus
}
#endif

#endif
