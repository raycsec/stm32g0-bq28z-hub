use bq28z_core::{Bq28zClient, SerialTransport, SrecImage};
use std::env;
use std::fs;
use std::time::Duration;

fn parse_hex_u32(s: &str) -> Result<u32, Box<dyn std::error::Error>> {
    let clean = s
        .strip_prefix("0x")
        .or_else(|| s.strip_prefix("0X"))
        .unwrap_or(s);
    if clean.is_empty() || !clean.bytes().all(|b| b.is_ascii_hexdigit()) {
        return Err(format!("invalid hex literal '{}'", s).into());
    }
    Ok(u32::from_str_radix(clean, 16)?)
}

fn main() -> Result<(), Box<dyn std::error::Error>> {
    let args: Vec<String> = env::args().collect();
    if args.len() < 4 {
        let prog = args.first().map(String::as_str).unwrap_or("rust-sdk-usage");
        return Err(format!(
            "Usage: {} <port> <unseal_hex> <full_access_hex> [flash_input.srec]",
            prog
        )
        .into());
    }

    let transport = SerialTransport::open(&args[1], 115_200, Duration::from_millis(1500))?;
    let mut client = Bq28zClient::with_default_profile(transport)?;

    let hs = client.handshake(0xFF, 320)?;
    println!(
        "Handshake OK: active_caps=0x{:02X}, max_payload={} B",
        hs.active_caps, hs.negotiated_max_payload
    );

    let info = client.get_info()?;
    println!(
        "Telemetry: {} mV, {} mA, RSOC {}%, SOH {}%, Cycles {}",
        info.voltage_mv, info.current_ma, info.rsoc_pct, info.soh_pct, info.cycle_count
    );

    let unseal = parse_hex_u32(&args[2])?;
    let full_access = parse_hex_u32(&args[3])?;
    let sec = client.unlock(unseal, Some(full_access))?;
    println!("Unlocked: SEC1:SEC0 = {}", sec);

    let backup = client.dump_srec(|done, total| {
        if done == total || done.is_multiple_of(4096) {
            println!("Dump progress: {}/{} bytes", done, total);
        }
    })?;
    fs::write("backup_dump.srec", backup.encode(16))?;
    println!("Saved backup_dump.srec ({} bytes)", backup.memory.len());

    if let Some(srec_path) = args.get(4) {
        let img = SrecImage::parse(&fs::read_to_string(srec_path)?)?;
        client.flash_srec(&img, true, |done, total| {
            if done == total || done.is_multiple_of(4096) {
                println!("Flash progress: {}/{} bytes", done, total);
            }
        })?;
        println!("Flashed {} successfully", srec_path);
    } else {
        client.bus_recover(true)?;
    }

    client.disconnect()?;
    Ok(())
}
