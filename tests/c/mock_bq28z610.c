#include "mock_bq28z610.h"
#include <string.h>

static void wr16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
}

static void wr32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)((v >> 16u) & 0xFFu);
    p[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

static uint16_t rd16_le(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static uint8_t mac_csum(const uint8_t *buf, size_t len) {
    uint8_t s = 0u;
    for (size_t i = 0u; i < len; ++i) {
        s = (uint8_t)(s + buf[i]);
    }
    return (uint8_t)(0xFFu - s);
}

void mock_bq28z610_init(mock_bq28z610_t *dev, uint32_t unseal_key, uint32_t full_access_key) {
    memset(dev, 0, sizeof(*dev));
    memset(dev->df, 0xFF, sizeof(dev->df));
    memset(dev->if_mem, 0xFF, sizeof(dev->if_mem));
    memset(dev->ifib, 0xFF, sizeof(dev->ifib));

    /* Valid firmware signature 0x5AAF at IFIB offset 0 */
    dev->ifib[0] = 0xAFu;
    dev->ifib[1] = 0x5Au;

    /* Populate verified bq28z610 v0.17 default DF values */
    wr16_le(&dev->df[0x0069u], 0x0001u); /* Serial Number */
    dev->df[0x006Bu] = 17u;
    memcpy(&dev->df[0x006Cu], "Texas Instruments", 17u);
    dev->df[0x0080u] = 8u;
    memcpy(&dev->df[0x0081u], "bq28z610", 8u);
    wr16_le(&dev->df[0x0206u], 4400u);   /* Qmax Cell 1 */
    wr16_le(&dev->df[0x0208u], 4400u);   /* Qmax Cell 2 */
    wr16_le(&dev->df[0x020Au], 4400u);   /* Qmax Pack */
    dev->df[0x020Eu] = 0x06u;            /* Update Status */
    wr16_le(&dev->df[0x0240u], 12u);     /* Cycle Count */
    dev->df[0x0600u] = 0x20u;            /* FET Options */
    dev->df[0x0602u] = 0x01u;            /* I2C Configuration */
    wr16_le(&dev->df[0x062Au], 4400u);   /* Design Capacity mAh */
    wr16_le(&dev->df[0x062Cu], 6336u);   /* Design Capacity cWh */
    wr16_le(&dev->df[0x062Eu], 7200u);   /* Design Voltage */
    wr16_le(&dev->df[0x066Eu], 4200u);   /* Std Temp Charging Voltage */
    wr16_le(&dev->df[0x0670u], 1980u);   /* Std Temp Charging Current Low */
    wr16_le(&dev->df[0x0672u], 4004u);   /* Std Temp Charging Current Med */
    wr16_le(&dev->df[0x0674u], 2992u);   /* Std Temp Charging Current High */
    dev->df[0x069Bu] = 0x11u;            /* DA Configuration */
    dev->df[0x06AFu] = 0x57u;            /* Enabled Protections A */
    dev->df[0x06B0u] = 0x35u;            /* Enabled Protections B */
    dev->df[0x06B1u] = 0x14u;            /* Enabled Protections C */
    dev->df[0x06B2u] = 0x0Cu;            /* Enabled Protections D */
    dev->df[0x06FCu] = 0x00u;            /* Enabled PF A */
    dev->df[0x06FDu] = 0x00u;            /* Enabled PF B */
    dev->df[0x06FEu] = 0x00u;            /* Enabled PF C */

    dev->sec_state = BQ28Z_SEC_SEALED;
    dev->in_rom = false;
    dev->unseal_key = unseal_key;
    dev->full_access_key = full_access_key;
    dev->power_safe = true;
}

static void fill_mac_response(mock_bq28z610_t *dev, uint16_t cmd) {
    memset(dev->mac_buf, 0, sizeof(dev->mac_buf));
    dev->mac_len = 0u;
    dev->mac_last_cmd = cmd;

    if (cmd >= 0x4000u && cmd < 0x6000u) {
        size_t off = (size_t)(cmd - 0x4000u);
        size_t avail = sizeof(dev->df) - off;
        size_t n = avail < 32u ? avail : 32u;
        memcpy(dev->mac_buf, &dev->df[off], n);
        dev->mac_len = (uint8_t)n;
        return;
    }

    switch (cmd) {
        case 0x0001u:
            wr16_le(dev->mac_buf, 0x2610u);
            dev->mac_len = 2u;
            break;
        case 0x0002u:
            /* Big-endian: 2610 0017 0016 0000 0385 02 0A */
            dev->mac_buf[0] = 0x26u; dev->mac_buf[1] = 0x10u;
            dev->mac_buf[2] = 0x00u; dev->mac_buf[3] = 0x17u;
            dev->mac_buf[4] = 0x00u; dev->mac_buf[5] = 0x16u;
            dev->mac_buf[6] = 0x00u; dev->mac_buf[7] = 0x00u;
            dev->mac_buf[8] = 0x03u; dev->mac_buf[9] = 0x85u;
            dev->mac_buf[10] = 0x02u; dev->mac_buf[11] = 0x0Au;
            dev->mac_len = 12u;
            break;
        case 0x0003u:
            wr16_le(dev->mac_buf, 0x00A1u);
            dev->mac_len = 2u;
            break;
        case 0x0006u:
            wr16_le(dev->mac_buf, 0x1210u);
            dev->mac_len = 2u;
            break;
        case 0x0035u:
            if (dev->sec_state == BQ28Z_SEC_FULL_ACCESS) {
                wr32_le(&dev->mac_buf[0], dev->unseal_key);
                wr32_le(&dev->mac_buf[4], dev->full_access_key);
                dev->mac_len = 8u;
            }
            break;
        case 0x0050u:
        case 0x0051u:
        case 0x0052u:
        case 0x0053u:
            wr32_le(dev->mac_buf, 0u);
            dev->mac_len = 4u;
            break;
        case 0x0054u: {
            /* SEC1:SEC0 at bits 9:8, CHG=1(bit2), DSG=1(bit1) */
            uint32_t op = 0x00000006u | (((uint32_t)dev->sec_state & 0x03u) << 8u);
            wr32_le(dev->mac_buf, op);
            dev->mac_len = 4u;
            break;
        }
        case 0x0055u:
            wr32_le(dev->mac_buf, 0x00000002u);
            dev->mac_len = 4u;
            break;
        case 0x0056u:
            wr32_le(dev->mac_buf, 0x000000C0u);
            dev->mac_len = 4u;
            break;
        case 0x0057u:
            wr16_le(dev->mac_buf, 0x0018u);
            dev->mac_len = 2u;
            break;
        case 0x0070u:
            memcpy(dev->mac_buf, "TI-BQ28Z610-SIM", 15u);
            dev->mac_len = 15u;
            break;
        case 0x0071u:
            wr16_le(&dev->mac_buf[0], 3920u);   /* Cell 1 mV */
            wr16_le(&dev->mac_buf[2], 3920u);   /* Cell 2 mV */
            wr16_le(&dev->mac_buf[8], 7840u);   /* BAT mV */
            wr16_le(&dev->mac_buf[10], 7835u);  /* PACK mV */
            wr16_le(&dev->mac_buf[12], (uint16_t)(int16_t)-520);
            wr16_le(&dev->mac_buf[14], (uint16_t)(int16_t)-520);
            wr16_le(&dev->mac_buf[20], (uint16_t)(int16_t)-204);
            wr16_le(&dev->mac_buf[22], (uint16_t)(int16_t)-204);
            wr16_le(&dev->mac_buf[28], (uint16_t)(int16_t)-408);
            wr16_le(&dev->mac_buf[30], (uint16_t)(int16_t)-405);
            dev->mac_len = 32u;
            break;
        case 0x0072u:
            wr16_le(&dev->mac_buf[0], 2985u);
            wr16_le(&dev->mac_buf[2], 2970u);
            wr16_le(&dev->mac_buf[4], 2975u);
            wr16_le(&dev->mac_buf[6], 2990u);
            dev->mac_len = 8u;
            break;
        case 0x0073u:
            wr16_le(&dev->mac_buf[0], 3400u);
            wr16_le(&dev->mac_buf[2], 4900u);
            wr16_le(&dev->mac_buf[4], 4380u);
            wr16_le(&dev->mac_buf[6], 6300u);
            wr16_le(&dev->mac_buf[8], 2975u);
            wr16_le(&dev->mac_buf[10], 2960u);
            wr16_le(&dev->mac_buf[12], 1000u);
            wr16_le(&dev->mac_buf[14], 45u);
            wr16_le(&dev->mac_buf[16], 1200u);
            wr16_le(&dev->mac_buf[18], 1210u);
            wr16_le(&dev->mac_buf[20], rd16_le(&dev->df[0x0206u]));
            wr16_le(&dev->mac_buf[22], rd16_le(&dev->df[0x0208u]));
            wr32_le(&dev->mac_buf[24], 3600u);
            dev->mac_len = 28u;
            break;
        default:
            dev->mac_len = 0u;
            break;
    }
}

static uint16_t std_reg_word(mock_bq28z610_t *dev, uint8_t reg) {
    switch (reg) {
        case 0x02u: return (uint16_t)(int16_t)-500;
        case 0x04u: return 410u;
        case 0x06u: return 2985u;
        case 0x08u: return 7840u;
        case 0x0Au: return 0x00C0u;
        case 0x0Cu: return (uint16_t)(int16_t)-520;
        case 0x10u: return 3432u;
        case 0x12u: return 4350u;
        case 0x14u: return 2000u;
        case 0x15u: return 8400u;
        case 0x16u: return 396u;
        case 0x18u: return 0xFFFFu;
        case 0x1Au: return (uint16_t)(int16_t)-15;
        case 0x1Cu: return rd16_le(&dev->df[0x0069u]);
        case 0x1Eu: return (uint16_t)(int16_t)-2000;
        case 0x20u: return 102u;
        case 0x22u: return (uint16_t)(int16_t)-408;
        case 0x24u: return 300u;
        case 0x26u: return 4000u;
        case 0x2Au: return rd16_le(&dev->df[0x0240u]);
        case 0x2Cu: return 78u;
        case 0x2Eu: return 98u;
        case 0x3Cu: return rd16_le(&dev->df[0x062Au]);
        default:    return 0u;
    }
}

static void handle_normal_mac_cmd(mock_bq28z610_t *dev, uint16_t word) {
    if (dev->key_word1_pending) {
        uint32_t elapsed = dev->tick_ms - dev->key_word1_tick_ms;
        uint32_t combined = (uint32_t)dev->key_word1 | ((uint32_t)word << 16u);
        dev->key_word1_pending = false;
        if (elapsed < 4000u) {
            if (dev->sec_state == BQ28Z_SEC_SEALED && combined == dev->unseal_key) {
                dev->sec_state = BQ28Z_SEC_UNSEALED;
                return;
            }
            if (dev->sec_state == BQ28Z_SEC_UNSEALED && combined == dev->full_access_key) {
                dev->sec_state = BQ28Z_SEC_FULL_ACCESS;
                return;
            }
        }
    }

    if ((dev->sec_state == BQ28Z_SEC_SEALED && word == (uint16_t)(dev->unseal_key & 0xFFFFu)) ||
        (dev->sec_state == BQ28Z_SEC_UNSEALED && word == (uint16_t)(dev->full_access_key & 0xFFFFu))) {
        dev->key_word1_pending = true;
        dev->key_word1 = word;
        dev->key_word1_tick_ms = dev->tick_ms;
        if (dev->inject_inter_word_delay_ms > 0u) {
            dev->tick_ms += dev->inject_inter_word_delay_ms;
        }
        return;
    }

    if ((!dev->use_legacy_seal_only && word == 0x0040u) || word == 0x0030u) {
        dev->sec_state = BQ28Z_SEC_SEALED;
        return;
    }
    if (word == 0x0041u) {
        dev->reset_count += 1u;
        return;
    }
    if (word == 0x0029u) {
        dev->pf_clear_count += 1u;
        return;
    }
    if (word == 0x0022u) {
        dev->fet_ctrl_count += 1u;
        return;
    }
    if (word == 0x0021u) {
        dev->gauge_en_count += 1u;
        return;
    }
    if ((word == 0x0F00u || word == 0x0033u) && dev->sec_state == BQ28Z_SEC_FULL_ACCESS) {
        dev->in_rom = true;
        return;
    }

    fill_mac_response(dev, word);
}

static bq28z_status_t mock_i2c_write(void *u, uint8_t addr7, const uint8_t *tx, size_t len) {
    mock_bq28z610_t *dev = (mock_bq28z610_t *)u;
    if (dev->inject_bus_fault_once) {
        dev->inject_bus_fault_once = false;
        return BQ28Z_ERR_I2C_BUS;
    }

    if (dev->in_rom) {
        if (addr7 != 0x0Bu || len == 0u) {
            return BQ28Z_ERR_I2C_NACK;
        }
        uint8_t op = tx[0];
        if (op == 0x00u && len >= 3u) {
            dev->rom_offset = rd16_le(&tx[1]);
        } else if (op == 0x09u && len >= 3u) {
            dev->rom_ctrl_reg = rd16_le(&tx[1]);
        } else if (op == 0x0Au && len >= 3u) {
            if (dev->rom_ctrl_reg == 0x0002u) {
                dev->rom_bank = rd16_le(&tx[1]);
            }
        } else if (op == 0x1Au && len >= 3u) {
            dev->rom_unlocked = (rd16_le(&tx[1]) == 0x83DEu);
        } else if (op == 0x11u && len >= 3u && rd16_le(&tx[1]) == 0x83DEu) {
            memset(dev->df, 0xFF, sizeof(dev->df));
        } else if (op == 0x07u && len >= 3u && rd16_le(&tx[1]) == 0x83DEu) {
            memset(dev->if_mem, 0xFF, sizeof(dev->if_mem));
        } else if (op == 0x06u && len >= 3u && dev->rom_unlocked) {
            dev->rom_unlocked = false;
            if (dev->rom_bank == 0x00B8u) {
                memset(dev->ifib, 0xFF, sizeof(dev->ifib));
            }
        } else if (op == 0x0Fu && len >= 4u) {
            uint8_t cnt = tx[1];
            uint16_t addr = rd16_le(&tx[2]);
            size_t dlen = (size_t)(cnt - 2u);
            if (addr >= 0x4000u && (size_t)(addr - 0x4000u) + dlen <= sizeof(dev->df)) {
                memcpy(&dev->df[addr - 0x4000u], &tx[4], dlen);
            }
        } else if (op == 0x05u && len >= 4u) {
            uint8_t cnt = tx[1];
            uint16_t off = rd16_le(&tx[2]);
            size_t dlen = (size_t)(cnt - 2u);
            if (dev->rom_bank == 0x00B8u) {
                if ((size_t)off + dlen <= sizeof(dev->ifib)) {
                    memcpy(&dev->ifib[off], &tx[4], dlen);
                }
            } else {
                if ((size_t)off + dlen <= sizeof(dev->if_mem)) {
                    memcpy(&dev->if_mem[off], &tx[4], dlen);
                }
            }
        } else if (op == 0x08u) {
            if (dev->ifib[0] == 0xAFu && dev->ifib[1] == 0x5Au) {
                dev->in_rom = false;
            }
        }
        return BQ28Z_OK;
    }

    if (addr7 != 0x55u || len == 0u) {
        return BQ28Z_ERR_I2C_NACK;
    }
    if (tx[0] == 0x3Eu && len >= 3u) {
        uint16_t cmd = rd16_le(&tx[1]);
        if (len == 3u) {
            handle_normal_mac_cmd(dev, cmd);
        } else {
            dev->mac_last_cmd = cmd;
            dev->mac_staged_len = len - 3u;
            if (dev->mac_staged_len > 32u) {
                dev->mac_staged_len = 32u;
            }
            memcpy(dev->mac_staged_data, &tx[3], dev->mac_staged_len);
        }
        return BQ28Z_OK;
    }
    if (tx[0] == 0x60u && len >= 3u) {
        uint8_t csum = tx[1];
        uint8_t tlen = tx[2];
        uint8_t tmp[34];
        wr16_le(tmp, dev->mac_last_cmd);
        memcpy(&tmp[2], dev->mac_staged_data, dev->mac_staged_len);
        if (tlen != (uint8_t)(dev->mac_staged_len + 4u) ||
            csum != mac_csum(tmp, 2u + dev->mac_staged_len)) {
            return BQ28Z_ERR_CHECKSUM;
        }
        if (dev->sec_state == BQ28Z_SEC_SEALED) {
            return BQ28Z_ERR_SECURITY;
        }
        if (dev->mac_last_cmd >= 0x4000u && dev->mac_last_cmd < 0x6000u) {
            size_t off = (size_t)(dev->mac_last_cmd - 0x4000u);
            if (off + dev->mac_staged_len <= sizeof(dev->df)) {
                memcpy(&dev->df[off], dev->mac_staged_data, dev->mac_staged_len);
            }
        } else if (dev->mac_last_cmd == 0x0035u &&
                   dev->sec_state == BQ28Z_SEC_FULL_ACCESS &&
                   dev->mac_staged_len == 8u) {
            dev->unseal_key = (uint32_t)dev->mac_staged_data[0] |
                              ((uint32_t)dev->mac_staged_data[1] << 8u) |
                              ((uint32_t)dev->mac_staged_data[2] << 16u) |
                              ((uint32_t)dev->mac_staged_data[3] << 24u);
            dev->full_access_key = (uint32_t)dev->mac_staged_data[4] |
                                   ((uint32_t)dev->mac_staged_data[5] << 8u) |
                                   ((uint32_t)dev->mac_staged_data[6] << 16u) |
                                   ((uint32_t)dev->mac_staged_data[7] << 24u);
        }
        return BQ28Z_OK;
    }
    return BQ28Z_OK;
}

static bq28z_status_t mock_i2c_read(void *u, uint8_t addr7, uint8_t *rx, size_t len) {
    (void)u; (void)addr7;
    memset(rx, 0, len);
    return BQ28Z_OK;
}

static bq28z_status_t mock_i2c_write_read(void *u, uint8_t addr7,
                                          const uint8_t *tx, size_t tx_len,
                                          uint8_t *rx, size_t rx_len) {
    mock_bq28z610_t *dev = (mock_bq28z610_t *)u;
    if (dev->inject_bus_fault_once) {
        dev->inject_bus_fault_once = false;
        return BQ28Z_ERR_I2C_BUS;
    }

    if (dev->in_rom) {
        if (addr7 != 0x0Bu || tx_len < 1u) {
            return BQ28Z_ERR_I2C_NACK;
        }
        uint8_t op = tx[0];
        if (op == 0x0Du && rx_len >= 2u) {
            wr16_le(rx, 0x9002u);
            return BQ28Z_OK;
        }
        if (op == 0x0Eu && rx_len >= 33u) {
            rx[0] = 32u;
            size_t off = (dev->rom_offset >= 0x4000u) ? (size_t)(dev->rom_offset - 0x4000u) : 0u;
            if (off + 32u <= sizeof(dev->df)) {
                memcpy(&rx[1], &dev->df[off], 32u);
            }
            return BQ28Z_OK;
        }
        if (op == 0x02u && rx_len >= 33u) {
            rx[0] = 32u;
            if (dev->rom_bank == 0x00B8u) {
                if ((size_t)dev->rom_offset + 32u <= sizeof(dev->ifib)) {
                    memcpy(&rx[1], &dev->ifib[dev->rom_offset], 32u);
                }
            } else {
                if ((size_t)dev->rom_offset + 32u <= sizeof(dev->if_mem)) {
                    memcpy(&rx[1], &dev->if_mem[dev->rom_offset], 32u);
                }
            }
            return BQ28Z_OK;
        }
        return BQ28Z_ERR_I2C_NACK;
    }

    if (addr7 != 0x55u || tx_len < 1u) {
        return BQ28Z_ERR_I2C_NACK;
    }
    uint8_t reg = tx[0];
    if (reg == 0x3Eu && rx_len == 36u) {
        memset(rx, 0, 36u);
        wr16_le(&rx[0], dev->mac_last_cmd);
        memcpy(&rx[2], dev->mac_buf, dev->mac_len);
        rx[34] = mac_csum(rx, (size_t)(2u + dev->mac_len));
        rx[35] = (uint8_t)(dev->mac_len + 4u);
        return BQ28Z_OK;
    }

    for (size_t i = 0u; i + 1u < rx_len; i += 2u) {
        uint16_t w = std_reg_word(dev, (uint8_t)(reg + i));
        wr16_le(&rx[i], w);
    }
    return BQ28Z_OK;
}

static bq28z_status_t mock_bus_recover(void *u) {
    mock_bq28z610_t *dev = (mock_bq28z610_t *)u;
    dev->bus_recover_count += 1u;
    return BQ28Z_OK;
}

static void mock_delay_ms(void *u, uint32_t ms) {
    mock_bq28z610_t *dev = (mock_bq28z610_t *)u;
    dev->tick_ms += ms;
}

static uint32_t mock_get_tick_ms(void *u) {
    mock_bq28z610_t *dev = (mock_bq28z610_t *)u;
    return dev->tick_ms;
}

static void mock_pres_set(void *u, bool assert_low) {
    mock_bq28z610_t *dev = (mock_bq28z610_t *)u;
    dev->pres_asserted_low = assert_low;
}

static bool mock_power_is_safe(void *u) {
    mock_bq28z610_t *dev = (mock_bq28z610_t *)u;
    return dev->power_safe;
}

void mock_bq28z610_bind_hal(mock_bq28z610_t *dev, bq28z_hal_t *hal_out) {
    hal_out->i2c_write = mock_i2c_write;
    hal_out->i2c_read = mock_i2c_read;
    hal_out->i2c_write_read = mock_i2c_write_read;
    hal_out->i2c_bus_recover = mock_bus_recover;
    hal_out->delay_ms = mock_delay_ms;
    hal_out->get_tick_ms = mock_get_tick_ms;
    hal_out->pres_set = mock_pres_set;
    hal_out->power_is_safe = mock_power_is_safe;
    hal_out->user_ctx = dev;
}
