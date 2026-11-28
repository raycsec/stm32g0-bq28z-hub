pub mod client;
pub mod error;
pub mod flashstream;
pub mod profile;
pub mod protocol;
pub mod srec;
pub mod transport;

pub use client::{Bq28zClient, ExtStatus, PingResponse, StdInfo};
pub use error::{Error, Result};
pub use flashstream::{parse_flashstream, srec_to_flashstream, FlashStreamOp};
pub use profile::{ChipProfile, FlashChunk, ProfileRegistry, RomRegionKind};
pub use srec::{MemoryRegion, SrecImage};
pub use transport::{MockTransport, PipeTransport, Transport};

#[cfg(feature = "serial")]
pub use transport::SerialTransport;
