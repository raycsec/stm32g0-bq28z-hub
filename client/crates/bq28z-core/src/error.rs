use thiserror::Error;

pub type Result<T> = std::result::Result<T, Error>;

#[derive(Debug, Error)]
pub enum Error {
    #[error("I/O transport error: {0}")]
    Io(#[from] std::io::Error),

    #[error("protocol framing error: {0}")]
    Protocol(String),

    #[error("CRC16 mismatch: expected 0x{expected:04X}, got 0x{actual:04X}")]
    CrcMismatch { expected: u16, actual: u16 },

    #[error("sequence mismatch: expected {expected}, got {actual}")]
    SeqMismatch { expected: u8, actual: u8 },

    #[error("device returned error code {code} ({meaning})")]
    Device { code: i16, meaning: &'static str },

    #[error("SREC parse error at line {line}: {msg}")]
    SrecParse { line: usize, msg: String },

    #[error("FlashStream parse error at line {line}: {msg}")]
    FlashStreamParse { line: usize, msg: String },

    #[error("profile error: {0}")]
    Profile(String),

    #[error("invalid argument: {0}")]
    InvalidArg(String),

    #[error("operation timed out")]
    Timeout,
}

impl Error {
    pub fn from_device_status(code: i16) -> Result<()> {
        if code == 0 {
            return Ok(());
        }
        let meaning = match code {
            -1 => "invalid argument",
            -2 => "I2C NACK",
            -3 => "I2C timeout",
            -4 => "I2C bus fault",
            -5 => "checksum error",
            -6 => "verify mismatch",
            -7 => "security state rejected",
            -8 => "inter-word timing violation",
            -9 => "security cooldown active",
            -10 => "power rail unsafe",
            -11 => "invalid state machine transition",
            -12 => "address or length out of range",
            -13 => "unsupported operation (disabled at compile time)",
            -14 => "aborted",
            -15 => "hardware/environment interlock rejected",
            -16 => "non-blocking state machine busy",
            -17 => "no active handshake session",
            _ => "unknown device error",
        };
        Err(Error::Device { code, meaning })
    }
}
