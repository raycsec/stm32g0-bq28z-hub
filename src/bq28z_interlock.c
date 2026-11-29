#include "bq28z/bq28z.h"
#include <string.h>

static int32_t abs_i32(int32_t v) {
    return (v < 0) ? -v : v;
}

uint32_t bq28z_interlock_check(bq28z_ctx_t *ctx,
                               bq28z_op_class_t op_class,
                               bool check_env_telemetry,
                               bq28z_interlock_report_t *report_out) {
    uint32_t mask = BQ28Z_ILOCK_NONE;
    bq28z_interlock_report_t rep;

    memset(&rep, 0, sizeof(rep));
    if (!ctx) {
        return BQ28Z_ILOCK_BUS_FAULT;
    }

    if (op_class != BQ28Z_OP_CLASS_READ_ONLY) {
        if (ctx->hal.power_is_safe && !ctx->hal.power_is_safe(ctx->hal.user_ctx)) {
            mask |= BQ28Z_ILOCK_POWER_RAIL;
        }
        if (ctx->hal.pres_is_asserted && ctx->hal.pres_is_asserted(ctx->hal.user_ctx)) {
            mask |= BQ28Z_ILOCK_PRES_ASSERTED;
        }
        if (ctx->hal.bus_is_healthy && !ctx->hal.bus_is_healthy(ctx->hal.user_ctx)) {
            mask |= BQ28Z_ILOCK_BUS_FAULT;
        }
    }

    if (check_env_telemetry && op_class != BQ28Z_OP_CLASS_READ_ONLY) {
        uint16_t temp_01k = 0u;
        uint16_t curr_raw = 0u;
        if (bq28z_read_std_u16(ctx, 0x06u, &temp_01k) == BQ28Z_OK) {
            rep.last_temp_01k = temp_01k;
            if (temp_01k < BQ28Z_INTERLOCK_TEMP_MIN_01K ||
                temp_01k > BQ28Z_INTERLOCK_TEMP_MAX_01K) {
                mask |= BQ28Z_ILOCK_TEMP_OUT_OF_RANGE;
            }
        }
        if (bq28z_read_std_u16(ctx, 0x0Cu, &curr_raw) == BQ28Z_OK) {
            int16_t curr_ma = (int16_t)curr_raw;
            rep.last_current_ma = curr_ma;
            if (abs_i32((int32_t)curr_ma) > BQ28Z_INTERLOCK_MAX_ABS_CURR_MA) {
                mask |= BQ28Z_ILOCK_CURRENT_TOO_HIGH;
            }
        }
    }

#if BQ28Z_ENABLE_INFO
    if (check_env_telemetry && op_class != BQ28Z_OP_CLASS_READ_ONLY) {
        bq28z_sec_state_t sec = BQ28Z_SEC_RESERVED;
        if (bq28z_info_read_op_status(ctx, NULL, &sec) == BQ28Z_OK) {
            rep.last_sec_state = (uint8_t)sec;
            if (op_class == BQ28Z_OP_CLASS_DF_WRITE) {
                if (sec != BQ28Z_SEC_UNSEALED && sec != BQ28Z_SEC_FULL_ACCESS) {
                    mask |= BQ28Z_ILOCK_SEC_INSUFFICIENT;
                }
            } else {
                if (sec != BQ28Z_SEC_FULL_ACCESS) {
                    mask |= BQ28Z_ILOCK_SEC_INSUFFICIENT;
                }
            }
        }
    }
#endif

    rep.failed_mask = mask;
    ctx->last_interlock_mask = mask;
    if (report_out) {
        *report_out = rep;
    }
    return mask;
}
