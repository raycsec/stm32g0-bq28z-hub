#ifndef USB_CDC_SERVICE_H
#define USB_CDC_SERVICE_H

#include "bq28z/bq28z_proto.h"
#include "stm32g0_board_cfg.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef size_t (*usb_cdc_tx_fn_t)(void *io_ctx, const uint8_t *data, size_t len);

typedef struct {
    bq28z_ctx_t           *gauge;
    bq28z_ctx_t           *slots[BQ28Z_HUB_MAX_SLOTS];
    bq28z_proto_session_t *session;
    usb_cdc_tx_fn_t        tx_fn;
    void                  *tx_ctx;
    volatile size_t        tx_pending_len;
    bq28z_proto_async_t    async_dispatch;
    bq28z_proto_parser_t   parser;
    bq28z_proto_frame_t    rx_frame;
    volatile uint16_t      rx_head;
    volatile uint16_t      rx_tail;
    volatile uint8_t       tx_in_flight;
    uint8_t                slot_count;
    uint8_t                active_slot;
    bool                   use_tx_cplt_gate;
    uint8_t                rx_ring[USB_CDC_RX_RING_SIZE];
    uint8_t                tx_buf[BQ28Z_PROTO_MAX_FRAME];
} usb_cdc_service_t;

void usb_cdc_service_init(usb_cdc_service_t *svc, bq28z_ctx_t *gauge,
                          usb_cdc_tx_fn_t tx_fn, void *tx_ctx);
bq28z_status_t usb_cdc_service_add_slot(usb_cdc_service_t *svc, bq28z_ctx_t *gauge,
                                        uint8_t *slot_id_out);
bq28z_status_t usb_cdc_service_select_slot(usb_cdc_service_t *svc, uint8_t slot_id);
uint8_t usb_cdc_service_active_slot(const usb_cdc_service_t *svc);
uint8_t usb_cdc_service_slot_count(const usb_cdc_service_t *svc);
void usb_cdc_service_bind_session(usb_cdc_service_t *svc, bq28z_proto_session_t *session);
void usb_cdc_service_enable_tx_cplt_gate(usb_cdc_service_t *svc, bool enable);
void usb_cdc_service_tx_cplt_isr(usb_cdc_service_t *svc);
void usb_cdc_service_reset_tx(usb_cdc_service_t *svc);
size_t usb_cdc_service_rx_isr(usb_cdc_service_t *svc, const uint8_t *data, size_t len);
void usb_cdc_service_poll(usb_cdc_service_t *svc);
bq28z_status_t usb_cdc_clock_init_hsi48_crs(void);
void app_usb_cdc_rx_callback(const uint8_t *buf, uint32_t len);
void app_usb_cdc_tx_cplt_callback(void);
void app_usb_cdc_reset_callback(void);

#ifdef __cplusplus
}
#endif

#endif
