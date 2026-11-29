#!/usr/bin/env python3
"""End-to-end binary wire protocol verification against compiled C bq28z_host_sim."""
import argparse
import struct
import subprocess
import sys

SOF = b"\xAA\x55"
VER = 0x01
RESP_MASK = 0x80

CMD_PING = 0x01
CMD_GET_INFO = 0x02
CMD_GET_EXT_STATUS = 0x03
CMD_UNLOCK = 0x04
CMD_SEAL = 0x05
CMD_RESET = 0x06
CMD_READ_DF = 0x07
CMD_WRITE_DF = 0x08
CMD_SET_PARAM = 0x09
CMD_ROM_DUMP = 0x0A
CMD_ROM_FLASH_BEGIN = 0x0B
CMD_ROM_FLASH_DATA = 0x0C
CMD_ROM_FLASH_END = 0x0D
CMD_ROM_ABORT = 0x0E
CMD_BUS_RECOVER = 0x0F
CMD_HANDSHAKE = 0x10
CMD_DISCONNECT = 0x11


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
    return crc


def encode_frame(cmd: int, seq: int, payload: bytes = b"") -> bytes:
    hdr = struct.pack("<BBBH", VER, cmd, seq, len(payload))
    crc = crc16_ccitt(hdr + payload)
    return SOF + hdr + payload + struct.pack("<H", crc)


def read_exact(stream, n: int) -> bytes:
    buf = bytearray()
    while len(buf) < n:
        chunk = stream.read(n - len(buf))
        if not chunk:
            raise EOFError("unexpected EOF from host_sim")
        buf.extend(chunk)
    return bytes(buf)


def exchange(proc, cmd: int, seq: int, payload: bytes = b"", prefix_noise: bytes = b"") -> bytes:
    proc.stdin.write(prefix_noise + encode_frame(cmd, seq, payload))
    proc.stdin.flush()
    synced = False
    discarded = 0
    while not synced:
        b = read_exact(proc.stdout, 1)
        while b == b"\xAA":
            b = read_exact(proc.stdout, 1)
            if b == b"\x55":
                synced = True
                break
            discarded += 1
            assert discarded <= 4096, "SOF sync discard limit exceeded"
        if not synced:
            discarded += 1
            assert discarded <= 4096, "SOF sync discard limit exceeded" 
    hdr = read_exact(proc.stdout, 5)
    ver, rcmd, rseq, rlen = struct.unpack("<BBBH", hdr)
    assert ver == VER
    assert rcmd == (cmd | RESP_MASK), f"cmd mismatch 0x{rcmd:02X}"
    assert rseq == seq, f"seq mismatch {rseq} != {seq}"
    body_crc = read_exact(proc.stdout, rlen + 2)
    body, got_crc = body_crc[:rlen], struct.unpack("<H", body_crc[rlen:])[0]
    calc_crc = crc16_ccitt(hdr + body)
    assert got_crc == calc_crc, f"CRC mismatch 0x{got_crc:04X} != 0x{calc_crc:04X}"
    status = struct.unpack("<h", body[:2])[0]
    assert status == 0, f"device returned error {status} for cmd 0x{cmd:02X}"
    return body[2:]


def parse_srec(text: str) -> dict:
    mem = {}
    for line in text.splitlines():
        line = line.strip()
        if not line:
            continue
        rtype = line[:2]
        raw = bytes.fromhex(line[2:])
        cnt = raw[0]
        assert len(raw) == cnt + 1
        csum = (~sum(raw[:-1]) & 0xFF)
        assert csum == raw[-1], f"SREC checksum error: {line}"
        body = raw[1:-1]
        if rtype == "S1":
            addr = (body[0] << 8) | body[1]
            for i, b in enumerate(body[2:]):
                mem[addr + i] = b
        elif rtype == "S2":
            addr = (body[0] << 16) | (body[1] << 8) | body[2]
            for i, b in enumerate(body[3:]):
                mem[addr + i] = b
        elif rtype == "S3":
            addr = (body[0] << 24) | (body[1] << 16) | (body[2] << 8) | body[3]
            for i, b in enumerate(body[4:]):
                mem[addr + i] = b
    return mem


def build_synthetic_mem() -> dict:
    mem = {}
    for i in range(256):
        mem[0x004000 + i] = ((i * 7) ^ 0x33) & 0xFF
    for i in range(512):
        mem[0x100000 + i] = ((i * 13) ^ 0xA5) & 0xFF
    mem[0x140000] = 0xAF
    mem[0x140001] = 0x5A
    for i in range(2, 64):
        mem[0x140000 + i] = (i + 0x20) & 0xFF
    return mem


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sim", required=True, help="Path to compiled bq28z_host_sim")
    ap.add_argument("--srec", default=None, help="Optional .srec file to flash & verify")
    args = ap.parse_args()

    if args.srec:
        with open(args.srec, "r", encoding="utf-8") as f:
            srec_mem = parse_srec(f.read())
        label = f"real SREC ({len(srec_mem)} bytes)"
    else:
        srec_mem = build_synthetic_mem()
        label = f"synthetic SREC ({len(srec_mem)} bytes)"

    proc = subprocess.Popen(
        [args.sim],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
    )
    seq = 0
    try:
        seq += 1
        d = exchange(proc, CMD_PING, seq, prefix_noise=b"\x00\x55\xFF\xAA\xAA")
        pver, dev_type, fw_ver = struct.unpack("<BHH", d)
        assert (pver, dev_type, fw_ver) == (1, 0x2610, 0x0017)
        print(f"[PASS] E2E PING (with 0xAA 0xAA noise resync): dev=0x{dev_type:04X} fw=0x{fw_ver:04X}")

        seq += 1
        hs = exchange(proc, CMD_HANDSHAKE, seq, struct.pack("<IH", 0xFF, 320))
        compiled_caps, active_caps, max_pay, arena_claimed = struct.unpack("<IIHH", hs)
        assert compiled_caps != 0 and active_caps == compiled_caps and max_pay == 320 and arena_claimed > 0
        print(f"[PASS] E2E HANDSHAKE: caps=0x{active_caps:02X} max_payload={max_pay} arena={arena_claimed}")

        seq += 1
        d = exchange(proc, CMD_GET_INFO, seq)
        assert len(d) == 46
        fields = struct.unpack("<hHHHHhHHHHHHhHhHhHHHHHH", d)
        assert fields[3] == 7840 and fields[5] == -120 and fields[8] == 2000 and fields[9] == 8400
        assert fields[20] == 78 and fields[22] == 4400
        print(f"[PASS] E2E SEALED GET_INFO: V={fields[3]}mV I={fields[5]}mA ChgV={fields[9]}mV RSOC={fields[20]}%")

        seq += 1
        d = exchange(proc, CMD_GET_EXT_STATUS, seq)
        assert len(d) == 127
        dev_name = d[103:127].split(b"\x00", 1)[0].decode("ascii")
        mfg_name = d[79:103].split(b"\x00", 1)[0].decode("ascii")
        assert d[40] == 3 and dev_name == "bq28z610" and mfg_name == "Texas Instruments"
        print(f"[PASS] E2E SEALED GET_EXT_STATUS: SEC={d[40]} dev='{dev_name}' mfg='{mfg_name}'")

        seq += 1
        d = exchange(proc, CMD_UNLOCK, seq, struct.pack("<IIB", 0x12345678, 0x9ABCDEF0, 3))
        assert d[0] == 1
        print("[PASS] E2E UNLOCK (two-stage): SEC=1 (FULL_ACCESS)")

        seq += 1
        exchange(proc, CMD_SET_PARAM, seq, struct.pack("<Bi", 0, 99))
        seq += 1
        cc = struct.unpack("<H", exchange(proc, CMD_READ_DF, seq, struct.pack("<HH", 0x4240, 2)))[0]
        assert cc == 99
        seq += 1
        exchange(proc, CMD_WRITE_DF, seq, struct.pack("<HH", 0x4206, 4750))
        seq += 1
        q1 = struct.unpack("<H", exchange(proc, CMD_READ_DF, seq, struct.pack("<HH", 0x4206, 2)))[0]
        assert q1 == 4750
        print("[PASS] E2E DF READ/WRITE/SET_PARAM: CycleCount=99 QmaxCell1=4750")

        # Flash SREC regions (DF=0, IF=1, IFIB=2)
        seq += 1
        exchange(proc, CMD_ROM_FLASH_BEGIN, seq, b"\x03")

        region_defs = [
            (0, 0x004000, 8192),
            (1, 0x100000, 57344),
            (2, 0x140000, 512),
        ]
        total_sent = 0
        for rid, base, size in region_defs:
            addrs = [a for a in srec_mem if base <= a < base + size]
            if not addrs:
                continue
            lo = min(addrs) - ((min(addrs) - base) % 32)
            hi = max(addrs) + 1
            if (hi - base) % 32:
                hi += 32 - ((hi - base) % 32)
            cur = lo
            while cur < hi:
                chunk_len = min(256, hi - cur)
                blk = bytes(srec_mem.get(cur + i, 0xFF) for i in range(chunk_len))
                seq = (seq + 1) & 0xFF
                exchange(proc, CMD_ROM_FLASH_DATA, seq, struct.pack("<BI", rid, cur) + blk)
                cur += chunk_len
                total_sent += chunk_len

        seq = (seq + 1) & 0xFF
        exchange(proc, CMD_ROM_FLASH_END, seq, b"\x01")
        print(f"[PASS] E2E ROM_FLASH ({label}): streamed {total_sent} aligned bytes & exited to FW")

        # Verify normal mode resumed after 0x5AAF commit
        seq = (seq + 1) & 0xFF
        d = exchange(proc, CMD_GET_INFO, seq)
        assert len(d) == 46

        # Dump back and verify every single byte of input SREC
        dumped = {}
        for rid, base, size in region_defs:
            addrs = [a for a in srec_mem if base <= a < base + size]
            if not addrs:
                continue
            hi = max(addrs) + 1
            if (hi - base) % 32:
                hi += 32 - ((hi - base) % 32)
            off = 0
            while off < (hi - base):
                chunk_len = min(256, (hi - base) - off)
                seq = (seq + 1) & 0xFF
                resp = exchange(proc, CMD_ROM_DUMP, seq, struct.pack("<BIH", rid, off, chunk_len))
                assert len(resp) == 5 + chunk_len, f"ROM_DUMP len {len(resp)} != {5 + chunk_len}"
                r_rid, r_addr = struct.unpack("<BI", resp[:5])
                assert r_rid == rid and r_addr == base + off
                for i, b in enumerate(resp[5:]):
                    dumped[r_addr + i] = b
                off += chunk_len

        mismatches = sum(1 for a, b in srec_mem.items() if dumped.get(a) != b)
        assert mismatches == 0, f"Found {mismatches} byte mismatches after ROM_DUMP!"
        print(f"[PASS] E2E ROM_DUMP byte-exact match: {len(srec_mem)}/{len(srec_mem)} bytes identical (0 mismatches)")

        # Recover back to normal mode, test RESET, SEAL & DISCONNECT
        seq = (seq + 1) & 0xFF
        in_rom = exchange(proc, CMD_BUS_RECOVER, seq, b"\x01")[0]
        assert in_rom == 0
        seq = (seq + 1) & 0xFF
        exchange(proc, CMD_RESET, seq)
        seq = (seq + 1) & 0xFF
        exchange(proc, CMD_SEAL, seq)
        seq = (seq + 1) & 0xFF
        exchange(proc, CMD_DISCONNECT, seq)
        print("[PASS] E2E BUS_RECOVER + RESET + SEAL + DISCONNECT")
    finally:
        proc.kill()
        proc.wait()


if __name__ == "__main__":
    main()
