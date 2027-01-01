use super::{
    Action, E, Result,
    library::{EXAMPLES, Library, key, safe_read},
    recording::{CURRENT, LIMIT},
    send,
};
use crate::release::{APP, SOURCE, VERSION, hash, parse_version};
use base64::{Engine as _, engine::general_purpose::STANDARD};
use serde::{Deserialize, Serialize};
use serde_json::{Value, json};
use std::{
    fs::{self, File},
    io::{BufRead, BufReader, Read, Write},
    path::PathBuf,
    time::{Duration, Instant},
};
const CHUNK: usize = 768;
pub fn compatible_release() -> bool {
    crate::release::USB_TRIAL_APPROVED && crate::release::Release::check().is_ok()
}
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
#[serde(deny_unknown_fields)]
pub(super) struct Settings {
    units: u8,
    layout: [u8; 4],
    mode: u8,
    interval: u16,
    picks: Vec<u8>,
    revision: u32,
}
impl Settings {
    fn valid(&self) -> bool {
        self.units <= 2
            && self.layout[0] < 15
            && self.layout[1..].iter().all(|&v| v < 10)
            && self.mode <= 3
            && matches!(self.interval, 100 | 250 | 500 | 1000)
            && self.picks.len() <= 6
            && (self.mode < 2 || !self.picks.is_empty())
            && self
                .picks
                .iter()
                .enumerate()
                .all(|(i, &v)| v < 206 && !self.picks[..i].contains(&v))
    }
}
#[derive(Debug, Clone, Serialize, Deserialize)]
struct Device {
    model: String,
    version: String,
    uid: String,
    session: String,
    slot: u8,
    catalogue: u32,
    card: String,
    free: u64,
    total: u64,
    recording: bool,
    desk: bool,
    connected: bool,
    settings: Option<Settings>,
    update: bool,
}
#[derive(Debug, Clone, Deserialize, Serialize)]
struct Entry {
    id: String,
    size: usize,
    #[serde(default)]
    saved: bool,
}

pub(super) trait Peer {
    fn request(&mut self, cmd: &str) -> Result<Value>;
}
#[allow(dead_code)]
pub(super) struct Serial<T = Box<dyn serialport::SerialPort>> {
    port: BufReader<T>,
}
#[allow(dead_code)]
impl Serial {
    pub fn open() -> Result<Self> {
        let names = crate::usb::ports().map_err(|_| E::Device)?;
        if names.len() != 1 {
            return Err(E::Device);
        }
        let port = serialport::new(&names[0], 115200)
            .timeout(Duration::from_millis(450))
            .preserve_dtr_on_open()
            .open()
            .map_err(|_| E::Device)?;
        Ok(Self {
            port: BufReader::new(port),
        })
    }
}
fn parse(line: &str, prefix: &str) -> Result<Value> {
    let (message, crc) = line.trim_end().rsplit_once(" *").ok_or(E::Verify)?;
    if crc.len() != 8
        || u32::from_str_radix(crc, 16).ok() != Some(crc32fast::hash(message.as_bytes()))
    {
        return Err(E::Verify);
    }
    let data: Value = serde_json::from_str(message.strip_prefix(prefix).ok_or(E::Changed)?)
        .map_err(|_| E::Invalid)?;
    match data["error"].as_str() {
        Some("consent") => Err(E::Consent),
        Some("settings") => Err(E::Settings),
        Some("rollback") => Err(E::Rollback),
        Some("newer") => Err(E::Newer),
        Some(_) => Err(E::Unavailable),
        None => Ok(data),
    }
}
impl<T: Read + Write> Peer for Serial<T> {
    fn request(&mut self, cmd: &str) -> Result<Value> {
        let nonce = crate::token().map_err(|_| E::Device)?;
        let prefix = format!("@AS1 {} ", &nonce[..16]);
        let message = format!("{prefix}{cmd}");
        if message.len() > 1200 || !message.bytes().all(|v| (32..127).contains(&v)) {
            return Err(E::Invalid);
        }
        writeln!(
            self.port.get_mut(),
            "{message} *{:08x}",
            crc32fast::hash(message.as_bytes())
        )
        .map_err(|_| E::Disconnected)?;
        let timeout = if cmd.contains(" HASH ") {
            120
        } else if cmd == "HEALTH" {
            2
        } else {
            8
        };
        let end = Instant::now() + Duration::from_secs(timeout);
        let mut buf = vec![];
        while Instant::now() < end {
            let room = 1800 - buf.len();
            let n = match self
                .port
                .by_ref()
                .take(room as u64)
                .read_until(10, &mut buf)
            {
                Ok(k) => k,
                Err(e) if e.kind() == std::io::ErrorKind::TimedOut => continue,
                _ => return Err(E::Disconnected),
            };
            if n == 0 || buf.len() >= 1800 {
                return Err(E::Disconnected);
            }
            if let Ok(line) = std::str::from_utf8(&buf)
                && line.starts_with(&prefix)
            {
                return parse(line, &prefix);
            }
            buf.clear();
        }
        Err(E::Disconnected)
    }
}
fn info(peer: &mut dyn Peer) -> Result<Device> {
    let d: Device = serde_json::from_value(peer.request("STATUS")?).map_err(|_| E::Device)?;
    if d.model != "audobd-touch"
        || !key(&d.session, 16)
        || !key(&d.uid, 16)
        || d.slot > 1
        || d.version.len() > 24
        || parse_version(d.version.as_bytes()).is_none()
        || !matches!(
            d.card.as_str(),
            "ready" | "missing" | "error" | "full" | "checking"
        )
        || d.free > d.total
        || d.total > 1 << 50
    {
        return Err(E::Device);
    }
    if !d.desk || d.recording || d.connected {
        return Err(E::Consent);
    }
    Ok(d)
}
fn contents(lib: &Library, peer: &mut dyn Peer, d: &Device) -> Result<Vec<Entry>> {
    let mut out = vec![];
    if d.card != "ready" && d.card != "full" {
        return Ok(out);
    }
    let local = lib.list()?;
    for i in 0..=4096 {
        let raw = peer.request(&format!("{} LIST {i}", d.session))?;
        if raw["end"] == true {
            return Ok(out);
        }
        let mut e: Entry = serde_json::from_value(raw).map_err(|_| E::Invalid)?;
        if !key(&e.id, 32)
            || !(64..=LIMIT).contains(&e.size)
            || out.iter().any(|v: &Entry| v.id == e.id)
        {
            return Err(E::Invalid);
        }
        e.saved = local.iter().any(|m| {
            m.id == e.id
                && lib
                    .root
                    .join(&m.digest)
                    .join("original.aod")
                    .symlink_metadata()
                    .is_ok_and(|f| f.is_file() && f.len() == e.size as u64)
                && safe_read(&lib.root.join(&m.digest).join("original.aod"), e.size).is_ok_and(
                    |bytes| {
                        hash(&bytes) == m.digest
                            && bytes.get(8..24).is_some_and(|id| hex::encode(id) == e.id)
                    },
                )
        });
        out.push(e);
    }
    Err(E::Invalid)
}
fn download(
    lib: &Library,
    peer: &mut dyn Peer,
    d: &Device,
    e: &Entry,
    progress: &mut dyn FnMut(usize, usize) -> Result<()>,
) -> Result<()> {
    let id = &e.id;
    let msg = peer.request(&format!("{} HASH {id}", d.session))?;
    let sha = msg["sha"]
        .as_str()
        .filter(|k| key(k, 64))
        .ok_or(E::Verify)?;
    if msg["size"] != e.size || msg["id"] != *id {
        return Err(E::Changed);
    }
    let partial = lib.root.join(format!(".{id}-{sha}.part"));
    if partial.symlink_metadata().is_ok_and(|m| !m.is_file()) {
        return Err(E::Storage);
    }
    let mut out = File::options().append(true).create(true).open(&partial)?;
    let mut offset = out.metadata()?.len() as usize;
    if offset > e.size {
        drop(out);
        fs::remove_file(partial)?;
        return Err(E::Verify);
    }
    progress(offset, e.size)?;
    while offset < e.size {
        let bytes = peer.request(&format!("{} READ {id} {offset}", d.session))?;
        let block = STANDARD
            .decode(bytes["data"].as_str().ok_or(E::Invalid)?)
            .map_err(|_| E::Invalid)?;
        if bytes["offset"] != offset
            || bytes["id"] != *id
            || block.len() != (e.size - offset).min(CHUNK)
        {
            return Err(E::Verify);
        }
        out.write_all(&block)?;
        offset += block.len();
        if offset.is_multiple_of(CHUNK * 16) || offset == e.size {
            out.sync_data()?;
            progress(offset, e.size)?
        }
    }
    out.sync_all()?;
    drop(out);
    let bytes = safe_read(&partial, LIMIT)?;
    if bytes.len() != e.size || hash(&bytes) != sha {
        fs::remove_file(partial)?;
        return Err(E::Verify);
    }
    lib.ingest_card(bytes, id)?;
    fs::remove_file(partial)?;
    Ok(())
}
fn settings(peer: &mut dyn Peer, d: &Device, c: &Settings) -> Result<Device> {
    if d.catalogue != CURRENT
        || !c.valid()
        || d.settings.as_ref().is_none_or(|s| s.revision != c.revision)
    {
        return Err(E::Settings);
    }
    let mut cmd = format!(
        "{} SET {} {} {} {} {} {} {} {} {}",
        d.session,
        c.revision,
        c.units,
        c.layout[0],
        c.layout[1],
        c.layout[2],
        c.layout[3],
        c.mode,
        c.interval,
        c.picks.len()
    );
    for i in &c.picks {
        cmd.push_str(&format!(" {i}"))
    }
    if peer.request(&cmd)?["ok"] != true {
        return Err(E::Settings);
    }
    let new = info(peer)?;
    if new.session != d.session || new.uid != d.uid {
        return Err(E::Changed);
    }
    let mut expected = c.clone();
    expected.revision = expected.revision.wrapping_add(1);
    if new.settings.as_ref() != Some(&expected) {
        return Err(E::Settings);
    }
    Ok(new)
}
fn update(
    peer: &mut dyn Peer,
    d: &Device,
    demo: bool,
    progress: &mut dyn FnMut(usize, usize) -> Result<()>,
) -> Result<Device> {
    // The demo version exists solely for exercising in-memory update transitions.
    if !d.update || (!demo && !compatible_release()) {
        return Err(E::Unavailable);
    }
    let old = parse_version(d.version.as_bytes()).ok_or(E::Unavailable)?;
    if old >= parse_version(VERSION.as_bytes()).ok_or(E::Package)? {
        return Err(E::Newer);
    }
    let (header, body) = APP.split_at(192);
    let begin = peer.request(&format!("{} BEGIN {}", d.session, STANDARD.encode(header)))?;
    let mut offset = begin["next"]
        .as_u64()
        .filter(|&n| n <= body.len() as u64)
        .ok_or(E::Update)? as usize;
    if begin["slot"] != 1 - d.slot {
        return Err(E::Update);
    }
    progress(offset, body.len())?;
    while offset < body.len() {
        let end = (offset + CHUNK).min(body.len());
        let ack = peer.request(&format!(
            "{} DATA {offset} {}",
            d.session,
            STANDARD.encode(&body[offset..end])
        ))?;
        if ack["next"] != end {
            return Err(E::Update);
        }
        offset = end;
        if offset.is_multiple_of(CHUNK * 12) || offset == body.len() {
            progress(offset, body.len())?
        }
    }
    if peer.request(&format!("{} FINISH", d.session))?["restart"] != true {
        return Err(E::Update);
    }
    // No success based solely on transport completion. The device tests its own
    // app and marks the trial valid, then reports it from the new boot.
    for _ in 0..18 {
        if !demo {
            std::thread::sleep(Duration::from_millis(800))
        }
        if let Ok(h) = peer.request("HEALTH") {
            if h["uid"] != d.uid {
                return Err(E::Changed);
            }
            if h["rollback"] == true || h["slot"] == d.slot {
                return Err(E::Rollback);
            }
            if h["healthy"] == true
                && h["slot"] == 1 - d.slot
                && h["version"] == VERSION
                && h["source"] == SOURCE
            {
                let mut result = d.clone();
                result.slot = 1 - d.slot;
                result.version = VERSION.to_string();
                return Ok(result);
            }
        }
    }
    Err(E::Update)
}
pub(super) fn handle(lib: &Library, peer: &mut dyn Peer, action: Action) -> Result<Value> {
    let mut d = info(peer)?;
    let session = match &action {
        Action::Device { .. } => &d.session,
        Action::Download { session, .. }
        | Action::Settings { session, .. }
        | Action::Update { session, .. } => session,
        _ => return Err(E::Invalid),
    };
    if *session != d.session {
        return Err(E::Changed);
    }
    if !d.settings.as_ref().is_some_and(Settings::valid) || d.catalogue != CURRENT {
        d.settings = None
    }
    let mut imported = 0;
    let mut updated = false;
    let mut skipped = 0;
    let mut files = match contents(lib, peer, &d) {
        Ok(entries) => entries,
        // Unreadable media must not prevent a settings change or a cardless update.
        Err(E::Invalid | E::Unavailable) if !matches!(action, Action::Download { .. }) => {
            d.card = "error".into();
            vec![]
        }
        Err(e) => return Err(e),
    };
    match action {
        Action::Device { .. } => (),
        Action::Download { .. } => {
            for e in files.iter_mut().filter(|e| !e.saved) {
                match download(lib, peer, &d, e, &mut |n, total| {
                    send(json!({"progress":"Importing drive","bytes":n,"total":total}))
                }) {
                    Ok(()) => {
                        e.saved = true;
                        imported += 1;
                    }
                    // Leave the file on the card and finish independent recordings.
                    Err(E::Invalid | E::Catalogue | E::Conflict | E::Verify | E::Unavailable) => {
                        skipped += 1
                    }
                    Err(error) => return Err(error),
                }
            }
        }
        Action::Settings { config, .. } => d = settings(peer, &d, &config)?,
        Action::Update {
            confirmed: true,
            skip_import,
            demo,
            ..
        } => {
            if (d.card == "error" || files.iter().any(|e| !e.saved)) && !skip_import {
                return Err(E::Consent);
            }
            d = update(peer, &d, demo, &mut |n, total| {
                send(
                    json!({"progress":if n==total{"Checking startup"}else{"Updating gauge"},"bytes":n,"total":total}),
                )
            })?;
            updated = true;
        }
        _ => return Err(E::Consent),
    }
    Ok(json!({"device":d,"files":files,"imported":imported,"skipped":skipped,"updated":updated}))
}

pub(super) struct Demo {
    state: PathBuf,
    device: Device,
    image: Vec<u8>,
}
impl Demo {
    pub fn new(lib: &Library) -> Result<Self> {
        let state = lib.root.join(".demo.json");
        let device = if state.exists() {
            serde_json::from_slice(&safe_read(&state, 4096)?).map_err(|_| E::Invalid)?
        } else {
            Device {
                model: "audobd-touch".into(),
                version: "2026.12.30-r3".into(),
                uid: "000000000000d001".into(),
                session: "0000000000000001".into(),
                slot: 0,
                catalogue: CURRENT,
                card: "ready".into(),
                free: 28706000896,
                total: 32000000000,
                recording: false,
                connected: false,
                desk: true,
                update: true,
                settings: Some(Settings {
                    units: 1,
                    layout: [0; 4],
                    mode: 0,
                    interval: 250,
                    picks: vec![],
                    revision: 1,
                }),
            }
        };
        Ok(Self {
            device,
            state,
            image: vec![],
        })
    }
    fn save(&self) -> Result<()> {
        if self.state.symlink_metadata().is_ok_and(|m| !m.is_file()) {
            return Err(E::Storage);
        }
        fs::write(
            &self.state,
            serde_json::to_vec(&self.device).map_err(|_| E::Invalid)?,
        )?;
        Ok(())
    }
}
impl Peer for Demo {
    fn request(&mut self, cmd: &str) -> Result<Value> {
        if cmd == "STATUS" {
            return Ok(json!(self.device));
        }
        if cmd == "HEALTH" {
            return Ok(
                json!({"uid":self.device.uid,"version":self.device.version,"source":SOURCE,"slot":self.device.slot,"healthy":true}),
            );
        }
        let mut split = cmd.split_ascii_whitespace();
        if split.next() != Some(&self.device.session) {
            return Err(E::Changed);
        }
        let op = split.next().ok_or(E::Invalid)?;
        let args: Vec<_> = split.collect();
        let num = |i: usize| {
            args.get(i)
                .and_then(|s| s.parse::<usize>().ok())
                .ok_or(E::Invalid)
        };
        match op {
            "LIST" => {
                if let Some(data) = EXAMPLES.get(num(0)?) {
                    Ok(json!({"id":hex::encode(&data[8..24]),"size":data.len()}))
                } else {
                    Ok(json!({"end":true}))
                }
            }
            "HASH" | "READ" => {
                let data = EXAMPLES
                    .iter()
                    .find(|d| hex::encode(&d[8..24]) == args[0])
                    .ok_or(E::Invalid)?;
                if op == "HASH" {
                    return Ok(json!({"id":args[0],"size":data.len(),"sha":hash(data)}));
                }
                let at = num(1)?;
                Ok(
                    json!({"id":args[0],"offset":at,"data":STANDARD.encode(&data[at..(at+CHUNK).min(data.len())])}),
                )
            }
            "SET" => {
                self.device.settings = Some(Settings {
                    units: num(1)? as u8,
                    layout: [num(2)? as u8, num(3)? as u8, num(4)? as u8, num(5)? as u8],
                    mode: num(6)? as u8,
                    interval: num(7)? as u16,
                    picks: (9..args.len()).map(|i| num(i).unwrap() as u8).collect(),
                    revision: (num(0)? as u32).wrapping_add(1),
                });
                self.save()?;
                Ok(json!({"ok":true}))
            }
            "BEGIN" => {
                if args[0] != STANDARD.encode(&APP[..192]) {
                    return Err(E::Package);
                }
                Ok(json!({"slot":1-self.device.slot,"next":self.image.len()}))
            }
            "DATA" => {
                if num(0)? != self.image.len() {
                    return Err(E::Update);
                }
                self.image
                    .extend(STANDARD.decode(args[1]).map_err(|_| E::Invalid)?);
                Ok(json!({"next":self.image.len()}))
            }
            "FINISH" => {
                if self.image != APP[192..] {
                    return Err(E::Verify);
                }
                self.device.slot = 1 - self.device.slot;
                self.device.version = VERSION.into();
                self.save()?;
                Ok(json!({"restart":true}))
            }
            _ => Err(E::Invalid),
        }
    }
}

#[cfg(test)]
#[path = "wire_tests.rs"]
mod tests;
