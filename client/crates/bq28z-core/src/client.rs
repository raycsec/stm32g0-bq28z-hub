use crate::error::{Error, Result};
#[cfg(feature = "rom-ops")]
use crate::profile::RomRegionKind;
use crate::profile::{ChipProfile, ProfileRegistry};
use crate::protocol::{encode_frame, read_frame, Command, PROTO_MAX_PAYLOAD, PROTO_RESP_MASK};
#[cfg(feature = "rom-ops")]
use crate::srec::SrecImage;
use crate::transport::Transport;
use serde::Serialize;
use std::time::Duration;

const MAX_STALE_FRAMES: usize = 4;

#[derive(Debug, Clone, Serialize)]
pub struct PingResponse {
    pub proto_ver: u8,
    pub device_type: u16,
    pub fw_version: u16,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
pub struct SlotStatus {
    pub active_slot: u8,
    pub slot_count: u8,
}

#[derive(Debug, Clone, Serialize)]
pub struct HandshakeResponse {
    pub compiled_caps: u32,
    pub active_caps: u32,
    pub negotiated_max_payload: u16,
    pub arena_bytes_claimed: u16,
}

#[derive(Debug, Clone, Serialize)]
pub struct StdInfo {
    pub at_rate_ma: i16,
    pub at_rate_tte_min: u16,
    pub temp_01k: u16,
    pub voltage_mv: u16,
    pub battery_status: u16,
    pub current_ma: i16,
    pub remaining_cap_mah: u16,
    pub full_charge_cap_mah: u16,
    pub charging_current_ma: u16,
    pub charging_voltage_mv: u16,
    pub avg_tte_min: u16,
    pub avg_ttf_min: u16,
    pub standby_current_ma: i16,
    pub standby_tte_min: u16,
    pub max_load_current_ma: i16,
    pub max_load_tte_min: u16,
    pub avg_power_10mw: i16,
    pub btp_discharge_set_mah: u16,
    pub btp_charge_set_mah: u16,
    pub cycle_count: u16,
    pub rsoc_pct: u16,
    pub soh_pct: u16,
    pub design_cap_mah: u16,
}

#[derive(Debug, Clone, Serialize)]
pub struct ExtStatus {
    pub device_type: u16,
    pub fw_version: u16,
    pub fw_build: u16,
    pub hw_version: u16,
    pub chem_id: u16,
    pub safety_alert: u32,
    pub safety_status: u32,
    pub pf_alert: u32,
    pub pf_status: u32,
    pub operation_status: u32,
    pub charging_status: u32,
    pub gauging_status: u32,
    pub manufacturing_status: u16,
    pub sec_state: u8,
    pub cell1_mv: u16,
    pub cell2_mv: u16,
    pub bat_mv: u16,
    pub pack_mv: u16,
    pub cell1_ma: i16,
    pub cell2_ma: i16,
    pub power_10mw: i16,
    pub avg_power_10mw: i16,
    pub int_temp_01k: u16,
    pub ts1_temp_01k: u16,
    pub cell_temp_01k: u16,
    pub fet_temp_01k: u16,
    pub qmax_cell1_mah: u16,
    pub qmax_cell2_mah: u16,
    pub dod0_cell1: u16,
    pub dod0_cell2: u16,
    pub state_time_s: u32,
    pub serial_number: u16,
    pub manufacturer_name: String,
    pub device_name: String,
}

pub struct Bq28zClient<T: Transport> {
    transport: T,
    profile: ChipProfile,
    seq: u8,
    max_retries: usize,
    max_payload: usize,
}

fn rd_u16(b: &[u8], off: usize) -> u16 {
    u16::from_le_bytes([b[off], b[off + 1]])
}

fn rd_i16(b: &[u8], off: usize) -> i16 {
    i16::from_le_bytes([b[off], b[off + 1]])
}

fn rd_u32(b: &[u8], off: usize) -> u32 {
    u32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}

fn rd_cstr(b: &[u8]) -> String {
    let end = b.iter().position(|&c| c == 0).unwrap_or(b.len());
    String::from_utf8_lossy(&b[..end]).trim_end().to_string()
}

fn is_idempotent(cmd: Command) -> bool {
    matches!(
        cmd,
        Command::Ping
            | Command::Handshake
            | Command::GetInfo
            | Command::GetExtStatus
            | Command::ReadDf
            | Command::RomDump
    )
}

impl<T: Transport> Bq28zClient<T> {
    pub fn new(transport: T, profile: ChipProfile) -> Self {
        Self {
            transport,
            profile,
            seq: 0,
            max_retries: 2,
            max_payload: PROTO_MAX_PAYLOAD,
        }
    }

    pub fn with_default_profile(transport: T) -> Result<Self> {
        let reg = ProfileRegistry::builtin()?;
        let prof = reg.default_profile()?.clone();
        Ok(Self::new(transport, prof))
    }

    pub fn profile(&self) -> &ChipProfile {
        &self.profile
    }

    fn exchange(&mut self, cmd: Command, req_payload: &[u8]) -> Result<Vec<u8>> {
        let expected_resp_cmd = (cmd as u8) | PROTO_RESP_MASK;
        let attempts = if is_idempotent(cmd) {
            self.max_retries + 1
        } else {
            1
        };

        let mut last_err = Error::Timeout;
        for _ in 0..attempts {
            self.seq = self.seq.wrapping_add(1);
            let seq = self.seq;
            let frame_bytes = encode_frame(cmd as u8, seq, req_payload)?;
            self.transport.write_all(&frame_bytes)?;

            let mut stale = 0usize;
            loop {
                match read_frame(&mut self.transport) {
                    Ok(resp) => {
                        if resp.seq != seq {
                            stale += 1;
                            if stale <= MAX_STALE_FRAMES {
                                continue;
                            }
                            return Err(Error::SeqMismatch {
                                expected: seq,
                                actual: resp.seq,
                            });
                        }
                        if resp.cmd != expected_resp_cmd {
                            return Err(Error::Protocol(format!(
                                "unexpected response cmd 0x{:02X} (expected 0x{:02X})",
                                resp.cmd, expected_resp_cmd
                            )));
                        }
                        if resp.payload.len() < 2 {
                            return Err(Error::Protocol("response missing status header".into()));
                        }
                        let status = rd_i16(&resp.payload, 0);
                        Error::from_device_status(status)?;
                        return Ok(resp.payload[2..].to_vec());
                    }
                    Err(e @ Error::CrcMismatch { .. }) | Err(e @ Error::Timeout) => {
                        last_err = e;
                        break;
                    }
                    Err(e) => return Err(e),
                }
            }
        }
        Err(last_err)
    }

    pub fn ping(&mut self) -> Result<PingResponse> {
        let d = self.exchange(Command::Ping, &[])?;
        if d.len() < 5 {
            return Err(Error::Protocol("short PING response".into()));
        }
        Ok(PingResponse {
            proto_ver: d[0],
            device_type: rd_u16(&d, 1),
            fw_version: rd_u16(&d, 3),
        })
    }

    pub fn handshake(&mut self, wanted_caps: u32, max_payload: u16) -> Result<HandshakeResponse> {
        let mut req = Vec::with_capacity(6);
        req.extend_from_slice(&wanted_caps.to_le_bytes());
        req.extend_from_slice(&max_payload.to_le_bytes());
        let d = self.exchange(Command::Handshake, &req)?;
        if d.len() < 12 {
            return Err(Error::Protocol("short HANDSHAKE response".into()));
        }
        let resp = HandshakeResponse {
            compiled_caps: rd_u32(&d, 0),
            active_caps: rd_u32(&d, 4),
            negotiated_max_payload: rd_u16(&d, 8),
            arena_bytes_claimed: rd_u16(&d, 10),
        };
        if resp.negotiated_max_payload >= 14 {
            self.max_payload = (resp.negotiated_max_payload as usize).min(PROTO_MAX_PAYLOAD);
        }
        Ok(resp)
    }

    pub fn disconnect(&mut self) -> Result<()> {
        self.exchange(Command::Disconnect, &[])?;
        self.max_payload = PROTO_MAX_PAYLOAD;
        Ok(())
    }

    pub fn select_slot(&mut self, slot_id: Option<u8>) -> Result<SlotStatus> {
        let req = match slot_id {
            Some(id) => vec![id],
            None => Vec::new(),
        };
        let d = self.exchange(Command::SelectSlot, &req)?;
        if d.len() < 2 {
            return Err(Error::Protocol("short SELECT_SLOT response".into()));
        }
        Ok(SlotStatus {
            active_slot: d[0],
            slot_count: d[1],
        })
    }

    pub fn get_info(&mut self) -> Result<StdInfo> {
        let d = self.exchange(Command::GetInfo, &[])?;
        if d.len() < 46 {
            return Err(Error::Protocol("short GET_INFO response".into()));
        }
        Ok(StdInfo {
            at_rate_ma: rd_i16(&d, 0),
            at_rate_tte_min: rd_u16(&d, 2),
            temp_01k: rd_u16(&d, 4),
            voltage_mv: rd_u16(&d, 6),
            battery_status: rd_u16(&d, 8),
            current_ma: rd_i16(&d, 10),
            remaining_cap_mah: rd_u16(&d, 12),
            full_charge_cap_mah: rd_u16(&d, 14),
            charging_current_ma: rd_u16(&d, 16),
            charging_voltage_mv: rd_u16(&d, 18),
            avg_tte_min: rd_u16(&d, 20),
            avg_ttf_min: rd_u16(&d, 22),
            standby_current_ma: rd_i16(&d, 24),
            standby_tte_min: rd_u16(&d, 26),
            max_load_current_ma: rd_i16(&d, 28),
            max_load_tte_min: rd_u16(&d, 30),
            avg_power_10mw: rd_i16(&d, 32),
            btp_discharge_set_mah: rd_u16(&d, 34),
            btp_charge_set_mah: rd_u16(&d, 36),
            cycle_count: rd_u16(&d, 38),
            rsoc_pct: rd_u16(&d, 40),
            soh_pct: rd_u16(&d, 42),
            design_cap_mah: rd_u16(&d, 44),
        })
    }

    pub fn get_ext_status(&mut self) -> Result<ExtStatus> {
        let d = self.exchange(Command::GetExtStatus, &[])?;
        if d.len() < 127 {
            return Err(Error::Protocol(format!(
                "short GET_EXT_STATUS response: {} bytes",
                d.len()
            )));
        }
        Ok(ExtStatus {
            device_type: rd_u16(&d, 0),
            fw_version: rd_u16(&d, 2),
            fw_build: rd_u16(&d, 4),
            hw_version: rd_u16(&d, 6),
            chem_id: rd_u16(&d, 8),
            safety_alert: rd_u32(&d, 10),
            safety_status: rd_u32(&d, 14),
            pf_alert: rd_u32(&d, 18),
            pf_status: rd_u32(&d, 22),
            operation_status: rd_u32(&d, 26),
            charging_status: rd_u32(&d, 30),
            gauging_status: rd_u32(&d, 34),
            manufacturing_status: rd_u16(&d, 38),
            sec_state: d[40],
            cell1_mv: rd_u16(&d, 41),
            cell2_mv: rd_u16(&d, 43),
            bat_mv: rd_u16(&d, 45),
            pack_mv: rd_u16(&d, 47),
            cell1_ma: rd_i16(&d, 49),
            cell2_ma: rd_i16(&d, 51),
            power_10mw: rd_i16(&d, 53),
            avg_power_10mw: rd_i16(&d, 55),
            int_temp_01k: rd_u16(&d, 57),
            ts1_temp_01k: rd_u16(&d, 59),
            cell_temp_01k: rd_u16(&d, 61),
            fet_temp_01k: rd_u16(&d, 63),
            qmax_cell1_mah: rd_u16(&d, 65),
            qmax_cell2_mah: rd_u16(&d, 67),
            dod0_cell1: rd_u16(&d, 69),
            dod0_cell2: rd_u16(&d, 71),
            state_time_s: rd_u32(&d, 73),
            serial_number: rd_u16(&d, 77),
            manufacturer_name: rd_cstr(&d[79..103]),
            device_name: rd_cstr(&d[103..127]),
        })
    }

    pub fn unlock(&mut self, unseal_key: u32, full_access_key: Option<u32>) -> Result<u8> {
        let mut req = Vec::with_capacity(9);
        req.extend_from_slice(&unseal_key.to_le_bytes());
        req.extend_from_slice(&full_access_key.unwrap_or(0).to_le_bytes());
        req.push(if full_access_key.is_some() { 3 } else { 1 });
        let d = self.exchange(Command::Unlock, &req)?;
        Ok(*d.first().unwrap_or(&0))
    }

    pub fn seal(&mut self) -> Result<()> {
        self.exchange(Command::Seal, &[])?;
        Ok(())
    }

    pub fn reset(&mut self) -> Result<()> {
        self.exchange(Command::Reset, &[])?;
        Ok(())
    }

    pub fn read_df(&mut self, addr: u16, len: u16) -> Result<Vec<u8>> {
        if len == 0 {
            return Err(Error::InvalidArg("read_df len must be > 0".into()));
        }
        addr.checked_add(len - 1)
            .ok_or_else(|| Error::InvalidArg("read_df end address overflow".into()))?;
        let max_chunk = self.max_payload.saturating_sub(2).clamp(1, 256) as u16;
        let mut out = Vec::with_capacity(len as usize);
        let mut off = 0u16;
        while off < len {
            let chunk = (len - off).min(max_chunk);
            let cur_addr = addr
                .checked_add(off)
                .ok_or_else(|| Error::InvalidArg("read_df address overflow".into()))?;
            let mut req = Vec::with_capacity(4);
            req.extend_from_slice(&cur_addr.to_le_bytes());
            req.extend_from_slice(&chunk.to_le_bytes());
            let d = self.exchange(Command::ReadDf, &req)?;
            if d.len() != chunk as usize {
                return Err(Error::Protocol(format!(
                    "READ_DF returned {} bytes (expected {})",
                    d.len(),
                    chunk
                )));
            }
            out.extend_from_slice(&d);
            off += chunk;
        }
        Ok(out)
    }

    #[cfg(feature = "df-write")]
    pub fn write_df(&mut self, addr: u16, data: &[u8]) -> Result<()> {
        if data.is_empty() {
            return Err(Error::InvalidArg("write_df data must not be empty".into()));
        }
        let last_off = u16::try_from(data.len() - 1)
            .map_err(|_| Error::InvalidArg("write_df length exceeds u16".into()))?;
        addr.checked_add(last_off)
            .ok_or_else(|| Error::InvalidArg("write_df end address overflow".into()))?;
        let max_chunk = self.max_payload.saturating_sub(2).clamp(1, 256);
        let mut off = 0usize;
        while off < data.len() {
            let chunk = (data.len() - off).min(max_chunk);
            let off_u16 = u16::try_from(off)
                .map_err(|_| Error::InvalidArg("write_df offset overflow".into()))?;
            let cur_addr = addr
                .checked_add(off_u16)
                .ok_or_else(|| Error::InvalidArg("write_df address overflow".into()))?;
            let mut req = Vec::with_capacity(2 + chunk);
            req.extend_from_slice(&cur_addr.to_le_bytes());
            req.extend_from_slice(&data[off..off + chunk]);
            self.exchange(Command::WriteDf, &req)?;
            off += chunk;
        }
        Ok(())
    }

    #[cfg(feature = "df-write")]
    pub fn set_param(&mut self, param_name: &str, value: i32) -> Result<()> {
        let spec = self
            .profile
            .df_params
            .get(param_name)
            .ok_or_else(|| Error::InvalidArg(format!("unknown DF param '{}'", param_name)))?;
        let mut req = Vec::with_capacity(5);
        req.push(spec.id);
        req.extend_from_slice(&value.to_le_bytes());
        self.exchange(Command::SetParam, &req)?;
        Ok(())
    }

    pub fn bus_recover(&mut self, attempt_rom_exit: bool) -> Result<bool> {
        let prev_timeout = self
            .transport
            .timeout()
            .unwrap_or_else(|| Duration::from_millis(1500));
        if attempt_rom_exit {
            let wait_ms = self.profile.timing_ms.rom_exit_delay.saturating_add(1500);
            let _ = self
                .transport
                .set_timeout(Duration::from_millis(wait_ms as u64));
        }
        let res = self
            .exchange(Command::BusRecover, &[u8::from(attempt_rom_exit)])
            .map(|d| d.first().copied().unwrap_or(0) != 0);
        if attempt_rom_exit {
            let _ = self.transport.set_timeout(prev_timeout);
        }
        res
    }

    #[cfg(feature = "rom-ops")]
    pub fn dump_srec<F>(&mut self, mut on_progress: F) -> Result<SrecImage>
    where
        F: FnMut(usize, usize),
    {
        let regions = [RomRegionKind::Df, RomRegionKind::If, RomRegionKind::Ifib];
        let total: usize = regions.iter().try_fold(0usize, |acc, &r| {
            let sz = usize::try_from(self.profile.region_desc(r).size)
                .map_err(|_| Error::Profile("ROM region size exceeds usize".into()))?;
            acc.checked_add(sz)
                .ok_or_else(|| Error::Profile("ROM total size overflow".into()))
        })?;
        let row = self.profile.rom_row_size;
        if row == 0 || row > 253 || self.max_payload < 7 + row {
            return Err(Error::Protocol(format!(
                "negotiated max_payload {} too small for rom_row_size {}",
                self.max_payload, row
            )));
        }
        let max_dump = (((self.max_payload - 7).min(256) / row) * row) as u32;
        let mut done = 0usize;
        let mut img = SrecImage::new();
        img.header = Some(format!("dump.{}", self.profile.id));
        img.entry_point = Some(self.profile.if_region.start);

        let prev_timeout = self
            .transport
            .timeout()
            .unwrap_or_else(|| Duration::from_millis(1500));
        let dump_ms = self
            .profile
            .timing_ms
            .rom_enter_delay
            .saturating_mul(2)
            .saturating_add(2500);
        let _ = self
            .transport
            .set_timeout(Duration::from_millis(dump_ms as u64));

        let res = (|| -> Result<SrecImage> {
            for kind in regions {
                let rdesc = self.profile.region_desc(kind).clone();
                let mut off = 0u32;
                while off < rdesc.size {
                    let chunk = (rdesc.size - off).min(max_dump) as u16;
                    let mut req = Vec::with_capacity(7);
                    req.push(kind as u8);
                    req.extend_from_slice(&off.to_le_bytes());
                    req.extend_from_slice(&chunk.to_le_bytes());
                    let resp = self.exchange(Command::RomDump, &req)?;
                    if resp.len() != 5 + chunk as usize {
                        return Err(Error::Protocol(format!(
                            "ROM_DUMP returned {} data bytes (expected {})",
                            resp.len().saturating_sub(5),
                            chunk
                        )));
                    }
                    let expected_addr = rdesc.start.checked_add(off).ok_or_else(|| {
                        Error::Protocol("ROM_DUMP expected address overflow".into())
                    })?;
                    let addr = rd_u32(&resp, 1);
                    if resp[0] != kind as u8 || addr != expected_addr {
                        return Err(Error::Protocol(format!(
                            "ROM_DUMP header mismatch: region={} addr=0x{:06X}",
                            resp[0], addr
                        )));
                    }
                    for (i, &b) in resp[5..].iter().enumerate() {
                        let a = addr
                            .checked_add(i as u32)
                            .ok_or_else(|| Error::Protocol("ROM_DUMP address overflow".into()))?;
                        img.memory.insert(a, b);
                    }
                    off += chunk as u32;
                    done += chunk as usize;
                    on_progress(done, total);
                }
            }
            Ok(img)
        })();
        let _ = self.transport.set_timeout(prev_timeout);
        res
    }

    #[cfg(feature = "rom-ops")]
    pub fn flash_srec<F>(
        &mut self,
        image: &SrecImage,
        exit_to_fw: bool,
        mut on_progress: F,
    ) -> Result<()>
    where
        F: FnMut(usize, usize),
    {
        let row = self.profile.rom_row_size;
        if row == 0 || row > 256 || self.max_payload < 5 + row {
            return Err(Error::Protocol(format!(
                "negotiated max_payload {} too small for rom_row_size {}",
                self.max_payload, row
            )));
        }
        let max_chunk = (self.max_payload - 5).min(256);
        let chunks = self.profile.chunk_srec(image, max_chunk)?;
        if chunks.is_empty() {
            return Err(Error::InvalidArg(
                "SREC image contains no programmable data".into(),
            ));
        }
        self.profile.validate_flash_image(image, &chunks)?;
        let has_df = chunks.iter().any(|c| c.region == RomRegionKind::Df);
        let has_if = chunks
            .iter()
            .any(|c| c.region == RomRegionKind::If || c.region == RomRegionKind::Ifib);
        let erase_flags = u8::from(has_df) | (u8::from(has_if) << 1);

        let t = &self.profile.timing_ms;
        let long_ms = t
            .rom_enter_delay
            .saturating_add(t.rom_page_erase_delay.saturating_mul(3))
            .saturating_add(t.rom_df_mass_erase_delay)
            .saturating_add(t.rom_if_mass_erase_delay)
            .saturating_add(t.rom_exit_delay)
            .saturating_add(2500);
        let prev_timeout = self
            .transport
            .timeout()
            .unwrap_or_else(|| Duration::from_millis(1500));
        let _ = self
            .transport
            .set_timeout(Duration::from_millis(long_ms as u64));

        let res = (|| -> Result<()> {
            self.exchange(Command::RomFlashBegin, &[erase_flags])?;

            let total: usize = chunks.iter().map(|c| c.data.len()).sum();
            let mut done = 0usize;

            for chunk in &chunks {
                let mut req = Vec::with_capacity(5 + chunk.data.len());
                req.push(chunk.region as u8);
                req.extend_from_slice(&chunk.addr.to_le_bytes());
                req.extend_from_slice(&chunk.data);
                if let Err(e) = self.exchange(Command::RomFlashData, &req) {
                    let _ = self.exchange(Command::RomAbort, &[]);
                    return Err(e);
                }
                done += chunk.data.len();
                on_progress(done, total);
            }

            self.exchange(Command::RomFlashEnd, &[u8::from(exit_to_fw)])?;
            Ok(())
        })();

        let _ = self.transport.set_timeout(prev_timeout);
        res
    }

    pub fn read_voltage_mv(&mut self) -> Result<u16> {
        Ok(self.get_info()?.voltage_mv)
    }

    pub fn read_current_ma(&mut self) -> Result<i16> {
        Ok(self.get_info()?.current_ma)
    }

    pub fn read_rsoc_pct(&mut self) -> Result<u16> {
        Ok(self.get_info()?.rsoc_pct)
    }

    pub fn read_cycle_count(&mut self) -> Result<u16> {
        let addr = self
            .profile
            .df_params
            .get("cycle_count")
            .map(|p| p.addr)
            .ok_or_else(|| {
                Error::Profile(format!(
                    "profile '{}' does not define 'cycle_count' DF parameter",
                    self.profile.id
                ))
            })?;
        let b = self.read_df(addr, 2)?;
        if b.len() < 2 {
            return Err(Error::Protocol("short cycle_count response".into()));
        }
        Ok(u16::from_le_bytes([b[0], b[1]]))
    }

    #[cfg(feature = "df-write")]
    pub fn write_cycle_count(&mut self, cycles: u16) -> Result<()> {
        self.set_param("cycle_count", cycles as i32)
    }

    #[cfg(feature = "df-write")]
    pub fn write_qmax_cells_mah(&mut self, qmax1: i16, qmax2: i16) -> Result<()> {
        self.set_param("qmax_cell1", qmax1 as i32)?;
        self.set_param("qmax_cell2", qmax2 as i32)
    }

    #[cfg(feature = "df-write")]
    pub fn write_design_capacity_mah(&mut self, mah: i16) -> Result<()> {
        self.set_param("design_capacity_mah", mah as i32)
    }

    #[cfg(feature = "df-write")]
    pub fn write_charge_voltage_mv(&mut self, mv: i16) -> Result<()> {
        self.set_param("chg_voltage_std_mv", mv as i32)
    }
}
