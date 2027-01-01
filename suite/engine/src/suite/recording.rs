//! AudOBD journals, iPhone sample exports and the recoverable card format.
//! No location data is decoded or sent to the desktop view.
use super::{E, Result};
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::collections::HashSet;

pub const CURRENT: u32 = 3192949914;
pub const LIMIT: usize = 128 * 1024 * 1024;
fn catalogue_size(h: u32) -> Result<usize> {
    match h {
        CURRENT => Ok(206),
        3907328539 => Ok(205),
        472126319 => Ok(45),
        _ => Err(E::Catalogue),
    }
}
const NAMES: [(u8, &str, &str); 5] = [
    (0, "engine_speed", "rpm"),
    (17, "boost_actual_a", "kPa"),
    (6, "pedal_d", "%"),
    (66, "oil_temp", "degC"),
    (31, "baro_pressure", "kPa"),
];
pub const AGE: [u32; 5] = [2000, 2000, 2000, 15000, 2000];
fn le(b: &[u8], at: usize) -> u32 {
    u32::from_le_bytes(b[at..at + 4].try_into().unwrap())
}
#[derive(Serialize, Deserialize, Clone, Debug)]
#[serde(rename_all = "camelCase")]
pub struct Meta {
    pub id: String,
    pub digest: String,
    pub catalogue: u32,
    pub number: u32,
    pub started: Option<f64>,
    pub firmware: String,
    pub kind: String,
    pub duration: u32,
    pub frames: usize,
    pub gaps: u32,
    pub lost: u32,
    pub incomplete: bool,
    pub peaks: [Option<f32>; 5],
}
#[derive(Serialize, Debug)]
pub struct Drive {
    pub meta: Meta,
    pub breaks: Vec<u32>,
    // elapsed ms, value, disconnected from preceding sample
    pub series: [Vec<(u32, f32, bool)>; 5],
}
#[derive(Deserialize, Debug)]
struct Reading {
    id: u8,
    q: u8,
    v: Option<f32>,
}
#[derive(Deserialize, Debug)]
struct Frame {
    t: f64,
    boot: u32,
    seq: u32,
    samples: Vec<Reading>,
    #[serde(default)]
    lost: u32,
}
struct Input {
    id: String,
    kind: &'static str,
    firmware: String,
    number: u32,
    cat: u32,
    rows: Vec<Frame>,
    incomplete: bool,
    lost: u32,
}
impl Input {
    fn new(cat: u32, id: String, kind: &'static str) -> Result<Self> {
        catalogue_size(cat)?;
        if id.is_empty()
            || id.len() > 64
            || !id.bytes().all(|c| c.is_ascii_alphanumeric() || c == b'-')
        {
            return Err(E::Invalid);
        }
        Ok(Self {
            id,
            kind,
            cat,
            firmware: String::new(),
            number: 0,
            rows: vec![],
            incomplete: false,
            lost: 0,
        })
    }
    fn finish(mut self) -> Result<Drive> {
        if self.rows.is_empty() || self.rows.len() > 2_000_000 {
            return Err(E::Invalid);
        }
        self.rows.sort_by(|a, b| a.t.total_cmp(&b.t));
        let base = self.rows[0].t;
        let mut meta = Meta {
            id: self.id,
            digest: String::new(),
            catalogue: self.cat,
            kind: self.kind.into(),
            firmware: self.firmware,
            number: self.number,
            started: if base > 946684800000.0 && base < 4102444800000.0 {
                Some(base)
            } else {
                None
            },
            duration: 0,
            frames: 0,
            gaps: 0,
            lost: 0,
            incomplete: self.incomplete,
            peaks: [None; 5],
        };
        let mut series: [Vec<(u32, f32, bool)>; 5] = Default::default();
        let mut breaks = Vec::new();
        let mut pending = [true; 5];
        let mut last: Option<(u32, u32, u32)> = None;
        let mut atmos: Option<(u32, f32)> = None;
        let mut seen = HashSet::new();
        let count = catalogue_size(self.cat)?;
        for f in self.rows {
            if !seen.insert((f.boot, f.seq)) {
                continue;
            }
            if !(0.0..=604800000.0).contains(&(f.t - base))
                || f.samples.is_empty()
                || f.samples.len() > 6
            {
                return Err(E::Invalid);
            }
            let ms = (f.t - base).round() as u32;
            if let Some((boot, seq, at)) = last {
                let skip = if boot == f.boot {
                    f.seq.wrapping_sub(seq).saturating_sub(1)
                } else {
                    0
                };
                let lost = if skip > 10_000_000 { f.lost } else { skip };
                if boot != f.boot || skip > 0 || ms - at > 2000 {
                    pending.fill(true);
                    meta.gaps += 1;
                    breaks.push(ms);
                    meta.lost = meta.lost.saturating_add(lost);
                    if boot != f.boot || ms - at > 2000 {
                        atmos = None;
                    }
                }
            }
            last = Some((f.boot, f.seq, ms));
            meta.frames += 1;
            meta.duration = ms;
            let mut values = [None; 5];
            let mut present = [false; 5];
            for s in f.samples {
                if s.id as usize >= count || s.q > 11 {
                    return Err(E::Catalogue);
                }
                if let Some(i) = NAMES.iter().position(|n| n.0 == s.id) {
                    if present[i] {
                        return Err(E::Invalid);
                    }
                    present[i] = true;
                    if s.q == 0 {
                        values[i] = s.v.filter(|v| v.is_finite() && v.abs() < 1_000_000.0)
                    }
                }
            }
            if present[4] {
                atmos = values[4]
                    .filter(|v| (40.0..=125.0).contains(v))
                    .map(|p| (ms, p));
            }
            let pressure = values[1];
            let boost = pressure
                .zip(atmos)
                .filter(|(_, a)| ms - a.0 <= 60_000)
                .map(|(p, a)| p - a.1);
            for (i, value) in [values[0], boost, values[2], values[3], pressure]
                .into_iter()
                .enumerate()
            {
                if let Some(v) = value {
                    let gap = pending[i] || series[i].last().is_none_or(|p| ms - p.0 > AGE[i]);
                    series[i].push((ms, v, gap));
                    pending[i] = false;
                    meta.peaks[i] = Some(meta.peaks[i].map_or(v, |m| m.max(v)));
                } else if present[if i == 4 { 1 } else { i }] {
                    pending[i] = true
                }
            }
        }
        if series.iter().all(Vec::is_empty) {
            return Err(E::Invalid);
        }
        // The card trailer counts queue drops already visible as sequence gaps.
        meta.lost = meta.lost.max(self.lost);
        Ok(Drive {
            meta,
            series,
            breaks,
        })
    }
}

pub fn journal(data: &[u8], overlay: &[u8], meta: &[u8], catalog: &[u8]) -> Result<Drive> {
    let m: Value = serde_json::from_slice(meta).map_err(|_| E::Invalid)?;
    let c: Value = serde_json::from_slice(catalog).map_err(|_| E::Catalogue)?;
    let cat = m["catalogueHash"]
        .as_u64()
        .and_then(|n| u32::try_from(n).ok())
        .ok_or(E::Catalogue)?;
    let count = catalogue_size(cat)?;
    if c["catalogue_hash"] != cat || c["signals"].as_array().map(Vec::len) != Some(count) {
        return Err(E::Catalogue);
    }
    for (i, name, unit) in NAMES {
        if i as usize >= count {
            continue;
        }
        let s = &c["signals"][i as usize];
        if s["name"] != name || s["unit"] != unit {
            return Err(E::Catalogue);
        }
    }
    let mut input = Input::new(cat, m["id"].as_str().ok_or(E::Invalid)?.into(), "Journal")?;
    input.incomplete = m["status"] != "saved";
    for bytes in [data, overlay] {
        for line in bytes.split_inclusive(|b| *b == 10) {
            if line.len() > 65536 || input.rows.len() >= 2_000_000 {
                return Err(E::Invalid);
            }
            if line.iter().all(u8::is_ascii_whitespace) {
                continue;
            }
            let row: Value = match serde_json::from_slice(line) {
                Ok(v) => v,
                Err(_) if !line.ends_with(b"\n") => {
                    input.incomplete = true;
                    break;
                }
                Err(_) => return Err(E::Invalid),
            };
            if row["type"] == "frame" {
                input
                    .rows
                    .push(serde_json::from_value(row).map_err(|_| E::Invalid)?)
            }
        }
    }
    // The phone wins when an offline overlay carries an identical frame.
    let mut seen = HashSet::new();
    input.rows.retain(|f| seen.insert((f.boot, f.seq)));
    input.finish()
}
pub fn csv_export(data: &[u8]) -> Result<Drive> {
    let mut csv = csv::Reader::from_reader(data);
    let header = csv.headers().map_err(|_| E::Invalid)?.clone();
    let [time, boot, seq, id, name, unit, value, quality, drive, hash] = [
        "utc_ms",
        "boot",
        "sequence",
        "signal_id",
        "signal",
        "unit",
        "value",
        "quality",
        "drive_id",
        "catalogue_hash",
    ]
    .map(|s| header.iter().position(|k| k == s).unwrap_or(usize::MAX));
    if [time, boot, seq, id, name, unit, value, quality, drive, hash].contains(&usize::MAX) {
        return Err(E::Invalid);
    }
    let mut input: Option<Input> = None;
    for record in csv.records() {
        let r = record.map_err(|_| E::Invalid)?;
        let cat = r[hash].parse().map_err(|_| E::Catalogue)?;
        if input.is_none() {
            input = Some(Input::new(cat, r[drive].into(), "CSV")?)
        }
        let a = input.as_mut().unwrap();
        if cat != a.cat || r[drive] != a.id {
            return Err(E::Catalogue);
        }
        let sid = r[id].parse().map_err(|_| E::Invalid)?;
        if let Some(n) = NAMES.iter().find(|n| n.0 == sid)
            && (&r[name] != n.1 || &r[unit] != n.2)
        {
            return Err(E::Catalogue);
        }
        let (boot, seq) = (
            r[boot].parse().map_err(|_| E::Invalid)?,
            r[seq].parse().map_err(|_| E::Invalid)?,
        );
        if a.rows.last().is_none_or(|f| f.seq != seq || f.boot != boot) {
            if a.rows.len() >= 2_000_000 {
                return Err(E::Invalid);
            }
            a.rows.push(Frame {
                boot,
                seq,
                t: r[time].parse().map_err(|_| E::Invalid)?,
                samples: vec![],
                lost: 0,
            });
        }
        let f = a.rows.last_mut().unwrap();
        if f.samples.len() >= 6 {
            return Err(E::Invalid);
        }
        f.samples.push(Reading {
            id: sid,
            q: r[quality].parse().map_err(|_| E::Invalid)?,
            v: r[value].parse().ok(),
        })
    }
    input.ok_or(E::Invalid)?.finish()
}

pub fn card(data: &[u8]) -> Result<Drive> {
    if data.len() < 64 || &data[..4] != b"AOD1" || le(data, 60) != crc32fast::hash(&data[..60]) {
        return Err(E::Invalid);
    }
    let mut a = Input::new(le(data, 4), hex::encode(&data[8..24]), "Card")?;
    a.number = le(data, 24);
    let fw = std::str::from_utf8(&data[28..52])
        .map_err(|_| E::Invalid)?
        .trim_end_matches('\0');
    if fw.is_empty()
        || !fw
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b"-.".contains(&b))
    {
        return Err(E::Invalid);
    }
    a.firmware = fw.into();
    let (mut n, mut at, mut tick) = (0, 64, None::<u32>);
    let mut elapsed = 0u64;
    a.incomplete = true;
    while data.len() - at >= 16 {
        let h = &data[at..at + 16];
        at += 16;
        let len = le(h, 8) as usize;
        if le(h, 4) != n || len > 4096 || len > data.len() - at {
            break;
        }
        let body = &data[at..at + len];
        at += len;
        if le(h, 12) != crc32fast::hash(body) {
            break;
        }
        if h.starts_with(b"END1") && len == 4 {
            a.lost = le(body, 0);
            a.incomplete = at != data.len() || a.lost != 0;
            break;
        }
        if !h.starts_with(b"BLK1") || len == 0 {
            break;
        }
        n += 1;
        let mut b = body;
        while !b.is_empty() {
            if b.len() < 24
                || b[..2] != [165, 2]
                || !(1..=6).contains(&b[2])
                || b[3] != 0
                || a.rows.len() >= 2_000_000
            {
                return Err(E::Invalid);
            }
            if le(b, 4) != a.cat {
                return Err(E::Catalogue);
            }
            let size = 24 + 6 * b[2] as usize;
            if b.len() < size {
                return Err(E::Invalid);
            }
            let rx = le(b, 20);
            if let Some(prev) = tick {
                elapsed += rx.wrapping_sub(prev) as u64
            }
            tick = Some(rx);
            let samples = b[24..size]
                .as_chunks::<6>()
                .0
                .iter()
                .map(|s| Reading {
                    id: s[0],
                    q: s[1],
                    v: Some(f32::from_bits(le(s, 2))),
                })
                .collect();
            a.rows.push(Frame {
                t: elapsed as f64,
                boot: le(b, 8),
                seq: le(b, 12),
                lost: 0,
                samples,
            });
            b = &b[size..];
        }
    }
    a.finish()
}
