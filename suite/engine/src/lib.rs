//! Shared install state machine. The only live entry point requires the session
//! protocol; neither the CLI nor the desktop can specify flash bytes or offsets.
#![forbid(unsafe_code)]
mod release;
pub mod suite;
// The reference transport is retained for host tests, never for production I/O here.
#[allow(dead_code)]
mod usb;
use base64::{Engine as _, engine::general_purpose::STANDARD};
use release::{CHUNK, NVS, Release, SIZE, Segment, VERSION, hash};
use serde::{Deserialize, Serialize};
use std::time::{Duration, Instant};
use zeroize::Zeroizing;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum Fault {
    Protocol,
    Cancelled,
    Expired,
    Package,
    Port,
    Connection,
    Unsupported,
    Protected,
    Different,
    Probe,
    TouchTimeout,
    TouchSignal,
    Layout,
    Newer,
    Backup,
    Write,
    Verify,
    Boot,
    Interrupted,
}
pub type Result<T> = std::result::Result<T, Fault>;

#[derive(Deserialize)]
#[serde(tag = "op", rename_all = "snake_case", deny_unknown_fields)]
pub enum Request {
    Scan,
    Check { port: String },
    Demo { interrupt: bool },
    Tap,
    Install { token: String },
    Saved { token: String, digest: String },
    Cancel,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum TouchHint {
    Press,
    Lift,
    Miss,
    Unstable,
    Signal,
}

#[derive(Serialize)]
#[serde(tag = "event", rename_all = "snake_case")]
pub enum Event {
    Devices {
        ports: Vec<String>,
        version: &'static str,
    },
    Checking,
    Touch,
    TouchFeedback {
        hint: TouchHint,
    },
    Ready {
        id: String,
        suffix: String,
        version: &'static str,
        token: String,
        demo: bool,
    },
    Progress {
        stage: &'static str,
        percent: u8,
    },
    // These two events are private IPC. A snapshot contains pairing credentials.
    // Never print the stream to diagnostics or persist it unencrypted.
    Block {
        index: usize,
        data: String,
    },
    Seal {
        digest: String,
        token: String,
    },
    Complete {
        version: &'static str,
        changed: bool,
        demo: bool,
    },
    Error {
        code: Fault,
    },
}

pub trait Host {
    fn emit(&mut self, event: Event) -> Result<()>;
    fn receive(&mut self) -> Result<Request>;
    fn poll_cancel(&mut self) -> Result<()> {
        Ok(())
    }
    fn progress(&mut self, stage: &'static str, n: usize, total: usize) -> Result<()> {
        self.emit(Event::Progress {
            stage,
            percent: ((100 * n / total.max(1)).min(100)) as u8,
        })
    }
}

struct Identity {
    mac: String,
}
impl Identity {
    fn id(&self) -> String {
        hash(format!("audobd-device-v1/{}", self.mac).as_bytes())
    }
    fn suffix(&self) -> String {
        self.mac
            .replace(':', "")
            .chars()
            .skip(8)
            .collect::<String>()
            .to_uppercase()
    }
}

trait Device {
    fn test(&mut self, host: &mut dyn Host) -> Result<Identity>;
    fn reconnect(&mut self) -> Result<Identity>;
    fn read(&mut self, addr: usize, size: usize) -> Result<Vec<u8>>;
    fn write(&mut self, segments: &[Segment], host: &mut dyn Host) -> Result<()>;
    fn boot(&mut self) -> Result<()>;
}

fn token() -> Result<String> {
    let mut bytes = [0; 16];
    getrandom::fill(&mut bytes).map_err(|_| Fault::Protocol)?;
    Ok(hex::encode(bytes))
}

pub fn run(req: Request, host: &mut dyn Host) -> Result<()> {
    match req {
        Request::Scan => {
            // Discovery is simulated as an empty list. No serial enumeration.
            host.emit(Event::Devices {
                ports: vec![],
                version: VERSION,
            })
        }
        Request::Check { .. } => Err(Fault::Unsupported),
        Request::Demo { interrupt } => install(&mut Simulation::new(interrupt), true, host),
        _ => Err(Fault::Protocol),
    }
}

fn install(dev: &mut dyn Device, demo: bool, host: &mut dyn Host) -> Result<()> {
    // Only the in-memory simulator (and unit-test mocks) reach this branch.
    let release = if demo || cfg!(test) {
        Release::simulation()
    } else {
        Release::check()?
    };
    host.emit(Event::Checking)?;
    let seen = dev.test(host)?;
    let guard = token()?;
    let start = Instant::now();
    host.emit(Event::Ready {
        id: seen.id(),
        suffix: seen.suffix(),
        version: VERSION,
        token: guard.clone(),
        demo,
    })?;
    match host.receive()? {
        Request::Cancel => return Err(Fault::Cancelled),
        Request::Install { token } if token == guard => (),
        _ => return Err(Fault::Protocol),
    }
    if start.elapsed() > Duration::from_secs(180) {
        return Err(Fault::Expired);
    }
    host.progress("backup", 0, SIZE)?;
    if dev.reconnect()?.mac != seen.mac {
        return Err(Fault::Different);
    }
    let mut snapshot = Zeroizing::new(Vec::with_capacity(SIZE));
    for addr in (0..SIZE).step_by(CHUNK) {
        let block = Zeroizing::new(dev.read(addr, CHUNK).map_err(|_| Fault::Backup)?);
        if block.len() != CHUNK {
            return Err(Fault::Backup);
        }
        snapshot.extend_from_slice(&block);
        host.progress("backup", snapshot.len(), SIZE)?;
    }
    let plan = release.plan(&snapshot)?;
    if !demo && !plan.is_empty() {
        // Hold the original USB handle open until macOS has durably saved,
        // decrypted and checked the exact snapshot. EOF or mismatch stops here.
        let ack = token()?;
        let digest = hash(&snapshot);
        for (index, block) in snapshot.chunks(CHUNK).enumerate() {
            host.emit(Event::Block {
                index,
                data: STANDARD.encode(block),
            })?;
        }
        host.emit(Event::Seal {
            digest: digest.clone(),
            token: ack.clone(),
        })?;
        match host.receive()? {
            Request::Saved { token, digest: d } if token == ack && d == digest => (),
            _ => return Err(Fault::Backup),
        }
    }
    if !plan.is_empty() {
        host.progress("write", 0, 1)?;
        dev.write(&plan, host)?;
    }
    // After a successful write, a broken UI pipe must not strand the display
    // in its loader. Still stop on any actual readback or boot failure.
    let mut report = |stage, n, total| {
        let result = host.progress(stage, n, total);
        if plan.is_empty() { result } else { Ok(()) }
    };
    report("verify", 0, 1)?;
    // Compare every byte we sent, including sector padding, plus the original NVS.
    // Transport checksums alone are not an authenticity guarantee.
    let total = plan.iter().map(|s| s.bytes.len()).sum::<usize>() + NVS.len();
    let mut done = 0;
    for s in &plan {
        let mut bytes = Vec::with_capacity(s.bytes.len());
        for addr in (s.start..s.end()).step_by(CHUNK) {
            let len = (s.end() - addr).min(CHUNK);
            bytes.extend(dev.read(addr, len).map_err(|_| Fault::Verify)?);
            done += len;
            report("verify", done, total)?;
        }
        s.verify(&bytes)?;
    }
    let settings = Zeroizing::new(dev.read(NVS.start, NVS.len()).map_err(|_| Fault::Verify)?);
    if settings.as_slice() != &snapshot[NVS] {
        return Err(Fault::Verify);
    }
    report("verify", total, total)?;
    report("boot", 0, 1)?;
    dev.boot()?;
    host.emit(Event::Complete {
        version: VERSION,
        changed: !plan.is_empty(),
        demo,
    })
}

// No live device can be constructed by this branch, even during simulated failure.
struct Simulation {
    memory: Vec<u8>,
    interrupt: bool,
}
impl Simulation {
    fn new(interrupt: bool) -> Self {
        Self {
            memory: vec![0xff; SIZE],
            interrupt,
        }
    }
    fn identity() -> Identity {
        Identity {
            mac: "02:00:00:00:de:01".into(),
        }
    }
}
impl Device for Simulation {
    fn test(&mut self, host: &mut dyn Host) -> Result<Identity> {
        host.emit(Event::Touch)?;
        match host.receive()? {
            Request::Tap => Ok(Self::identity()),
            Request::Cancel => Err(Fault::Cancelled),
            _ => Err(Fault::Protocol),
        }
    }
    fn reconnect(&mut self) -> Result<Identity> {
        Ok(Self::identity())
    }
    fn read(&mut self, start: usize, len: usize) -> Result<Vec<u8>> {
        std::thread::sleep(Duration::from_millis(29));
        Ok(self.memory[start..start + len].to_vec())
    }
    fn write(&mut self, segments: &[Segment], host: &mut dyn Host) -> Result<()> {
        let total = segments.iter().map(|s| s.bytes.len()).sum();
        let mut written = 0;
        for s in segments {
            for (i, block) in s.bytes.chunks(32768).enumerate() {
                std::thread::sleep(Duration::from_millis(43));
                let at = s.start + i * 32768;
                self.memory[at..at + block.len()].copy_from_slice(block);
                written += block.len();
                host.progress("write", written, total)?;
                if self.interrupt && written >= total / 2 {
                    return Err(Fault::Interrupted);
                }
            }
        }
        Ok(())
    }
    fn boot(&mut self) -> Result<()> {
        std::thread::sleep(Duration::from_millis(650));
        Ok(())
    }
}

#[cfg(test)]
mod tests;
