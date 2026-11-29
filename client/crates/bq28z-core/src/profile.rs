use crate::error::{Error, Result};
#[cfg(feature = "srec")]
use crate::srec::SrecImage;
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;

const BUILTIN_PROFILES_JSON: &str = include_str!("../assets/chip_profiles.json");

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[repr(u8)]
pub enum RomRegionKind {
    Df = 0,
    If = 1,
    Ifib = 2,
}

#[derive(Debug, Clone)]
pub struct RegionDesc {
    pub start: u32,
    pub size: u32,
    pub rom_base_offset: u16,
}

#[derive(Debug, Clone)]
pub struct DfParamSpec {
    pub id: u8,
    pub addr: u16,
    pub size: u8,
    pub signed: bool,
}

#[derive(Debug, Clone)]
pub struct TimingProfile {
    pub rom_enter_delay: u32,
    pub rom_exit_delay: u32,
    pub rom_page_erase_delay: u32,
    pub rom_df_mass_erase_delay: u32,
    pub rom_if_mass_erase_delay: u32,
    pub rom_df_row_write_delay: u32,
    pub rom_if_row_write_delay: u32,
    pub rom_ifib_row_write_delay: u32,
}

#[derive(Debug, Clone)]
pub struct ChipProfile {
    pub id: String,
    pub name: String,
    pub device_type: u16,
    pub fw_version: u16,
    pub normal_addr7: u8,
    pub rom_addr7: u8,
    pub mac_cmd_reg: u8,
    pub enter_rom_cmd: u16,
    pub rom_row_size: usize,
    pub rom_unlock_key: u16,
    pub rom_valid_fw_magic: u16,
    pub timing_ms: TimingProfile,
    pub df: RegionDesc,
    pub if_region: RegionDesc,
    pub ifib: RegionDesc,
    pub df_params: BTreeMap<String, DfParamSpec>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct FlashChunk {
    pub region: RomRegionKind,
    pub addr: u32,
    pub data: Vec<u8>,
}

#[derive(Debug, Deserialize)]
struct RawRegistry {
    default_profile: String,
    profiles: Vec<RawProfile>,
}

#[derive(Debug, Deserialize)]
struct RawProfile {
    id: String,
    name: String,
    device_type: String,
    fw_version: String,
    bus: RawBus,
    mac: RawMac,
    timing_ms: RawTiming,
    rom: RawRom,
    df_params: BTreeMap<String, RawDfParam>,
}

#[derive(Debug, Deserialize)]
struct RawBus {
    normal_addr_7bit: String,
    rom_addr_7bit: String,
}

#[derive(Debug, Deserialize)]
struct RawMac {
    cmd_reg: String,
    enter_rom_cmd: String,
}

#[derive(Debug, Deserialize)]
struct RawTiming {
    rom_enter_delay: u32,
    rom_exit_delay: u32,
    rom_page_erase_delay: u32,
    rom_df_mass_erase_delay: u32,
    rom_if_mass_erase_delay: u32,
    rom_df_row_write_delay: u32,
    rom_if_row_write_delay: u32,
    rom_ifib_row_write_delay: u32,
}

#[derive(Debug, Deserialize)]
struct RawRom {
    row_size: usize,
    unlock_key: String,
    #[serde(default)]
    valid_fw_magic: Option<String>,
    regions: RawRegions,
}

#[derive(Debug, Deserialize)]
struct RawRegions {
    df: RawRegion,
    #[serde(rename = "if")]
    if_region: RawRegion,
    ifib: RawRegion,
}

#[derive(Debug, Deserialize)]
struct RawRegion {
    start: String,
    size: u32,
    rom_base_offset: String,
}

#[derive(Debug, Deserialize)]
struct RawDfParam {
    id: u8,
    addr: String,
    size: u8,
    signed: bool,
}

fn parse_hex_u32(s: &str) -> Result<u32> {
    let stripped = s
        .strip_prefix("0x")
        .or_else(|| s.strip_prefix("0X"))
        .unwrap_or(s);
    if stripped.is_empty() || !stripped.bytes().all(|b| b.is_ascii_hexdigit()) {
        return Err(Error::Profile(format!("invalid hex literal '{}'", s)));
    }
    u32::from_str_radix(stripped, 16)
        .map_err(|_| Error::Profile(format!("invalid hex literal '{}'", s)))
}

fn parse_hex_u16(s: &str) -> Result<u16> {
    let v = parse_hex_u32(s)?;
    u16::try_from(v).map_err(|_| Error::Profile(format!("hex literal '{}' exceeds u16", s)))
}

fn parse_hex_u8(s: &str) -> Result<u8> {
    let v = parse_hex_u32(s)?;
    u8::try_from(v).map_err(|_| Error::Profile(format!("hex literal '{}' exceeds u8", s)))
}

fn parse_region(raw: &RawRegion) -> Result<RegionDesc> {
    let start = parse_hex_u32(&raw.start)?;
    start.checked_add(raw.size).ok_or_else(|| {
        Error::Profile(format!(
            "region start {} + size {} overflows",
            raw.start, raw.size
        ))
    })?;
    Ok(RegionDesc {
        start,
        size: raw.size,
        rom_base_offset: parse_hex_u16(&raw.rom_base_offset)?,
    })
}

pub struct ProfileRegistry {
    pub default_id: String,
    profiles: BTreeMap<String, ChipProfile>,
}

impl ProfileRegistry {
    pub fn builtin() -> Result<Self> {
        Self::from_json_str(BUILTIN_PROFILES_JSON)
    }

    pub fn from_json_str(json: &str) -> Result<Self> {
        let raw: RawRegistry = serde_json::from_str(json)
            .map_err(|e| Error::Profile(format!("invalid profile JSON: {}", e)))?;
        let mut profiles = BTreeMap::new();
        for p in raw.profiles {
            if p.rom.row_size == 0 || p.rom.row_size > 253 {
                return Err(Error::Profile(format!(
                    "profile '{}' has invalid rom.row_size {} (must be 1..=253)",
                    p.id, p.rom.row_size
                )));
            }
            let delays = [
                p.timing_ms.rom_enter_delay,
                p.timing_ms.rom_exit_delay,
                p.timing_ms.rom_page_erase_delay,
                p.timing_ms.rom_df_mass_erase_delay,
                p.timing_ms.rom_if_mass_erase_delay,
                p.timing_ms.rom_df_row_write_delay,
                p.timing_ms.rom_if_row_write_delay,
                p.timing_ms.rom_ifib_row_write_delay,
            ];
            if delays.iter().any(|&d| d > 60_000) {
                return Err(Error::Profile(format!(
                    "profile '{}' has timing_ms delay exceeding 60000 ms",
                    p.id
                )));
            }
            let mut df_params = BTreeMap::new();
            for (k, v) in p.df_params {
                df_params.insert(
                    k,
                    DfParamSpec {
                        id: v.id,
                        addr: parse_hex_u16(&v.addr)?,
                        size: v.size,
                        signed: v.signed,
                    },
                );
            }
            let cp = ChipProfile {
                id: p.id.clone(),
                name: p.name,
                device_type: parse_hex_u16(&p.device_type)?,
                fw_version: parse_hex_u16(&p.fw_version)?,
                normal_addr7: parse_hex_u8(&p.bus.normal_addr_7bit)?,
                rom_addr7: parse_hex_u8(&p.bus.rom_addr_7bit)?,
                mac_cmd_reg: parse_hex_u8(&p.mac.cmd_reg)?,
                enter_rom_cmd: parse_hex_u16(&p.mac.enter_rom_cmd)?,
                rom_row_size: p.rom.row_size,
                rom_unlock_key: parse_hex_u16(&p.rom.unlock_key)?,
                rom_valid_fw_magic: match p.rom.valid_fw_magic.as_deref() {
                    Some(s) => parse_hex_u16(s)?,
                    None => 0x5AAF,
                },
                timing_ms: TimingProfile {
                    rom_enter_delay: p.timing_ms.rom_enter_delay,
                    rom_exit_delay: p.timing_ms.rom_exit_delay,
                    rom_page_erase_delay: p.timing_ms.rom_page_erase_delay,
                    rom_df_mass_erase_delay: p.timing_ms.rom_df_mass_erase_delay,
                    rom_if_mass_erase_delay: p.timing_ms.rom_if_mass_erase_delay,
                    rom_df_row_write_delay: p.timing_ms.rom_df_row_write_delay,
                    rom_if_row_write_delay: p.timing_ms.rom_if_row_write_delay,
                    rom_ifib_row_write_delay: p.timing_ms.rom_ifib_row_write_delay,
                },
                df: parse_region(&p.rom.regions.df)?,
                if_region: parse_region(&p.rom.regions.if_region)?,
                ifib: parse_region(&p.rom.regions.ifib)?,
                df_params,
            };
            if profiles.insert(p.id.clone(), cp).is_some() {
                return Err(Error::Profile(format!("duplicate profile id '{}'", p.id)));
            }
        }
        if !profiles.contains_key(&raw.default_profile) {
            return Err(Error::Profile(format!(
                "default_profile '{}' not found in profiles list",
                raw.default_profile
            )));
        }
        Ok(Self {
            default_id: raw.default_profile,
            profiles,
        })
    }

    pub fn default_profile(&self) -> Result<&ChipProfile> {
        self.get(&self.default_id)
    }

    pub fn get(&self, id: &str) -> Result<&ChipProfile> {
        self.profiles
            .get(id)
            .ok_or_else(|| Error::Profile(format!("unknown profile '{}'", id)))
    }

    pub fn list_ids(&self) -> Vec<&str> {
        self.profiles.keys().map(String::as_str).collect()
    }
}

impl ChipProfile {
    pub fn region_desc(&self, kind: RomRegionKind) -> &RegionDesc {
        match kind {
            RomRegionKind::Df => &self.df,
            RomRegionKind::If => &self.if_region,
            RomRegionKind::Ifib => &self.ifib,
        }
    }

    pub fn classify_addr(&self, addr: u32) -> Option<RomRegionKind> {
        for kind in [RomRegionKind::Df, RomRegionKind::If, RomRegionKind::Ifib] {
            let r = self.region_desc(kind);
            if let Some(end) = r.start.checked_add(r.size) {
                if (r.start..end).contains(&addr) {
                    return Some(kind);
                }
            }
        }
        None
    }

    #[cfg(feature = "srec")]
    pub fn validate_flash_image(&self, image: &SrecImage, chunks: &[FlashChunk]) -> Result<()> {
        let has_if = chunks.iter().any(|c| c.region == RomRegionKind::If);
        let has_ifib = chunks.iter().any(|c| c.region == RomRegionKind::Ifib);
        if has_if != has_ifib {
            return Err(Error::InvalidArg(
                "SREC image must include both IF and IFIB regions when flashing firmware".into(),
            ));
        }
        if has_ifib {
            let expected = self.rom_valid_fw_magic.to_le_bytes();
            let b0 = image.memory.get(&self.ifib.start).copied();
            let b1 = self
                .ifib
                .start
                .checked_add(1)
                .and_then(|a| image.memory.get(&a).copied());
            if b0 != Some(expected[0]) || b1 != Some(expected[1]) {
                return Err(Error::InvalidArg(format!(
                    "SREC IFIB missing valid firmware magic 0x{:04X} at 0x{:06X}",
                    self.rom_valid_fw_magic, self.ifib.start
                )));
            }
        }
        Ok(())
    }

    #[cfg(feature = "srec")]
    pub fn chunk_srec(&self, image: &SrecImage, max_chunk: usize) -> Result<Vec<FlashChunk>> {
        let row = self.rom_row_size.clamp(1, 256);
        if max_chunk < row {
            return Err(Error::InvalidArg(format!(
                "max_chunk {} is smaller than rom_row_size {}",
                max_chunk, row
            )));
        }
        let raw_step = max_chunk.min(256);
        let step = (raw_step / row).max(1) * row;
        let row_u32 = row as u32;

        let mut merged: Vec<(RomRegionKind, u32, u32)> = Vec::new();
        for reg in image.regions() {
            let mut cur_start = reg.start;
            while cur_start <= reg.end {
                let kind = self.classify_addr(cur_start).ok_or_else(|| {
                    Error::Profile(format!(
                        "address 0x{:06X} outside profile regions",
                        cur_start
                    ))
                })?;
                let rdesc = self.region_desc(kind);
                let region_end = rdesc
                    .start
                    .checked_add(rdesc.size)
                    .ok_or_else(|| Error::Profile("profile region end overflow".into()))?;
                let seg_end = reg.end.min(region_end - 1);
                let aligned_start = cur_start - ((cur_start - rdesc.start) % row_u32);
                let raw_end = seg_end
                    .checked_add(1)
                    .ok_or_else(|| Error::Profile("region end + 1 overflow".into()))?;
                let rem = (raw_end - rdesc.start) % row_u32;
                let aligned_end_excl = if rem == 0 {
                    raw_end
                } else {
                    raw_end.saturating_add(row_u32 - rem).min(region_end)
                };

                if let Some(last) = merged.last_mut() {
                    if last.0 == kind && aligned_start <= last.2 {
                        last.2 = last.2.max(aligned_end_excl);
                    } else {
                        merged.push((kind, aligned_start, aligned_end_excl));
                    }
                } else {
                    merged.push((kind, aligned_start, aligned_end_excl));
                }

                if seg_end == reg.end {
                    break;
                }
                cur_start = region_end;
            }
        }

        let mut chunks = Vec::new();
        for (kind, aligned_start, aligned_end_excl) in merged {
            let mut cur = aligned_start;
            while cur < aligned_end_excl {
                let len = ((aligned_end_excl - cur) as usize).min(step);
                let data = image.extract_range(cur, len, 0xFF);
                chunks.push(FlashChunk {
                    region: kind,
                    addr: cur,
                    data,
                });
                cur += len as u32;
            }
        }
        Ok(chunks)
    }
}
