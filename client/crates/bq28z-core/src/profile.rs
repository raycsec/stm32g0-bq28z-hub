use crate::error::{Error, Result};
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
    u32::from_str_radix(stripped, 16)
        .map_err(|_| Error::Profile(format!("invalid hex literal '{}'", s)))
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
            let mut df_params = BTreeMap::new();
            for (k, v) in p.df_params {
                df_params.insert(
                    k,
                    DfParamSpec {
                        id: v.id,
                        addr: parse_hex_u32(&v.addr)? as u16,
                        size: v.size,
                        signed: v.signed,
                    },
                );
            }
            let cp = ChipProfile {
                id: p.id.clone(),
                name: p.name,
                device_type: parse_hex_u32(&p.device_type)? as u16,
                fw_version: parse_hex_u32(&p.fw_version)? as u16,
                normal_addr7: parse_hex_u32(&p.bus.normal_addr_7bit)? as u8,
                rom_addr7: parse_hex_u32(&p.bus.rom_addr_7bit)? as u8,
                mac_cmd_reg: parse_hex_u32(&p.mac.cmd_reg)? as u8,
                enter_rom_cmd: parse_hex_u32(&p.mac.enter_rom_cmd)? as u16,
                rom_row_size: p.rom.row_size,
                rom_unlock_key: parse_hex_u32(&p.rom.unlock_key)? as u16,
                timing_ms: TimingProfile {
                    rom_enter_delay: p.timing_ms.rom_enter_delay,
                    rom_exit_delay: p.timing_ms.rom_exit_delay,
                    rom_df_mass_erase_delay: p.timing_ms.rom_df_mass_erase_delay,
                    rom_if_mass_erase_delay: p.timing_ms.rom_if_mass_erase_delay,
                    rom_df_row_write_delay: p.timing_ms.rom_df_row_write_delay,
                    rom_if_row_write_delay: p.timing_ms.rom_if_row_write_delay,
                    rom_ifib_row_write_delay: p.timing_ms.rom_ifib_row_write_delay,
                },
                df: RegionDesc {
                    start: parse_hex_u32(&p.rom.regions.df.start)?,
                    size: p.rom.regions.df.size,
                    rom_base_offset: parse_hex_u32(&p.rom.regions.df.rom_base_offset)? as u16,
                },
                if_region: RegionDesc {
                    start: parse_hex_u32(&p.rom.regions.if_region.start)?,
                    size: p.rom.regions.if_region.size,
                    rom_base_offset: parse_hex_u32(&p.rom.regions.if_region.rom_base_offset)?
                        as u16,
                },
                ifib: RegionDesc {
                    start: parse_hex_u32(&p.rom.regions.ifib.start)?,
                    size: p.rom.regions.ifib.size,
                    rom_base_offset: parse_hex_u32(&p.rom.regions.ifib.rom_base_offset)? as u16,
                },
                df_params,
            };
            profiles.insert(p.id, cp);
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
        self.profiles.keys().map(|s| s.as_str()).collect()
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
            if addr >= r.start && addr < r.start + r.size {
                return Some(kind);
            }
        }
        None
    }

    pub fn chunk_srec(&self, image: &SrecImage, max_chunk: usize) -> Result<Vec<FlashChunk>> {
        let step = max_chunk.clamp(self.rom_row_size, 256);
        let mut chunks = Vec::new();
        for reg in image.regions() {
            let kind = self.classify_addr(reg.start).ok_or_else(|| {
                Error::Profile(format!(
                    "address 0x{:06X} outside profile regions",
                    reg.start
                ))
            })?;
            let rdesc = self.region_desc(kind);
            if reg.end >= rdesc.start + rdesc.size {
                return Err(Error::Profile(format!(
                    "region 0x{:06X}..0x{:06X} exceeds {:?} bounds",
                    reg.start, reg.end, kind
                )));
            }
            let aligned_start = reg.start - ((reg.start - rdesc.start) % self.rom_row_size as u32);
            let aligned_end_excl = {
                let raw_end = reg.end + 1;
                let rem = (raw_end - rdesc.start) % self.rom_row_size as u32;
                if rem == 0 {
                    raw_end
                } else {
                    (raw_end + self.rom_row_size as u32 - rem).min(rdesc.start + rdesc.size)
                }
            };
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
