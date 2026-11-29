use bq28z_core::{Bq28zClient, SerialTransport, SrecImage};
use std::env;
use std::fs;
use std::time::Duration;

fn parse_hex_u32(s: &str) -> u32 {
    let clean = s.strip_prefix("0x").or_else(|| s.strip_prefix("0X")).unwrap_or(s);
    u32::from_str_radix(clean, 16).expect("valid 32-bit hex key")
}

fn main() -> Result<(), Box<dyn std::error::Error>> {
    let args: Vec<String> = env::args().collect();
    if args.len() < 4 {
        eprintln!(
            "Usage: {} <port> <unseal_hex> <full_access_hex> [flash_input.srec]",
            args[0]
        );
        return Ok(());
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

    let unseal = parse_hex_u32(&args[2]);
    let full_access = parse_hex_u32(&args[3]);
    let sec = client.unlock(unseal, Some(full_access))?;
    println!("Unlocked: SEC1:SEC0 = {}", sec);

    let backup = client.dump_srec(|done, total| {
        if done == total || done % 4096 == 0 {
            println!("Dump progress: {}/{} bytes", done, total);
        }
    })?;
    fs::write("backup_dump.srec", backup.encode(16))?;
    println!("Saved backup_dump.srec ({} bytes)", backup.memory.len());

    if let Some(srec_path) = args.get(4) {
        let img = SrecImage::parse(&fs::read_to_string(srec_path)?)?;
        client.flash_srec(&img, true, |done, total| {
            if done == total || done % 4096 == 0 {
                println!("Flash progress: {}/{} bytes", done, total);
            }
        })?;
        println!("Flashed {} successfully", srec_path);
    }

    client.disconnect()?;
    Ok(())
}
