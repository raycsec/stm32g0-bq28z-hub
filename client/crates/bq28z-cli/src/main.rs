use bq28z_core::{srec_to_flashstream, Bq28zClient, ProfileRegistry, SerialTransport, SrecImage};
use clap::{ArgAction, Parser, Subcommand};
use indicatif::{ProgressBar, ProgressStyle};
use std::fs;
use std::path::PathBuf;
use std::time::Duration;

#[derive(Parser)]
#[command(
    name = "bq28z-cli",
    version,
    about = "STM32G0B1 TI fuel-gauge hub & SREC/FlashStream CLI"
)]
struct Cli {
    #[arg(short, long, global = true)]
    port: Option<String>,

    #[arg(short, long, global = true, default_value_t = 115200)]
    baud: u32,

    #[arg(long, global = true)]
    profile: Option<String>,

    #[arg(long, global = true)]
    profiles_file: Option<PathBuf>,

    #[arg(short = 'y', long, global = true, default_value_t = false)]
    yes: bool,

    #[arg(long, global = true)]
    slot: Option<u8>,

    #[command(subcommand)]
    cmd: Commands,
}

#[derive(Subcommand)]
enum Commands {
    Ports,
    Slot {
        #[arg(long)]
        select: Option<u8>,
    },
    Info,
    Status,
    Unlock {
        #[arg(long)]
        unseal: String,
        #[arg(long)]
        full_access: Option<String>,
    },
    Seal,
    Reset,
    ReadDf {
        #[arg(long)]
        addr: String,
        #[arg(long)]
        len: u16,
    },
    WriteDf {
        #[arg(long)]
        addr: String,
        #[arg(long)]
        hex: String,
    },
    SetParam {
        #[arg(long)]
        name: String,
        #[arg(long)]
        value: i32,
    },
    DumpSrec {
        #[arg(short, long)]
        output: PathBuf,
        #[arg(long, default_value_t = true, action = ArgAction::Set)]
        exit_fw: bool,
    },
    BusRecover {
        #[arg(long, default_value_t = true, action = ArgAction::Set)]
        exit_rom: bool,
    },
    FlashSrec {
        #[arg(short, long)]
        input: PathBuf,
        #[arg(long, default_value_t = true, action = ArgAction::Set)]
        exit_fw: bool,
    },
    AnalyzeSrec {
        #[arg(short, long)]
        input: PathBuf,
    },
    SrecToFs {
        #[arg(short, long)]
        input: PathBuf,
        #[arg(short, long)]
        output: PathBuf,
    },
}

fn parse_hex_u32(s: &str) -> Result<u32, String> {
    let clean = s
        .strip_prefix("0x")
        .or_else(|| s.strip_prefix("0X"))
        .unwrap_or(s);
    if clean.is_empty() || !clean.bytes().all(|b| b.is_ascii_hexdigit()) {
        return Err(format!("invalid hex '{}'", s));
    }
    u32::from_str_radix(clean, 16).map_err(|_| format!("invalid hex '{}'", s))
}

fn parse_hex_u16(s: &str) -> Result<u16, String> {
    let v = parse_hex_u32(s)?;
    u16::try_from(v).map_err(|_| format!("address '{}' exceeds 16-bit range", s))
}

fn parse_hex_bytes(s: &str) -> Result<Vec<u8>, String> {
    let clean: String = s.chars().filter(|c| !c.is_whitespace()).collect();
    if !clean.is_ascii() {
        return Err("hex string must be ASCII".into());
    }
    if !clean.len().is_multiple_of(2) {
        return Err("hex string must have even length".into());
    }
    let mut out = Vec::with_capacity(clean.len() / 2);
    for i in (0..clean.len()).step_by(2) {
        let pair = &clean[i..i + 2];
        if !pair.bytes().all(|b| b.is_ascii_hexdigit()) {
            return Err(format!("invalid hex byte '{}'", pair));
        }
        let b = u8::from_str_radix(pair, 16).map_err(|_| format!("invalid hex byte '{}'", pair))?;
        out.push(b);
    }
    Ok(out)
}

fn load_profile(cli: &Cli) -> Result<bq28z_core::ChipProfile, String> {
    let reg = if let Some(path) = &cli.profiles_file {
        let txt = fs::read_to_string(path).map_err(|e| e.to_string())?;
        ProfileRegistry::from_json_str(&txt).map_err(|e| e.to_string())?
    } else {
        ProfileRegistry::builtin().map_err(|e| e.to_string())?
    };
    match cli.profile.as_deref() {
        Some(id) => reg.get(id).cloned().map_err(|e| e.to_string()),
        None => reg.default_profile().cloned().map_err(|e| e.to_string()),
    }
}

fn require_yes(cli: &Cli, op: &str) -> Result<(), String> {
    if !cli.yes {
        return Err(format!(
            "refusing {} without --yes confirmation flag (pass -y/--yes to proceed)",
            op
        ));
    }
    Ok(())
}

fn open_client_inner(
    cli: &Cli,
    apply_global_slot: bool,
) -> Result<Bq28zClient<SerialTransport>, String> {
    let port = cli
        .port
        .as_deref()
        .ok_or_else(|| "missing required --port <COMx|/dev/ttyACMx>".to_string())?;
    let profile = load_profile(cli)?;
    let transport = SerialTransport::open(port, cli.baud, Duration::from_millis(1500))
        .map_err(|e| e.to_string())?;
    let mut client = Bq28zClient::new(transport, profile);
    client.handshake(0xFF, 320).map_err(|e| e.to_string())?;
    if apply_global_slot {
        if let Some(slot_id) = cli.slot {
            if let Err(e) = client.select_slot(Some(slot_id)) {
                let _ = client.disconnect();
                return Err(e.to_string());
            }
        }
    }
    Ok(client)
}

fn open_client(cli: &Cli) -> Result<Bq28zClient<SerialTransport>, String> {
    open_client_inner(cli, true)
}

fn make_progress(total: u64, msg: &str) -> ProgressBar {
    let pb = ProgressBar::new(total);
    let style =
        ProgressStyle::with_template("{msg} [{bar:40.cyan/blue}] {bytes}/{total_bytes} ({eta})")
            .unwrap_or_else(|_| ProgressStyle::default_bar());
    pb.set_style(style);
    pb.set_message(msg.to_string());
    pb
}

fn run() -> Result<(), String> {
    let cli = Cli::parse();
    match &cli.cmd {
        Commands::Ports => {
            let ports = serialport::available_ports().map_err(|e| e.to_string())?;
            for p in ports {
                println!("{}", p.port_name);
            }
        }
        Commands::AnalyzeSrec { input } => {
            let text = fs::read_to_string(input).map_err(|e| e.to_string())?;
            let img = SrecImage::parse(&text).map_err(|e| e.to_string())?;
            let regions = img.regions();
            println!(
                "{}",
                serde_json::to_string_pretty(&serde_json::json!({
                    "header": img.header,
                    "entry_point": img.entry_point.map(|a| format!("0x{:06X}", a)),
                    "total_bytes": img.memory.len(),
                    "regions": regions,
                }))
                .map_err(|e| e.to_string())?
            );
        }
        Commands::SrecToFs { input, output } => {
            let profile = load_profile(&cli)?;
            let text = fs::read_to_string(input).map_err(|e| e.to_string())?;
            let img = SrecImage::parse(&text).map_err(|e| e.to_string())?;
            let fs_out = srec_to_flashstream(&img, &profile).map_err(|e| e.to_string())?;
            fs::write(output, fs_out).map_err(|e| e.to_string())?;
            println!("Wrote FlashStream to {}", output.display());
        }
        Commands::Slot { select } => {
            if let (Some(g), Some(s)) = (cli.slot, *select) {
                if g != s {
                    return Err(format!(
                        "conflicting --slot {} and --select {} values",
                        g, s
                    ));
                }
            }
            let target = select.or(cli.slot);
            let mut client = open_client_inner(&cli, false)?;
            let res = client.select_slot(target).map_err(|e| e.to_string());
            let _ = client.disconnect();
            let st = res?;
            println!(
                "{}",
                serde_json::to_string_pretty(&st).map_err(|e| e.to_string())?
            );
        }
        Commands::Info => {
            let mut client = open_client(&cli)?;
            let res = client.get_info().map_err(|e| e.to_string());
            let _ = client.disconnect();
            let info = res?;
            println!(
                "{}",
                serde_json::to_string_pretty(&info).map_err(|e| e.to_string())?
            );
        }
        Commands::Status => {
            let mut client = open_client(&cli)?;
            let res = client.get_ext_status().map_err(|e| e.to_string());
            let _ = client.disconnect();
            let st = res?;
            println!(
                "{}",
                serde_json::to_string_pretty(&st).map_err(|e| e.to_string())?
            );
        }
        Commands::Unlock {
            unseal,
            full_access,
        } => {
            let uk = parse_hex_u32(unseal)?;
            let fk = match full_access {
                Some(s) => Some(parse_hex_u32(s)?),
                None => None,
            };
            let mut client = open_client(&cli)?;
            let res = client.unlock(uk, fk).map_err(|e| e.to_string());
            let _ = client.disconnect();
            let sec = res?;
            println!("Security state SEC1:SEC0 = {}", sec);
        }
        Commands::Seal => {
            let mut client = open_client(&cli)?;
            let res = client.seal().map_err(|e| e.to_string());
            let _ = client.disconnect();
            res?;
            println!("Device sealed.");
        }
        Commands::Reset => {
            require_yes(&cli, "device reset")?;
            let mut client = open_client(&cli)?;
            let res = client.reset().map_err(|e| e.to_string());
            let _ = client.disconnect();
            res?;
            println!("Device reset sent.");
        }
        Commands::ReadDf { addr, len } => {
            let a = parse_hex_u16(addr)?;
            let mut client = open_client(&cli)?;
            let res = client.read_df(a, *len).map_err(|e| e.to_string());
            let _ = client.disconnect();
            let bytes = res?;
            for b in &bytes {
                print!("{:02X} ", b);
            }
            println!();
        }
        Commands::WriteDf { addr, hex } => {
            require_yes(&cli, "Data Flash write")?;
            let a = parse_hex_u16(addr)?;
            let bytes = parse_hex_bytes(hex)?;
            let mut client = open_client(&cli)?;
            let res = client.write_df(a, &bytes).map_err(|e| e.to_string());
            let _ = client.disconnect();
            res?;
            println!("Wrote {} bytes to DF 0x{:04X}.", bytes.len(), a);
        }
        Commands::SetParam { name, value } => {
            require_yes(&cli, "Data Flash parameter update")?;
            let mut client = open_client(&cli)?;
            let res = client.set_param(name, *value).map_err(|e| e.to_string());
            let _ = client.disconnect();
            res?;
            println!("Updated DF param '{}' = {}.", name, value);
        }
        Commands::DumpSrec { output, exit_fw } => {
            let mut client = open_client(&cli)?;
            let pb = make_progress(1, "Dumping ROM");
            let res = client
                .dump_srec(|done, total| {
                    pb.set_length(total as u64);
                    pb.set_position(done as u64);
                })
                .and_then(|img| {
                    if *exit_fw {
                        let _ = client.bus_recover(true)?;
                    }
                    Ok(img)
                })
                .map_err(|e| e.to_string());
            let _ = client.disconnect();
            let img = res?;
            pb.finish_with_message("Dump complete");
            fs::write(output, img.encode(16)).map_err(|e| e.to_string())?;
            println!("Saved SREC to {}", output.display());
        }
        Commands::BusRecover { exit_rom } => {
            let mut client = open_client(&cli)?;
            let res = client.bus_recover(*exit_rom).map_err(|e| e.to_string());
            let _ = client.disconnect();
            let still_in_rom = res?;
            println!("Bus recovery done (in_rom = {}).", still_in_rom);
        }
        Commands::FlashSrec { input, exit_fw } => {
            require_yes(&cli, "ROM SREC flash")?;
            let text = fs::read_to_string(input).map_err(|e| e.to_string())?;
            let img = SrecImage::parse(&text).map_err(|e| e.to_string())?;
            let mut client = open_client(&cli)?;
            let pb = make_progress(1, "Flashing ROM");
            let res = client
                .flash_srec(&img, *exit_fw, |done, total| {
                    pb.set_length(total as u64);
                    pb.set_position(done as u64);
                })
                .map_err(|e| e.to_string());
            let _ = client.disconnect();
            res?;
            pb.finish_with_message("Flash complete");
            println!("Flashed {} bytes successfully.", img.memory.len());
        }
    }
    Ok(())
}

fn main() {
    if let Err(err) = run() {
        eprintln!("error: {}", err);
        std::process::exit(1);
    }
}
