#ifndef BQ28Z_INTERLOCK_H
#define BQ28Z_INTERLOCK_H

#include "bq28z_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BQ28Z_OP_CLASS_READ_ONLY = 0,
    BQ28Z_OP_CLASS_DF_WRITE  = 1,
    BQ28Z_OP_CLASS_ROM_WRITE = 2,
    BQ28Z_OP_CLASS_KEY_WRITE = 3
} bq28z_op_class_t;

typedef struct {
    uint32_t failed_mask;
    uint16_t last_temp_01k;
    int16_t  last_current_ma;
    uint8_t  last_sec_state;
} bq28z_interlock_report_t;

struct bq28z_ctx_s;

uint32_t bq28z_interlock_check(struct bq28z_ctx_s *ctx,
                               bq28z_op_class_t op_class,
                               bool check_env_telemetry,
                               bq28z_interlock_report_t *report_out);

#ifdef __cplusplus
}
#endif

#endif
