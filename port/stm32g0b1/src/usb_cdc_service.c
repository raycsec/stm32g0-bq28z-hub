#include "usb_cdc_service.h"
#include <string.h>

#ifdef STM32G0B1xx
#include "stm32g0xx_hal.h"
#endif

#define RING_MASK (USB_CDC_RX_RING_SIZE - 1u)

void usb_cdc_service_init(usb_cdc_service_t *svc, bq28z_ctx_t *gauge,
                          usb_cdc_tx_fn_t tx_fn, void *tx_ctx) {
    if (!svc) { return; }
    memset(svc, 0, sizeof(*svc));
    svc->gauge = gauge;
    svc->tx_fn = tx_fn;
    svc->tx_ctx = tx_ctx;
    bq28z_proto_parser_init(&svc->parser);
}

void usb_cdc_service_bind_session(usb_cdc_service_t *svc, bq28z_proto_session_t *session) {
    if (svc) { svc->session = session; }
}

size_t usb_cdc_service_rx_isr(usb_cdc_service_t *svc, const uint8_t *data, size_t len) {
    size_t pushed = 0u;
    if (!svc || !data) { return 0u; }
    for (size_t i = 0u; i < len; ++i) {
        uint16_t next = (uint16_t)((svc->rx_head + 1u) & RING_MASK);
        if (next == svc->rx_tail) { break; }
        svc->rx_ring[svc->rx_head] = data[i];
        svc->rx_head = next;
        pushed += 1u;
    }
    return pushed;
}

void usb_cdc_service_poll(usb_cdc_service_t *svc) {
    bq28z_proto_frame_t frame;
    if (!svc || !svc->gauge || !svc->tx_fn) { return; }

    /* Advance any active non-blocking gauge state machine first */
    (void)bq28z_task_step(svc->gauge);

    while (svc->rx_tail != svc->rx_head) {
        uint8_t byte = svc->rx_ring[svc->rx_tail];
        svc->rx_tail = (uint16_t)((svc->rx_tail + 1u) & RING_MASK);
        if (bq28z_proto_parser_feed(&svc->parser, byte, &frame)) {
            /* Reuse parser.raw in-place for TX frame (saves 329 B RAM) */
            size_t tx_len = bq28z_proto_dispatch_session(
                svc->gauge, svc->session, &frame,
                svc->parser.raw, sizeof(svc->parser.raw));
            if (tx_len > 0u) {
                (void)svc->tx_fn(svc->tx_ctx, svc->parser.raw, tx_len);
            }
        }
    }
}

void usb_cdc_clock_init_hsi48_crs(void) {
#ifdef STM32G0B1xx
    RCC_OscInitTypeDef osc = {0};
    RCC_PeriphCLKInitTypeDef pclk = {0};
    RCC_CRSInitTypeDef crs = {0};

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSI48;
    osc.HSI48State = RCC_HSI48_ON;
    (void)HAL_RCC_OscConfig(&osc);

    pclk.PeriphClockSelection = RCC_PERIPHCLK_USB;
    pclk.UsbClockSelection = RCC_USBCLKSOURCE_HSI48;
    (void)HAL_RCCEx_PeriphCLKConfig(&pclk);

    __HAL_RCC_CRS_CLK_ENABLE();
    crs.Prescaler = RCC_CRS_SYNC_DIV1;
    crs.Source = RCC_CRS_SYNC_SOURCE_USB;
    crs.Polarity = RCC_CRS_SYNC_POLARITY_RISING;
    crs.ReloadValue = __HAL_RCC_CRS_RELOADVALUE_CALCULATE(48000000u, 1000u);
    crs.ErrorLimitValue = RCC_CRS_ERRORLIMIT_DEFAULT;
    crs.HSI48CalibrationValue = RCC_CRS_HSI48CALIBRATION_DEFAULT;
    HAL_RCCEx_CRSConfig(&crs);

#if STM32G0_REMAP_PA11_PA12
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    HAL_SYSCFG_EnablePinRemap(SYSCFG_REMAP_PA11 | SYSCFG_REMAP_PA12);
#endif
#endif
}
