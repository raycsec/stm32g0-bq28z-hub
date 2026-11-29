use crate::error::{Error, Result};
use crate::transport::Transport;

pub const PROTO_SOF0: u8 = 0xAA;
pub const PROTO_SOF1: u8 = 0x55;
pub const PROTO_VER: u8 = 0x01;
pub const PROTO_MAX_PAYLOAD: usize = 320;
pub const PROTO_RESP_MASK: u8 = 0x80;
const MAX_SYNC_DISCARD: usize = 4096;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u8)]
pub enum Command {
    Ping = 0x01,
    GetInfo = 0x02,
    GetExtStatus = 0x03,
    Unlock = 0x04,
    Seal = 0x05,
    Reset = 0x06,
    ReadDf = 0x07,
    WriteDf = 0x08,
    SetParam = 0x09,
    RomDump = 0x0A,
    RomFlashBegin = 0x0B,
    RomFlashData = 0x0C,
    RomFlashEnd = 0x0D,
    RomAbort = 0x0E,
    BusRecover = 0x0F,
    Handshake = 0x10,
    Disconnect = 0x11,
    SelectSlot = 0x12,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Frame {
    pub cmd: u8,
    pub seq: u8,
    pub payload: Vec<u8>,
}

pub fn crc16_ccitt(data: &[u8]) -> u16 {
    let mut crc: u16 = 0xFFFF;
    for &b in data {
        crc ^= (b as u16) << 8;
        for _ in 0..8 {
            if (crc & 0x8000) != 0 {
                crc = (crc << 1) ^ 0x1021;
            } else {
                crc <<= 1;
            }
        }
    }
    crc
}

pub fn encode_frame(cmd: u8, seq: u8, payload: &[u8]) -> Result<Vec<u8>> {
    if payload.len() > PROTO_MAX_PAYLOAD {
        return Err(Error::Protocol(format!(
            "payload length {} exceeds max {}",
            payload.len(),
            PROTO_MAX_PAYLOAD
        )));
    }
    let mut out = Vec::with_capacity(7 + payload.len() + 2);
    out.push(PROTO_SOF0);
    out.push(PROTO_SOF1);
    out.push(PROTO_VER);
    out.push(cmd);
    out.push(seq);
    out.extend_from_slice(&(payload.len() as u16).to_le_bytes());
    out.extend_from_slice(payload);
    let crc = crc16_ccitt(&out[2..]);
    out.extend_from_slice(&crc.to_le_bytes());
    Ok(out)
}

pub fn read_frame<T: Transport>(transport: &mut T) -> Result<Frame> {
    let mut b = [0u8; 1];
    let mut discarded = 0usize;
    'sync: loop {
        transport.read_exact(&mut b)?;
        while b[0] == PROTO_SOF0 {
            transport.read_exact(&mut b)?;
            if b[0] == PROTO_SOF1 {
                break 'sync;
            }
            discarded += 1;
            if discarded > MAX_SYNC_DISCARD {
                return Err(Error::Protocol("SOF sync discard limit exceeded".into()));
            }
        }
        discarded += 1;
        if discarded > MAX_SYNC_DISCARD {
            return Err(Error::Protocol("SOF sync discard limit exceeded".into()));
        }
    }
    let mut hdr = [0u8; 5];
    transport.read_exact(&mut hdr)?;
    if hdr[0] != PROTO_VER {
        return Err(Error::Protocol(format!(
            "unsupported protocol version {}",
            hdr[0]
        )));
    }
    let cmd = hdr[1];
    let seq = hdr[2];
    let len = u16::from_le_bytes([hdr[3], hdr[4]]) as usize;
    if len > PROTO_MAX_PAYLOAD {
        return Err(Error::Protocol(format!(
            "frame payload {} exceeds max",
            len
        )));
    }
    let mut body_and_crc = vec![0u8; len + 2];
    transport.read_exact(&mut body_and_crc)?;

    let mut crc_input = Vec::with_capacity(5 + len);
    crc_input.extend_from_slice(&hdr);
    crc_input.extend_from_slice(&body_and_crc[..len]);
    let calc = crc16_ccitt(&crc_input);
    let got = u16::from_le_bytes([body_and_crc[len], body_and_crc[len + 1]]);
    if calc != got {
        return Err(Error::CrcMismatch {
            expected: calc,
            actual: got,
        });
    }
    body_and_crc.truncate(len);
    Ok(Frame {
        cmd,
        seq,
        payload: body_and_crc,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::transport::MockTransport;

    #[test]
    fn frame_roundtrip_and_crc() {
        let raw = encode_frame(Command::Ping as u8, 7, &[1, 2, 3, 4]).unwrap();
        let mut mock = MockTransport::new();
        mock.push_rx(&[0x00, 0x55, 0xFF, 0xAA, 0xAA]);
        mock.push_rx(&raw);
        let parsed = read_frame(&mut mock).unwrap();
        assert_eq!(parsed.cmd, Command::Ping as u8);
        assert_eq!(parsed.seq, 7);
        assert_eq!(parsed.payload, vec![1, 2, 3, 4]);
    }
}
