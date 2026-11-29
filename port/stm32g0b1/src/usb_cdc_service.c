#include "usb_cdc_service.h"
#include <string.h>

#ifdef STM32G0B1xx
#include "stm32g0xx_hal.h"
#define CDC_MEM_BARRIER() __DMB()
#else
#define CDC_MEM_BARRIER() ((void)0)
#endif

#define RING_MASK (USB_CDC_RX_RING_SIZE - 1u)

BQ28Z_STATIC_ASSERT((USB_CDC_RX_RING_SIZE & (USB_CDC_RX_RING_SIZE - 1u)) == 0u,
                    usb_cdc_ring_pow2);

static void cdc_secure_zero(void *ptr, size_t len) {
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    while (len > 0u) {
        *p++ = 0u;
        len--;
    }
}

void usb_cdc_service_init(usb_cdc_service_t *svc, bq28z_ctx_t *gauge,
                          usb_cdc_tx_fn_t tx_fn, void *tx_ctx) {
    if (!svc) { return; }
    memset(svc, 0, sizeof(*svc));
    svc->gauge = gauge;
    if (gauge) {
        svc->slots[0] = gauge;
        svc->slot_count = 1u;
        svc->active_slot = 0u;
    }
    svc->tx_fn = tx_fn;
    svc->tx_ctx = tx_ctx;
    bq28z_proto_async_init(&svc->async_dispatch);
    bq28z_proto_parser_init(&svc->parser);
}

bq28z_status_t usb_cdc_service_add_slot(usb_cdc_service_t *svc, bq28z_ctx_t *gauge,
                                        uint8_t *slot_id_out) {
    uint8_t id;
    if (!svc || !gauge) { return BQ28Z_ERR_INVALID_ARG; }
    for (uint8_t i = 0u; i < svc->slot_count && i < (uint8_t)BQ28Z_HUB_MAX_SLOTS; ++i) {
        if (svc->slots[i] == gauge) {
            if (slot_id_out) { *slot_id_out = i; }
            return BQ28Z_OK;
        }
    }
    if (svc->slot_count >= (uint8_t)BQ28Z_HUB_MAX_SLOTS) { return BQ28Z_ERR_OUT_OF_RANGE; }
    id = svc->slot_count++;
    svc->slots[id] = gauge;
    if (!svc->gauge) {
        svc->gauge = gauge;
        svc->active_slot = id;
    }
    if (slot_id_out) { *slot_id_out = id; }
    return BQ28Z_OK;
}

bq28z_status_t usb_cdc_service_select_slot(usb_cdc_service_t *svc, uint8_t slot_id) {
    if (!svc) { return BQ28Z_ERR_INVALID_ARG; }
    if (slot_id >= svc->slot_count || !svc->slots[slot_id]) { return BQ28Z_ERR_OUT_OF_RANGE; }
    if (svc->async_dispatch.active != 0u) { return BQ28Z_ERR_BUSY; }
    svc->active_slot = slot_id;
    svc->gauge = svc->slots[slot_id];
    return BQ28Z_OK;
}

uint8_t usb_cdc_service_active_slot(const usb_cdc_service_t *svc) {
    return svc ? svc->active_slot : 0u;
}

uint8_t usb_cdc_service_slot_count(const usb_cdc_service_t *svc) {
    return svc ? svc->slot_count : 0u;
}

static void step_background_slots(usb_cdc_service_t *svc, bool skip_active) {
    uint8_t limit = (svc->slot_count <= (uint8_t)BQ28Z_HUB_MAX_SLOTS)
                        ? svc->slot_count
                        : (uint8_t)BQ28Z_HUB_MAX_SLOTS;
    for (uint8_t i = 0u; i < limit; ++i) {
        if (skip_active && i == svc->active_slot) { continue; }
        if (svc->slots[i]) {
            (void)bq28z_task_step(svc->slots[i]);
        }
    }
}

void usb_cdc_service_bind_session(usb_cdc_service_t *svc, bq28z_proto_session_t *session) {
    if (!svc) { return; }
    svc->session = session;
}

void usb_cdc_service_enable_tx_cplt_gate(usb_cdc_service_t *svc, bool enable) {
    if (!svc) { return; }
    svc->use_tx_cplt_gate = enable;
    svc->tx_in_flight = 0u;
}

void usb_cdc_service_tx_cplt_isr(usb_cdc_service_t *svc) {
    if (!svc) { return; }
    CDC_MEM_BARRIER();
    svc->tx_in_flight = 0u;
}

void usb_cdc_service_reset_tx(usb_cdc_service_t *svc) {
    if (!svc) { return; }
    svc->tx_pending_len = 0u;
    CDC_MEM_BARRIER();
    svc->tx_in_flight = 0u;
}

size_t usb_cdc_service_rx_isr(usb_cdc_service_t *svc, const uint8_t *data, size_t len) {
    size_t pushed = 0u;
    uint16_t head;
    uint16_t tail;
    if (!svc || !data) { return 0u; }
    head = svc->rx_head;
    tail = svc->rx_tail;
    CDC_MEM_BARRIER();
    while (pushed < len) {
        uint16_t next = (uint16_t)((head + 1u) & RING_MASK);
        if (next == tail) { break; }
        svc->rx_ring[head] = data[pushed++];
        head = next;
    }
    if (pushed > 0u) {
        CDC_MEM_BARRIER();
        svc->rx_head = head;
    }
    return pushed;
}

static void submit_tx_frame(usb_cdc_service_t *svc, size_t tx_len) {
    if (tx_len == 0u) { return; }
    if (svc->use_tx_cplt_gate) { svc->tx_in_flight = 1u; CDC_MEM_BARRIER(); }
    if (svc->tx_fn(svc->tx_ctx, svc->tx_buf, tx_len) != tx_len) {
        svc->tx_in_flight = 0u;
        svc->tx_pending_len = tx_len;
    }
}

void usb_cdc_service_poll(usb_cdc_service_t *svc) {
    if (!svc || !svc->gauge || !svc->tx_fn) { return; }

    /* Advance all non-dispatched battery slots concurrently on every superloop tick */
    step_background_slots(svc, svc->async_dispatch.active != 0u);

    /* Do not touch tx_buf while zero-copy USB IN endpoint transfer is still in flight */
    if (svc->use_tx_cplt_gate && svc->tx_in_flight != 0u) {
        return;
    }

    /* Retry any pending TX response (e.g. previous USBD_BUSY) before advancing */
    {
        size_t pending = svc->tx_pending_len;
        if (pending > 0u) {
            if (svc->use_tx_cplt_gate) { svc->tx_in_flight = 1u; CDC_MEM_BARRIER(); }
            if (svc->tx_pending_len == 0u) {
                /* USB reset ISR cleared pending TX concurrently; release gate cleanly */
                svc->tx_in_flight = 0u;
                return;
            }
            if (svc->tx_fn(svc->tx_ctx, svc->tx_buf, pending) == pending) {
                svc->tx_pending_len = 0u;
            } else {
                svc->tx_in_flight = 0u;
            }
            return;
        }
    }

    /* Step any in-flight non-blocking protocol command (1 non-blocking tick per call) */
    if (svc->async_dispatch.active != 0u) {
        size_t tx_len = 0u;
        bq28z_status_t st = bq28z_proto_dispatch_poll(
            svc->gauge, &svc->async_dispatch,
            svc->tx_buf, sizeof(svc->tx_buf), &tx_len);
        if (st == BQ28Z_IN_PROGRESS) {
            return;
        }
        submit_tx_frame(svc, tx_len);
        return;
    }

    {
        uint16_t head = svc->rx_head;
        uint16_t tail = svc->rx_tail;
        CDC_MEM_BARRIER();
        while (tail != head) {
            uint8_t byte = svc->rx_ring[tail];
            /* Scrub consumed slot in-place before batch-publishing rx_tail (zero SPSC race) */
            *((volatile uint8_t *)&svc->rx_ring[tail]) = 0u;
            tail = (uint16_t)((tail + 1u) & RING_MASK);
            if (bq28z_proto_parser_feed(&svc->parser, byte, &svc->rx_frame)) {
                uint8_t dispatched_cmd = svc->rx_frame.cmd;
                size_t tx_len = 0u;
                bq28z_status_t dst;
                CDC_MEM_BARRIER();
                svc->rx_tail = tail;
                if (dispatched_cmd == (uint8_t)BQ28Z_CMD_SELECT_SLOT) {
                    uint8_t pay[4];
                    bq28z_status_t sst = BQ28Z_OK;
                    if (svc->session && !svc->session->active) {
                        sst = BQ28Z_ERR_NO_SESSION;
                    } else if (svc->rx_frame.len > 1u) {
                        sst = BQ28Z_ERR_INVALID_ARG;
                    } else if (svc->rx_frame.len == 1u) {
                        sst = usb_cdc_service_select_slot(svc, svc->rx_frame.payload[0]);
                    }
                    pay[0] = (uint8_t)((uint16_t)(int16_t)sst & 0xFFu);
                    pay[1] = (uint8_t)(((uint16_t)(int16_t)sst >> 8u) & 0xFFu);
                    pay[2] = svc->active_slot;
                    pay[3] = svc->slot_count;
                    tx_len = bq28z_proto_encode(
                        (uint8_t)(dispatched_cmd | BQ28Z_PROTO_RESP_MASK),
                        svc->rx_frame.seq, pay, 4u, svc->tx_buf, sizeof(svc->tx_buf));
                    dst = BQ28Z_OK;
                } else {
                    dst = bq28z_proto_dispatch_start(
                        svc->gauge, svc->session, &svc->async_dispatch, &svc->rx_frame,
                        svc->tx_buf, sizeof(svc->tx_buf), &tx_len);
                }
                if (dispatched_cmd == (uint8_t)BQ28Z_CMD_UNLOCK) {
                    cdc_secure_zero(svc->rx_frame.payload, sizeof(svc->rx_frame.payload));
                    cdc_secure_zero(svc->parser.raw, sizeof(svc->parser.raw));
                }
                if (dst == BQ28Z_IN_PROGRESS) {
                    /* Yield back to bare-metal superloop immediately */
                    return;
                }
                if (tx_len > 0u) {
                    submit_tx_frame(svc, tx_len);
                    /* Submit at most one response frame per poll to avoid overwriting tx_buf */
                    return;
                }
            }
        }
        if (tail != svc->rx_tail) {
            CDC_MEM_BARRIER();
            svc->rx_tail = tail;
        }
    }
}

bq28z_status_t usb_cdc_clock_init_hsi48_crs(void) {
#ifdef STM32G0B1xx
    RCC_OscInitTypeDef osc = {0};
    RCC_PeriphCLKInitTypeDef pclk = {0};
    RCC_CRSInitTypeDef crs = {0};

    /* RM0444 s4.1.2/4.4.2: remove VDDUSB electrical isolation before enabling USB */
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWREx_EnableVddUSB();

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSI48;
    osc.HSI48State = RCC_HSI48_ON;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) { return BQ28Z_ERR_STATE; }

    pclk.PeriphClockSelection = RCC_PERIPHCLK_USB;
    pclk.UsbClockSelection = RCC_USBCLKSOURCE_HSI48;
    if (HAL_RCCEx_PeriphCLKConfig(&pclk) != HAL_OK) { return BQ28Z_ERR_STATE; }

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
    HAL_SYSCFG_EnableRemap(SYSCFG_REMAP_PA11 | SYSCFG_REMAP_PA12);
#endif
#endif
    return BQ28Z_OK;
}
