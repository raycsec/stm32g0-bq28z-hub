use bq28z_core::{srec_to_flashstream, Bq28zClient, ProfileRegistry, SerialTransport, SrecImage};
use clap::{Parser, Subcommand};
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

    #[arg(long, global = true, default_value = "bq28z610_v0_17")]
    profile: String,

    #[arg(long, global = true)]
    profiles_file: Option<PathBuf>,

    #[command(subcommand)]
    cmd: Commands,
}

#[derive(Subcommand)]
enum Commands {
    Ports,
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
    },
    FlashSrec {
        #[arg(short, long)]
        input: PathBuf,
        #[arg(long, default_value_t = true)]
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
    u32::from_str_radix(clean, 16).map_err(|_| format!("invalid hex '{}'", s))
}

fn parse_hex_bytes(s: &str) -> Result<Vec<u8>, String> {
    let clean: String = s.chars().filter(|c| !c.is_whitespace()).collect();
    if !clean.len().is_multiple_of(2) {
        return Err("hex string must have even length".into());
    }
    let mut out = Vec::with_capacity(clean.len() / 2);
    for i in (0..clean.len()).step_by(2) {
        let b = u8::from_str_radix(&clean[i..i + 2], 16)
            .map_err(|_| format!("invalid hex byte '{}'", &clean[i..i + 2]))?;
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
    reg.get(&cli.profile).cloned().map_err(|e| e.to_string())
}

fn open_client(cli: &Cli) -> Result<Bq28zClient<SerialTransport>, String> {
    let port = cli
        .port
        .as_deref()
        .ok_or_else(|| "missing required --port <COMx|/dev/ttyACMx>".to_string())?;
    let profile = load_profile(cli)?;
    let transport = SerialTransport::open(port, cli.baud, Duration::from_millis(1500))
        .map_err(|e| e.to_string())?;
    Ok(Bq28zClient::new(transport, profile))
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
        Commands::Info => {
            let mut client = open_client(&cli)?;
            let info = client.get_info().map_err(|e| e.to_string())?;
            println!(
                "{}",
                serde_json::to_string_pretty(&info).map_err(|e| e.to_string())?
            );
        }
        Commands::Status => {
            let mut client = open_client(&cli)?;
            let st = client.get_ext_status().map_err(|e| e.to_string())?;
            println!(
                "{}",
                serde_json::to_string_pretty(&st).map_err(|e| e.to_string())?
            );
        }
        Commands::Unlock {
            unseal,
            full_access,
        } => {
            let mut client = open_client(&cli)?;
            let uk = parse_hex_u32(unseal)?;
            let fk = match full_access {
                Some(s) => Some(parse_hex_u32(s)?),
                None => None,
            };
            let sec = client.unlock(uk, fk).map_err(|e| e.to_string())?;
            println!("Security state SEC1:SEC0 = {}", sec);
        }
        Commands::Seal => {
            let mut client = open_client(&cli)?;
            client.seal().map_err(|e| e.to_string())?;
            println!("Device sealed.");
        }
        Commands::Reset => {
            let mut client = open_client(&cli)?;
            client.reset().map_err(|e| e.to_string())?;
            println!("Device reset sent.");
        }
        Commands::ReadDf { addr, len } => {
            let mut client = open_client(&cli)?;
            let a = parse_hex_u32(addr)? as u16;
            let bytes = client.read_df(a, *len).map_err(|e| e.to_string())?;
            for b in &bytes {
                print!("{:02X} ", b);
            }
            println!();
        }
        Commands::WriteDf { addr, hex } => {
            let mut client = open_client(&cli)?;
            let a = parse_hex_u32(addr)? as u16;
            let bytes = parse_hex_bytes(hex)?;
            client.write_df(a, &bytes).map_err(|e| e.to_string())?;
            println!("Wrote {} bytes to DF 0x{:04X}.", bytes.len(), a);
        }
        Commands::SetParam { name, value } => {
            let mut client = open_client(&cli)?;
            client.set_param(name, *value).map_err(|e| e.to_string())?;
            println!("Updated DF param '{}' = {}.", name, value);
        }
        Commands::DumpSrec { output } => {
            let mut client = open_client(&cli)?;
            let pb = make_progress(1, "Dumping ROM");
            let img = client
                .dump_srec(|done, total| {
                    pb.set_length(total as u64);
                    pb.set_position(done as u64);
                })
                .map_err(|e| e.to_string())?;
            pb.finish_with_message("Dump complete");
            fs::write(output, img.encode(16)).map_err(|e| e.to_string())?;
            println!("Saved SREC to {}", output.display());
        }
        Commands::FlashSrec { input, exit_fw } => {
            let mut client = open_client(&cli)?;
            let text = fs::read_to_string(input).map_err(|e| e.to_string())?;
            let img = SrecImage::parse(&text).map_err(|e| e.to_string())?;
            let pb = make_progress(1, "Flashing ROM");
            client
                .flash_srec(&img, *exit_fw, |done, total| {
                    pb.set_length(total as u64);
                    pb.set_position(done as u64);
                })
                .map_err(|e| e.to_string())?;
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
