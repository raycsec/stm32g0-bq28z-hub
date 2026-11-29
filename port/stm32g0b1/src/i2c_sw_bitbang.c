#include "i2c_sw_bitbang.h"

static bq28z_status_t wait_scl_high(bq28z_sw_i2c_t *bus) {
    uint32_t waited = 0u;
    bus->gpio.scl_set(bus->gpio.ctx, true);
    /* Bounded clock-stretching wait */
    while (!bus->gpio.scl_read(bus->gpio.ctx)) {
        if (waited >= bus->stretch_timeout_us) {
            return BQ28Z_ERR_I2C_TIMEOUT;
        }
        bus->gpio.delay_us(bus->gpio.ctx, 1u);
        waited += 1u;
    }
    return BQ28Z_OK;
}

static bq28z_status_t sw_start(bq28z_sw_i2c_t *bus) {
    bq28z_status_t st;
    bus->gpio.sda_set(bus->gpio.ctx, true);
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    st = wait_scl_high(bus);
    if (st != BQ28Z_OK) {
        return st;
    }
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    if (!bus->gpio.sda_read(bus->gpio.ctx)) {
        return BQ28Z_ERR_I2C_BUS;
    }
    bus->gpio.sda_set(bus->gpio.ctx, false);
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    bus->gpio.scl_set(bus->gpio.ctx, false);
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    return BQ28Z_OK;
}

static bq28z_status_t sw_stop(bq28z_sw_i2c_t *bus) {
    bq28z_status_t st;
    bus->gpio.sda_set(bus->gpio.ctx, false);
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    st = wait_scl_high(bus);
    if (st != BQ28Z_OK) {
        /* Always release SDA open-drain line even on SCL stretch timeout */
        bus->gpio.sda_set(bus->gpio.ctx, true);
        return st;
    }
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    bus->gpio.sda_set(bus->gpio.ctx, true);
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    return BQ28Z_OK;
}

static bq28z_status_t sw_write_byte(bq28z_sw_i2c_t *bus, uint8_t byte, bool *acked) {
    bq28z_status_t st;
    for (uint8_t mask = 0x80u; mask != 0u; mask >>= 1u) {
        bus->gpio.sda_set(bus->gpio.ctx, (byte & mask) != 0u);
        bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
        st = wait_scl_high(bus);
        if (st != BQ28Z_OK) {
            return st;
        }
        bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
        bus->gpio.scl_set(bus->gpio.ctx, false);
        bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    }

    bus->gpio.sda_set(bus->gpio.ctx, true);
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    st = wait_scl_high(bus);
    if (st != BQ28Z_OK) {
        return st;
    }
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    *acked = !bus->gpio.sda_read(bus->gpio.ctx);
    bus->gpio.scl_set(bus->gpio.ctx, false);
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    return BQ28Z_OK;
}

static bq28z_status_t sw_read_byte(bq28z_sw_i2c_t *bus, bool send_ack, uint8_t *out) {
    uint8_t val = 0u;
    bq28z_status_t st;
    bus->gpio.sda_set(bus->gpio.ctx, true);
    for (uint8_t i = 0u; i < 8u; ++i) {
        val <<= 1u;
        bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
        st = wait_scl_high(bus);
        if (st != BQ28Z_OK) {
            return st;
        }
        bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
        if (bus->gpio.sda_read(bus->gpio.ctx)) {
            val |= 1u;
        }
        bus->gpio.scl_set(bus->gpio.ctx, false);
        bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    }

    bus->gpio.sda_set(bus->gpio.ctx, !send_ack);
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    st = wait_scl_high(bus);
    if (st != BQ28Z_OK) {
        bus->gpio.sda_set(bus->gpio.ctx, true);
        return st;
    }
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    bus->gpio.scl_set(bus->gpio.ctx, false);
    /* Hold SDA low briefly after SCL falling edge to satisfy t_HD;DAT and avoid false STOP */
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    bus->gpio.sda_set(bus->gpio.ctx, true);
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    *out = val;
    return BQ28Z_OK;
}

bq28z_status_t bq28z_sw_i2c_init(bq28z_sw_i2c_t *bus, const bq28z_sw_i2c_gpio_t *gpio,
                                 uint32_t half_period_us, uint32_t stretch_timeout_us) {
    if (!bus || !gpio || !gpio->scl_set || !gpio->scl_read ||
        !gpio->sda_set || !gpio->sda_read || !gpio->delay_us) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    bus->gpio = *gpio;
    bus->half_period_us = half_period_us ? half_period_us : 5u;
    bus->stretch_timeout_us = stretch_timeout_us ? stretch_timeout_us : 500000u;
    bus->gpio.sda_set(bus->gpio.ctx, true);
    bus->gpio.scl_set(bus->gpio.ctx, true);
    return BQ28Z_OK;
}

bq28z_status_t bq28z_sw_i2c_recover(void *user_ctx) {
    bq28z_sw_i2c_t *bus = (bq28z_sw_i2c_t *)user_ctx;
    bq28z_status_t st;
    if (!bus) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    bus->gpio.sda_set(bus->gpio.ctx, true);
    /* 9 SCL pulses release a slave holding SDA low mid-byte */
    for (uint8_t i = 0u; i < 9u; ++i) {
        bus->gpio.scl_set(bus->gpio.ctx, false);
        bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
        bus->gpio.scl_set(bus->gpio.ctx, true);
        bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
        if (bus->gpio.sda_read(bus->gpio.ctx)) {
            break;
        }
    }
    /* Pull SCL low before sw_stop() so SDA low does not create an extra START */
    bus->gpio.scl_set(bus->gpio.ctx, false);
    bus->gpio.delay_us(bus->gpio.ctx, bus->half_period_us);
    st = sw_stop(bus);
    if (st != BQ28Z_OK) {
        return st;
    }
    return (bus->gpio.scl_read(bus->gpio.ctx) && bus->gpio.sda_read(bus->gpio.ctx))
               ? BQ28Z_OK
               : BQ28Z_ERR_I2C_BUS;
}

bq28z_status_t bq28z_sw_i2c_write(void *user_ctx, uint8_t addr7,
                                  const uint8_t *tx, size_t tx_len) {
    bq28z_sw_i2c_t *bus = (bq28z_sw_i2c_t *)user_ctx;
    bool acked = false;
    bq28z_status_t st;

    if (!bus || (!tx && tx_len > 0u)) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    st = sw_start(bus);
    if (st != BQ28Z_OK) {
        return st;
    }
    st = sw_write_byte(bus, (uint8_t)(addr7 << 1u), &acked);
    if (st != BQ28Z_OK || !acked) {
        (void)sw_stop(bus);
        return (st != BQ28Z_OK) ? st : BQ28Z_ERR_I2C_NACK;
    }
    for (size_t i = 0u; i < tx_len; ++i) {
        st = sw_write_byte(bus, tx[i], &acked);
        if (st != BQ28Z_OK || !acked) {
            (void)sw_stop(bus);
            return (st != BQ28Z_OK) ? st : BQ28Z_ERR_I2C_NACK;
        }
    }
    return sw_stop(bus);
}

bq28z_status_t bq28z_sw_i2c_read(void *user_ctx, uint8_t addr7,
                                 uint8_t *rx, size_t rx_len) {
    bq28z_sw_i2c_t *bus = (bq28z_sw_i2c_t *)user_ctx;
    bool acked = false;
    bq28z_status_t st;

    if (!bus || !rx || rx_len == 0u) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    st = sw_start(bus);
    if (st != BQ28Z_OK) {
        return st;
    }
    st = sw_write_byte(bus, (uint8_t)((addr7 << 1u) | 1u), &acked);
    if (st != BQ28Z_OK || !acked) {
        (void)sw_stop(bus);
        return (st != BQ28Z_OK) ? st : BQ28Z_ERR_I2C_NACK;
    }
    for (size_t i = 0u; i < rx_len; ++i) {
        st = sw_read_byte(bus, (i + 1u) < rx_len, &rx[i]);
        if (st != BQ28Z_OK) {
            (void)sw_stop(bus);
            return st;
        }
    }
    return sw_stop(bus);
}

bq28z_status_t bq28z_sw_i2c_write_read(void *user_ctx, uint8_t addr7,
                                       const uint8_t *tx, size_t tx_len,
                                       uint8_t *rx, size_t rx_len) {
    bq28z_sw_i2c_t *bus = (bq28z_sw_i2c_t *)user_ctx;
    bool acked = false;
    bq28z_status_t st;

    if (!bus || !tx || tx_len == 0u || !rx || rx_len == 0u) {
        return BQ28Z_ERR_INVALID_ARG;
    }
    st = sw_start(bus);
    if (st != BQ28Z_OK) {
        return st;
    }
    st = sw_write_byte(bus, (uint8_t)(addr7 << 1u), &acked);
    if (st != BQ28Z_OK || !acked) {
        (void)sw_stop(bus);
        return (st != BQ28Z_OK) ? st : BQ28Z_ERR_I2C_NACK;
    }
    for (size_t i = 0u; i < tx_len; ++i) {
        st = sw_write_byte(bus, tx[i], &acked);
        if (st != BQ28Z_OK || !acked) {
            (void)sw_stop(bus);
            return (st != BQ28Z_OK) ? st : BQ28Z_ERR_I2C_NACK;
        }
    }
    /* Repeated START */
    st = sw_start(bus);
    if (st != BQ28Z_OK) {
        (void)sw_stop(bus);
        return st;
    }
    st = sw_write_byte(bus, (uint8_t)((addr7 << 1u) | 1u), &acked);
    if (st != BQ28Z_OK || !acked) {
        (void)sw_stop(bus);
        return (st != BQ28Z_OK) ? st : BQ28Z_ERR_I2C_NACK;
    }
    for (size_t i = 0u; i < rx_len; ++i) {
        st = sw_read_byte(bus, (i + 1u) < rx_len, &rx[i]);
        if (st != BQ28Z_OK) {
            (void)sw_stop(bus);
            return st;
        }
    }
    return sw_stop(bus);
}
