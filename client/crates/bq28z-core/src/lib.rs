pub mod client;
pub mod error;
#[cfg(feature = "flashstream")]
pub mod flashstream;
pub mod profile;
pub mod protocol;
#[cfg(feature = "srec")]
pub mod srec;
pub mod transport;

pub use client::{Bq28zClient, ExtStatus, HandshakeResponse, PingResponse, SlotStatus, StdInfo};
pub use error::{Error, Result};
#[cfg(feature = "flashstream")]
pub use flashstream::{parse_flashstream, srec_to_flashstream, FlashStreamOp};
pub use profile::{ChipProfile, FlashChunk, ProfileRegistry, RomRegionKind};
#[cfg(feature = "srec")]
pub use srec::{MemoryRegion, SrecImage};
pub use transport::{MockTransport, PipeTransport, Transport};

#[cfg(feature = "serial")]
pub use transport::SerialTransport;
