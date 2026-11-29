use crate::error::{Error, Result};
use serde::Serialize;
use std::collections::BTreeMap;
use std::fmt::Write as _;

/* S-record count byte is u8 (max 255): 2 (Sx) + 2 (count) + 255 * 2 = 514 ASCII chars */
const MAX_SREC_LINE_LEN: usize = 514;

#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct MemoryRegion {
    pub start: u32,
    pub end: u32,
    pub len: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SrecImage {
    pub header: Option<String>,
    pub entry_point: Option<u32>,
    pub memory: BTreeMap<u32, u8>,
}

fn parse_hex_bytes(s: &str, line_no: usize) -> Result<Vec<u8>> {
    if !s.is_ascii() {
        return Err(Error::SrecParse {
            line: line_no,
            msg: "non-ASCII characters in hex record".into(),
        });
    }
    if !s.len().is_multiple_of(2) {
        return Err(Error::SrecParse {
            line: line_no,
            msg: "odd number of hex digits".into(),
        });
    }
    let mut out = Vec::with_capacity(s.len() / 2);
    for i in (0..s.len()).step_by(2) {
        let pair = &s[i..i + 2];
        if !pair.bytes().all(|b| b.is_ascii_hexdigit()) {
            return Err(Error::SrecParse {
                line: line_no,
                msg: format!("invalid hex byte '{}'", pair),
            });
        }
        let byte = u8::from_str_radix(pair, 16).map_err(|_| Error::SrecParse {
            line: line_no,
            msg: format!("invalid hex byte '{}'", pair),
        })?;
        out.push(byte);
    }
    Ok(out)
}

fn srec_checksum(count: u8, payload_without_csum: &[u8]) -> u8 {
    let mut sum = count as u32;
    for &b in payload_without_csum {
        sum = sum.wrapping_add(b as u32);
    }
    (!sum) as u8
}

impl SrecImage {
    pub fn new() -> Self {
        Self {
            header: None,
            entry_point: None,
            memory: BTreeMap::new(),
        }
    }

    pub fn parse(text: &str) -> Result<Self> {
        let mut img = Self::new();
        let mut data_records: u32 = 0;
        for (idx, raw_line) in text.lines().enumerate() {
            let line_no = idx + 1;
            let line = raw_line.trim();
            if line.is_empty() {
                continue;
            }
            if !line.is_ascii() || !line.starts_with('S') || line.len() < 4 {
                return Err(Error::SrecParse {
                    line: line_no,
                    msg: "record must be ASCII and start with 'S'".into(),
                });
            }
            if line.len() > MAX_SREC_LINE_LEN {
                return Err(Error::SrecParse {
                    line: line_no,
                    msg: format!(
                        "record length {} exceeds max {}",
                        line.len(),
                        MAX_SREC_LINE_LEN
                    ),
                });
            }
            let rtype = &line[0..2];
            let bytes = parse_hex_bytes(&line[2..], line_no)?;
            if bytes.len() < 2 {
                return Err(Error::SrecParse {
                    line: line_no,
                    msg: "truncated record".into(),
                });
            }
            let count = bytes[0] as usize;
            if bytes.len() != count + 1 {
                return Err(Error::SrecParse {
                    line: line_no,
                    msg: format!(
                        "byte count {} mismatches payload {}",
                        count,
                        bytes.len() - 1
                    ),
                });
            }
            let expected_csum = srec_checksum(bytes[0], &bytes[1..bytes.len() - 1]);
            let actual_csum = bytes[bytes.len() - 1];
            if expected_csum != actual_csum {
                return Err(Error::SrecParse {
                    line: line_no,
                    msg: format!(
                        "checksum mismatch: expected 0x{:02X}, got 0x{:02X}",
                        expected_csum, actual_csum
                    ),
                });
            }
            let body = &bytes[1..bytes.len() - 1];
            match rtype {
                "S0" => {
                    if body.len() < 2 {
                        return Err(Error::SrecParse {
                            line: line_no,
                            msg: "short S0".into(),
                        });
                    }
                    let s = String::from_utf8_lossy(&body[2..]).to_string();
                    img.header = Some(s);
                }
                "S1" => {
                    if body.len() < 2 {
                        return Err(Error::SrecParse {
                            line: line_no,
                            msg: "short S1".into(),
                        });
                    }
                    let addr = u16::from_be_bytes([body[0], body[1]]) as u32;
                    data_records = data_records.saturating_add(1);
                    for (i, &b) in body[2..].iter().enumerate() {
                        let a = addr
                            .checked_add(i as u32)
                            .filter(|&x| x <= u16::MAX as u32)
                            .ok_or_else(|| Error::SrecParse {
                                line: line_no,
                                msg: "S1 address overflow".into(),
                            })?;
                        if img.memory.insert(a, b).is_some() {
                            return Err(Error::SrecParse {
                                line: line_no,
                                msg: format!("overlapping SREC address 0x{:06X}", a),
                            });
                        }
                    }
                }
                "S2" => {
                    if body.len() < 3 {
                        return Err(Error::SrecParse {
                            line: line_no,
                            msg: "short S2".into(),
                        });
                    }
                    let addr =
                        ((body[0] as u32) << 16) | ((body[1] as u32) << 8) | (body[2] as u32);
                    data_records = data_records.saturating_add(1);
                    for (i, &b) in body[3..].iter().enumerate() {
                        let a = addr
                            .checked_add(i as u32)
                            .filter(|&x| x <= 0x00FF_FFFF)
                            .ok_or_else(|| Error::SrecParse {
                                line: line_no,
                                msg: "S2 address overflow".into(),
                            })?;
                        if img.memory.insert(a, b).is_some() {
                            return Err(Error::SrecParse {
                                line: line_no,
                                msg: format!("overlapping SREC address 0x{:06X}", a),
                            });
                        }
                    }
                }
                "S3" => {
                    if body.len() < 4 {
                        return Err(Error::SrecParse {
                            line: line_no,
                            msg: "short S3".into(),
                        });
                    }
                    let addr = u32::from_be_bytes([body[0], body[1], body[2], body[3]]);
                    data_records = data_records.saturating_add(1);
                    for (i, &b) in body[4..].iter().enumerate() {
                        let a = addr.checked_add(i as u32).ok_or_else(|| Error::SrecParse {
                            line: line_no,
                            msg: "S3 address overflow".into(),
                        })?;
                        if img.memory.insert(a, b).is_some() {
                            return Err(Error::SrecParse {
                                line: line_no,
                                msg: format!("overlapping SREC address 0x{:06X}", a),
                            });
                        }
                    }
                }
                "S5" => {
                    if body.len() != 2 {
                        return Err(Error::SrecParse {
                            line: line_no,
                            msg: "invalid S5 length".into(),
                        });
                    }
                    let expected = u16::from_be_bytes([body[0], body[1]]) as u32;
                    if expected != data_records {
                        return Err(Error::SrecParse {
                            line: line_no,
                            msg: format!(
                                "S5 record count {} mismatches parsed {}",
                                expected, data_records
                            ),
                        });
                    }
                }
                "S6" => {
                    if body.len() != 3 {
                        return Err(Error::SrecParse {
                            line: line_no,
                            msg: "invalid S6 length".into(),
                        });
                    }
                    let expected =
                        ((body[0] as u32) << 16) | ((body[1] as u32) << 8) | (body[2] as u32);
                    if expected != data_records {
                        return Err(Error::SrecParse {
                            line: line_no,
                            msg: format!(
                                "S6 record count {} mismatches parsed {}",
                                expected, data_records
                            ),
                        });
                    }
                }
                "S7" => {
                    if body.len() != 4 {
                        return Err(Error::SrecParse {
                            line: line_no,
                            msg: "invalid S7 length".into(),
                        });
                    }
                    img.entry_point =
                        Some(u32::from_be_bytes([body[0], body[1], body[2], body[3]]));
                }
                "S8" => {
                    if body.len() != 3 {
                        return Err(Error::SrecParse {
                            line: line_no,
                            msg: "invalid S8 length".into(),
                        });
                    }
                    img.entry_point =
                        Some(((body[0] as u32) << 16) | ((body[1] as u32) << 8) | (body[2] as u32));
                }
                "S9" => {
                    if body.len() != 2 {
                        return Err(Error::SrecParse {
                            line: line_no,
                            msg: "invalid S9 length".into(),
                        });
                    }
                    img.entry_point = Some(u16::from_be_bytes([body[0], body[1]]) as u32);
                }
                other => {
                    return Err(Error::SrecParse {
                        line: line_no,
                        msg: format!("unsupported record type '{}'", other),
                    });
                }
            }
        }
        Ok(img)
    }

    pub fn regions(&self) -> Vec<MemoryRegion> {
        let mut out = Vec::new();
        let mut iter = self.memory.keys().copied();
        let Some(mut start) = iter.next() else {
            return out;
        };
        let mut prev = start;
        for addr in iter {
            if prev.checked_add(1) != Some(addr) {
                out.push(MemoryRegion {
                    start,
                    end: prev,
                    len: ((prev as u64) - (start as u64) + 1) as usize,
                });
                start = addr;
            }
            prev = addr;
        }
        out.push(MemoryRegion {
            start,
            end: prev,
            len: ((prev as u64) - (start as u64) + 1) as usize,
        });
        out
    }

    pub fn extract_range(&self, start: u32, len: usize, fill: u8) -> Vec<u8> {
        let mut out = vec![fill; len];
        for (i, slot) in out.iter_mut().enumerate() {
            if let Ok(off) = u32::try_from(i) {
                if let Some(addr) = start.checked_add(off) {
                    if let Some(&b) = self.memory.get(&addr) {
                        *slot = b;
                    }
                }
            }
        }
        out
    }

    pub fn encode(&self, bytes_per_record: usize) -> String {
        let chunk_sz = bytes_per_record.clamp(1, 32);
        let mut out = String::new();
        let hdr = self.header.as_deref().unwrap_or("stm32g0-bq28z-hub");
        let hdr_bytes = hdr.as_bytes();
        let hdr_len = hdr_bytes.len().min(252);
        let mut s0_body = Vec::with_capacity(2 + hdr_len);
        s0_body.extend_from_slice(&[0x00, 0x00]);
        s0_body.extend_from_slice(&hdr_bytes[..hdr_len]);
        write_record(&mut out, "S0", &s0_body);

        let max_addr = self.memory.keys().next_back().copied().unwrap_or(0);
        let entry = self.entry_point.unwrap_or(0x0010_0000);
        let use_s3 = max_addr > 0x00FF_FFFF || entry > 0x00FF_FFFF;

        for region in self.regions() {
            let mut addr: u64 = region.start as u64;
            let end_u64: u64 = region.end as u64;
            while addr <= end_u64 {
                let remain = (end_u64 - addr + 1) as usize;
                let n = remain.min(chunk_sz);
                let addr_u32 = addr as u32;
                let mut body = Vec::with_capacity(4 + n);
                if use_s3 {
                    body.extend_from_slice(&addr_u32.to_be_bytes());
                } else {
                    body.push(((addr_u32 >> 16) & 0xFF) as u8);
                    body.push(((addr_u32 >> 8) & 0xFF) as u8);
                    body.push((addr_u32 & 0xFF) as u8);
                }
                for i in 0..n {
                    if let Some(a) = addr_u32.checked_add(i as u32) {
                        if let Some(&byte) = self.memory.get(&a) {
                            body.push(byte);
                        }
                    }
                }
                write_record(&mut out, if use_s3 { "S3" } else { "S2" }, &body);
                addr += n as u64;
            }
        }

        if use_s3 {
            write_record(&mut out, "S7", &entry.to_be_bytes());
        } else {
            write_record(
                &mut out,
                "S8",
                &[
                    ((entry >> 16) & 0xFF) as u8,
                    ((entry >> 8) & 0xFF) as u8,
                    (entry & 0xFF) as u8,
                ],
            );
        }
        out
    }
}

impl Default for SrecImage {
    fn default() -> Self {
        Self::new()
    }
}

fn write_record(out: &mut String, rtype: &str, body: &[u8]) {
    let count = (body.len() + 1) as u8;
    let csum = srec_checksum(count, body);
    let _ = write!(out, "{}{:02X}", rtype, count);
    for &b in body {
        let _ = write!(out, "{:02X}", b);
    }
    let _ = writeln!(out, "{:02X}", csum);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn roundtrip_srec_parse_encode() {
        let mut img = SrecImage::new();
        img.header = Some("synthetic-test".into());
        img.entry_point = Some(0x100000);
        for i in 0..64u32 {
            img.memory.insert(0x004000 + i, (i as u8).wrapping_mul(3));
            img.memory.insert(0x100000 + i, (i as u8) ^ 0xA5);
        }
        let encoded = img.encode(16);
        let decoded = SrecImage::parse(&encoded).unwrap();
        assert_eq!(img.memory, decoded.memory);
        assert_eq!(img.entry_point, decoded.entry_point);
        assert_eq!(decoded.regions().len(), 2);
    }
}
