//! The DIY helper offers only an in-memory demo. It cannot approve device images.
use crate::{Fault, Result};
use sha2::{Digest, Sha256};

// This source tree ships no installable payloads, verification keys or release pins.
// Deliberately invalid fixtures exercise the in-memory state machines only.
pub const VERSION: &str = "2026.12.30-r4";
pub const SOURCE: &str = "simulation";
pub const USB_TRIAL_APPROVED: bool = false;
pub const PROBE: &[u8] = &[];
pub const SIZE: usize = 0x400000;
pub const CHUNK: usize = 0x20000;
pub const NVS: std::ops::Range<usize> = 0x9000..0xe000;
pub(crate) const APP: &[u8] = &[0x11; 192 + 16384];
const CLIP: &[u8] = &[0x22; 4096];
const BOOT: &[u8] = &[0x33; 4096];
const PARTITIONS: &[u8] = &[0x44; 4096];
const OTA: &[u8] = &[0x55; 4096];
const FACTORY_TABLE: &str = "";
const FACTORY_APP: &str = "";

pub fn hash(bytes: &[u8]) -> String {
    hex::encode(Sha256::digest(bytes))
}

pub struct Release {
    app: &'static [u8],
    clip: Vec<u8>,
}

#[derive(Debug)]
pub struct Segment {
    pub(crate) start: usize,
    pub(crate) bytes: Vec<u8>,
}
impl Segment {
    pub fn end(&self) -> usize {
        self.start + self.bytes.len()
    }
    pub fn verify(&self, data: &[u8]) -> Result<()> {
        if data == self.bytes {
            Ok(())
        } else {
            Err(Fault::Verify)
        }
    }
}
impl Release {
    pub(super) fn simulation() -> Self {
        Self {
            app: &APP[192..],
            clip: CLIP.to_vec(),
        }
    }

    // Real installation is unavailable in this distribution. Reject every
    // hardware package, even if someone replaces the example bytes.
    pub fn check() -> Result<Self> {
        Err(Fault::Package)
    }

    pub fn plan(&self, old: &[u8]) -> Result<Vec<Segment>> {
        if old.len() != SIZE {
            return Err(Fault::Backup);
        }
        let table = &old[0x8000..0x9000];
        let touch = table.starts_with(PARTITIONS);
        let factory_layout = hash(table) == FACTORY_TABLE;
        let factory = factory_layout && hash(&old[0x10000..0x11000]) == FACTORY_APP;
        // A matching app alone must never authorize replacing a foreign layout.
        // An interrupted table write can only follow our bootloader and full app.
        let same = old[0x10000..].starts_with(self.app);
        let blank = erased(old);
        let interrupted_table = same
            && old[0x1000..].starts_with(BOOT)
            && partial(&table[..PARTITIONS.len()], PARTITIONS)
            && erased(&table[PARTITIONS.len()..]);
        let first = &old[0x10000..0x11000];
        let interrupted_app = factory_layout && partial(first, &self.app[..4096]);
        // On a blank kit, also accept a partial write before the table switch.
        // Every non-erased byte must agree with the intended segments.
        let from_blank = erased(table)
            && erased(&old[..0x1000])
            && erased(&old[0x9000..0x10000])
            && erased(&old[0x1d0000..0x390000])
            && partial(&old[0x1000..0x8000], BOOT)
            && partial(&old[0x10000..0x1d0000], self.app)
            && partial(&old[0x390000..], &self.clip);
        if !(touch || factory || blank || interrupted_table || interrupted_app || from_blank) {
            return Err(Fault::Layout);
        }
        if !blank && newer_version(&old[0x10000..0x390000]) {
            return Err(Fault::Newer);
        }
        let mut plan = Vec::new();
        // Write the application before switching layouts, and the boot selector last.
        // Never include NVS or the second app slot, even as padding.
        for (start, end, bytes) in [
            (0x10000, 0x1d0000, self.app),
            (0x390000, SIZE, self.clip.as_slice()),
            (0x1000, 0x8000, BOOT),
            (0x8000, 0x9000, PARTITIONS),
            (0xe000, 0x10000, OTA),
        ] {
            if start == 0x390000 && touch && alternate_clip(&old[start..]) {
                continue;
            }
            if old[start..].starts_with(bytes) {
                continue;
            }
            let len = bytes.len().next_multiple_of(4096);
            if start + len > end || len == 0 {
                return Err(Fault::Package);
            }
            let mut bytes = bytes.to_vec();
            bytes.resize(len, 0xff);
            plan.push(Segment { start, bytes });
        }
        Ok(plan)
    }
}

fn erased(bytes: &[u8]) -> bool {
    bytes.iter().all(|&v| v == 0xff)
}

// A flash interrupted between programmed pages leaves a matching prefix and
// erased remainder. Never accept unrelated bytes after a partial prefix.
fn partial(area: &[u8], expected: &[u8]) -> bool {
    let count = area
        .iter()
        .zip(expected)
        .take_while(|(a, b)| a == b)
        .count();
    erased(&area[count..])
}

// Retain a user's other clip when the Touch label and file header agree.
// The bundled clip (10) must compare in full, including on retry.
fn alternate_clip(area: &[u8]) -> bool {
    if area.len() < 4096 + 24
        || &area[..4] != b"ACLP"
        || &area[4096..4104] != b"AOBC\x01\x00\x01\x00"
    {
        return false;
    }
    let word = |at: usize| u32::from_le_bytes(area[at..at + 4].try_into().unwrap());
    let (n, size, check) = (word(4), word(8), word(12));
    n < 10
        && (24..=area.len() - 4096).contains(&(size as usize))
        && check == !(n.wrapping_mul(0x9e3779b1) ^ size)
        && (word(4104) == size
            || (word(4104).checked_add(4) == Some(size)
                && &area[4096 + size as usize - 4..4096 + size as usize] == b"LINE"))
}

// Reject recognizable later date/revision strings in either Touch slot.
fn newer_version(slots: &[u8]) -> bool {
    let current = parse_version(VERSION.as_bytes()).unwrap();
    slots
        .split(|&b| b == 0)
        .any(|s| parse_version(s).is_some_and(|v| v > current))
}
pub(crate) fn parse_version(raw: &[u8]) -> Option<(u32, u8, u8, u32)> {
    if !(13..=20).contains(&raw.len()) || !raw.starts_with(b"20") {
        return None;
    }
    let s = std::str::from_utf8(raw).ok()?;
    let (date, rev) = s.split_once("-r")?;
    let mut it = date.split('.');
    let value = (
        it.next()?.parse().ok()?,
        it.next()?.parse().ok()?,
        it.next()?.parse().ok()?,
        rev.parse().ok()?,
    );
    it.next().is_none().then_some(value)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn demo_bytes_never_verify_as_firmware() {
        assert!(matches!(Release::check(), Err(Fault::Package)));
    }
    #[test]
    fn refuse_unknown_layout() {
        assert!(matches!(
            Release::simulation().plan(&vec![0x66; SIZE]),
            Err(Fault::Layout)
        ));
    }
}
