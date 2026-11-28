#ifndef USB_CDC_SERVICE_H
#define USB_CDC_SERVICE_H

#include "bq28z_proto.h"
#include "stm32g0_board_cfg.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef size_t (*usb_cdc_tx_fn_t)(void *io_ctx, const uint8_t *data, size_t len);

typedef struct {
    bq28z_ctx_t          *gauge;
    bq28z_proto_parser_t  parser;
    uint8_t               rx_ring[USB_CDC_RX_RING_SIZE];
    volatile uint16_t     rx_head;
    volatile uint16_t     rx_tail;
    uint8_t               tx_buf[BQ28Z_PROTO_MAX_FRAME];
    usb_cdc_tx_fn_t       tx_fn;
    void                 *tx_ctx;
} usb_cdc_service_t;

void usb_cdc_service_init(usb_cdc_service_t *svc, bq28z_ctx_t *gauge,
                          usb_cdc_tx_fn_t tx_fn, void *tx_ctx);
size_t usb_cdc_service_rx_isr(usb_cdc_service_t *svc, const uint8_t *data, size_t len);
void usb_cdc_service_poll(usb_cdc_service_t *svc);
void usb_cdc_clock_init_hsi48_crs(void);

#ifdef __cplusplus
}
#endif

#endif
