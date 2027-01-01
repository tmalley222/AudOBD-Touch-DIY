//! ELEGOO E32R28T over a CH340 bridge. Enumeration never opens a serial port.
use super::{Device, Event, Fault, Host, Identity, Result, Segment, TouchHint};
use crate::release::{PROBE, SIZE, SOURCE, VERSION};
use espflash::{
    command::Command,
    connection::{Connection, Port, ResetAfterOperation, ResetBeforeOperation},
    flasher::Flasher,
    image_format,
    target::{Chip, DefaultProgressCallback, ProgressCallbacks, XtalFrequency},
};
use md5::{Digest, Md5};
use serialport::{SerialPort, SerialPortType, UsbPortInfo};
use std::{
    io::{self, Read},
    time::{Duration, Instant},
};

fn supported(path: &str, usb: &UsbPortInfo) -> bool {
    // macOS advertises both a dial-in and a call-out device.
    let ok = if cfg!(target_os = "macos") {
        path.starts_with("/dev/cu.")
    } else if cfg!(windows) {
        path.strip_prefix("COM")
            .is_some_and(|n| n.parse::<u16>().is_ok())
    } else {
        path.starts_with("/dev/ttyUSB")
    };
    ok && (usb.vid, usb.pid) == (0x1a86, 0x7523)
}
fn candidates() -> Result<Vec<(String, UsbPortInfo)>> {
    let ports = serialport::available_ports().map_err(|_| Fault::Port)?;
    Ok(ports
        .into_iter()
        .filter_map(|p| match p.port_type {
            SerialPortType::UsbPort(info) if supported(&p.port_name, &info) => {
                Some((p.port_name, info))
            }
            _ => None,
        })
        .collect())
}
pub fn ports() -> Result<Vec<String>> {
    let mut names: Vec<_> = candidates()?.into_iter().map(|p| p.0).collect();
    names.sort();
    names.dedup();
    Ok(names)
}
fn selected(name: &str) -> Result<UsbPortInfo> {
    let mut list = candidates()?;
    if list.len() != 1 || list[0].0 != name {
        return Err(Fault::Port);
    }
    Ok(list.remove(0).1)
}
fn safe_chip(fuse0: u32, fuse5: u32, fuse6: u32, jedec: u32) -> Result<()> {
    // Classic ESP32 EFUSE_BLK0_RDATA0/5/6, read only. Reject read locks, encryption
    // counter/config, disabled UART download, Secure Boot or download restriction.
    if fuse0 & 0x0fff_0000 != 0 || fuse5 & 0xf000_0000 != 0 || fuse6 & 0x3b0 != 0 {
        return Err(Fault::Protected);
    }
    // espflash may fall back to 4 MB on an unknown ID. Demand the actual
    // JEDEC capacity byte and a valid manufacturer, not the fallback.
    if ((jedec >> 16) & 0xff) != 0x16 || matches!(jedec & 0xff, 0 | 255) {
        return Err(Fault::Unsupported);
    }
    Ok(())
}
fn connect(port: Port, info: UsbPortInfo, stub: bool) -> Result<(Flasher, Identity)> {
    let c = Connection::new(
        port,
        info,
        ResetAfterOperation::NoResetNoStub,
        ResetBeforeOperation::DefaultReset,
        115200,
    );
    let mut f = Flasher::connect(
        c,
        stub,
        true,
        false,
        Some(Chip::Esp32),
        stub.then_some(230400),
    )
    .map_err(|_| Fault::Connection)?;
    if f.secure_download_mode() {
        return Err(Fault::Protected);
    }
    let info = f.device_info().map_err(|_| Fault::Connection)?;
    if info.chip != Chip::Esp32
        || info.flash_size.size() != SIZE as u32
        || info.crystal_frequency != XtalFrequency::_40Mhz
        || !matches!(info.revision, Some((3, _)))
    {
        return Err(Fault::Unsupported);
    }
    let mac = info.mac_address.ok_or(Fault::Unsupported)?;
    if mac.len() != 17 || mac == "00:00:00:00:00:00" || mac == "ff:ff:ff:ff:ff:ff" {
        return Err(Fault::Unsupported);
    }
    f.flash_detect()
        .map_err(|_| Fault::Connection)?
        .ok_or(Fault::Unsupported)?;
    let mut reg = |addr| f.connection().read_reg(addr).map_err(|_| Fault::Connection);
    let jedec = reg(Chip::Esp32.spi_registers().w0())?;
    safe_chip(reg(0x3ff5a000)?, reg(0x3ff5a014)?, reg(0x3ff5a018)?, jedec)?;
    Ok((f, Identity { mac }))
}
pub struct Usb {
    name: String,
    screen: Option<Port>,
    flash: Option<Flasher>,
    writing: bool,
}
impl Usb {
    pub fn new(name: String) -> Self {
        Self {
            name,
            screen: None,
            flash: None,
            writing: false,
        }
    }
    fn flasher(&mut self) -> Result<&mut Flasher> {
        self.flash.as_mut().ok_or(Fault::Connection)
    }
}
fn reset(port: &mut Port) -> Result<()> {
    port.write_data_terminal_ready(false)
        .map_err(|_| Fault::Connection)?;
    port.write_request_to_send(true)
        .map_err(|_| Fault::Connection)?;
    std::thread::sleep(Duration::from_millis(110));
    port.write_request_to_send(false)
        .map_err(|_| Fault::Connection)
}
impl Drop for Usb {
    fn drop(&mut self) {
        if self.writing {
            return;
        }
        if let Some(p) = self.screen.as_mut() {
            let _ = reset(p);
        }
        if let Some(f) = self.flash.as_mut() {
            let _ = f.connection().reset();
        }
    }
}
fn read_lines(
    port: &mut Port,
    seconds: u64,
    mut accept: impl FnMut(&[u8]) -> Result<bool>,
) -> Result<bool> {
    port.set_timeout(Duration::from_millis(250))
        .map_err(|_| Fault::Connection)?;
    let end = Instant::now() + Duration::from_secs(seconds);
    let mut line = Vec::with_capacity(512);
    let mut chunk = [0; 256];
    let mut overflow = false;
    while Instant::now() < end {
        accept(&[])?; // allow cancellation even when no serial traffic arrives
        match port.read(&mut chunk) {
            Ok(0) => return Err(Fault::Connection),
            Ok(count) => {
                for &b in &chunk[..count] {
                    match b {
                        b'\n' => {
                            if !overflow && accept(&line)? {
                                return Ok(true);
                            }
                            overflow = false;
                            line.clear();
                        }
                        b'\r' => (),
                        _ if line.len() < 512 => line.push(b),
                        _ => overflow = true,
                    }
                }
            }
            Err(e)
                if matches!(
                    e.kind(),
                    io::ErrorKind::TimedOut | io::ErrorKind::Interrupted
                ) =>
            {
                continue;
            }
            Err(_) => return Err(Fault::Connection),
        }
    }
    Ok(false)
}

struct Boot {
    release: String,
    slot: bool,
    version: bool,
    display: bool,
    ble: bool,
}
impl Boot {
    fn new() -> Self {
        Self {
            release: format!("release={VERSION} design=native-cockpit firmwareSource={SOURCE}"),
            slot: false,
            version: false,
            display: false,
            ble: false,
        }
    }
    fn observe(&mut self, line: &[u8]) -> bool {
        if line.starts_with(b"update: mode=") {
            self.slot = line == b"update: mode=0 program=app0";
            self.version = false;
            self.display = false;
            self.ble = false;
        }
        if line.starts_with(b"release=") {
            self.version = line == self.release.as_bytes();
        }
        self.display |= line.starts_with(b"touch: graph memory=");
        self.ble |= line.starts_with(b"ble: init ok,");
        self.slot && self.version && self.display && self.ble
    }
}

// No temporary plaintext file. The stub's checksum covers transport errors only.
fn read_region(c: &mut Connection, addr: usize, len: usize) -> Result<Vec<u8>> {
    const BLOCK: usize = 4096;
    if len == 0 || len > super::CHUNK || !len.is_multiple_of(BLOCK) || addr + len > SIZE {
        return Err(Fault::Verify);
    }
    c.command(Command::ReadFlash {
        offset: addr as u32,
        size: len as u32,
        block_size: BLOCK as u32,
        max_in_flight: 1, // write_raw clears RX before each acknowledgement.
    })
    .map_err(|_| Fault::Connection)?;
    fn packet(c: &mut Connection) -> Result<Vec<u8>> {
        c.read_flash_response()
            .map_err(|_| Fault::Connection)?
            .ok_or(Fault::Verify)?
            .value
            .try_into()
            .map_err(|_| Fault::Verify)
    }
    let mut out = Vec::with_capacity(len);
    while out.len() < len {
        let part = packet(c)?;
        if part.len() != BLOCK {
            return Err(Fault::Verify);
        }
        out.extend(part);
        c.write_raw(out.len() as u32)
            .map_err(|_| Fault::Connection)?;
    }
    if packet(c)?[..] != Md5::digest(&out)[..] {
        return Err(Fault::Verify);
    }
    Ok(out)
}
struct Meter<'a> {
    host: &'a mut dyn Host,
    parts: &'a [Segment],
    total: usize,
    complete: usize,
    size: usize,
    blocks: usize,
}
impl ProgressCallbacks for Meter<'_> {
    fn init(&mut self, addr: u32, total: usize) {
        self.size = self
            .parts
            .iter()
            .find(|s| s.start == addr as usize)
            .map(|s| s.bytes.len())
            .unwrap_or_default();
        self.blocks = total.max(1);
    }
    fn update(&mut self, n: usize) {
        // Once a write begins, finish the transaction even if the UI closes.
        let _ = self.host.progress(
            "write",
            self.complete + self.size * n / self.blocks,
            self.total,
        );
    }
    fn verifying(&mut self) {}
    fn finish(&mut self, _skipped: bool) {
        self.complete += self.size;
    }
}
// Only the RAM probe can authorize the physical check. Hints are advisory,
// and cannot advance to the separate installation confirmation.
#[derive(Default)]
struct ScreenCheck {
    shown: bool,
    armed: bool,
    hint: Option<TouchHint>,
}
impl ScreenCheck {
    fn timeout(&self) -> Fault {
        if !self.shown {
            Fault::Probe
        } else if self.hint == Some(TouchHint::Signal) {
            Fault::TouchSignal
        } else {
            Fault::TouchTimeout
        }
    }
    fn accept(&mut self, line: &[u8], host: &mut dyn Host) -> Result<bool> {
        host.poll_cancel()?;
        if line == b"AT2 READY" {
            if !self.shown {
                self.shown = true;
                host.emit(Event::Touch)?;
            }
            return Ok(false);
        }
        if !self.shown {
            return Ok(false);
        }
        let hint = match line {
            b"AT2 ARMED" => {
                self.armed = true;
                // Preserve a missed-target hint after the person lifts their finger.
                if self.hint == Some(TouchHint::Miss) {
                    return Ok(false);
                }
                TouchHint::Press
            }
            b"AT2 LIFT" => {
                self.armed = false;
                TouchHint::Lift
            }
            b"AT2 SIGNAL" => {
                self.armed = false;
                TouchHint::Signal
            }
            b"AT2 MISS" => {
                self.armed = false;
                TouchHint::Miss
            }
            b"AT2 UNSTABLE" => TouchHint::Unstable,
            b"AT2 TIMEOUT" => return Err(self.timeout()),
            b"AT2 TAP" => return Ok(self.armed),
            _ => return Ok(false),
        };
        if self.hint != Some(hint) {
            self.hint = Some(hint);
            host.emit(Event::TouchFeedback { hint })?;
        }
        Ok(false)
    }
}
impl Device for Usb {
    fn test(&mut self, host: &mut dyn Host) -> Result<Identity> {
        let info = selected(&self.name)?;
        let port = serialport::new(&self.name, 115200)
            .timeout(Duration::from_secs(3))
            .open_native()
            .map_err(|_| Fault::Port)?;
        let (mut f, identity) = connect(port, info, false)?;
        if let Err(err) = host.poll_cancel() {
            let _ = f.connection().reset();
            return Err(err);
        }
        let loaded = f.load_elf_to_ram(PROBE, &mut DefaultProgressCallback);
        let port = self.screen.insert(f.into_connection().into_serial());
        loaded.map_err(|_| Fault::Probe)?;
        let mut screen = ScreenCheck::default();
        if !read_lines(port, 68, |line| screen.accept(line, host))? {
            return Err(screen.timeout());
        }
        Ok(identity)
    }
    fn reconnect(&mut self) -> Result<Identity> {
        let info = selected(&self.name)?;
        let port = self.screen.take().ok_or(Fault::Connection)?;
        let (f, id) = connect(port, info, true)?;
        self.flash = Some(f);
        Ok(id)
    }
    fn read(&mut self, start: usize, len: usize) -> Result<Vec<u8>> {
        read_region(self.flasher()?.connection(), start, len)
    }
    fn write(&mut self, parts: &[Segment], host: &mut dyn Host) -> Result<()> {
        let items: Vec<_> = parts
            .iter()
            .map(|s| image_format::Segment::new(s.start as u32, &s.bytes))
            .collect();
        let mut meter = Meter {
            host,
            parts,
            total: parts.iter().map(|s| s.bytes.len()).sum(),
            complete: 0,
            size: 0,
            blocks: 1,
        };
        self.writing = true;
        self.flasher()?
            .write_bins_to_flash(&items, &mut meter)
            .map_err(|e| match e {
                espflash::Error::VerifyFailed => Fault::Verify,
                _ => Fault::Write,
            })
    }
    fn boot(&mut self) -> Result<()> {
        let mut port = self
            .flash
            .take()
            .ok_or(Fault::Boot)?
            .into_connection()
            .into_serial();
        port.set_baud_rate(115200).map_err(|_| Fault::Boot)?;
        port.clear(serialport::ClearBuffer::Input)
            .map_err(|_| Fault::Boot)?;
        reset(&mut port).map_err(|_| Fault::Boot)?;
        let mut boot = Boot::new();
        if read_lines(&mut port, 24, |line| Ok(boot.observe(line))).unwrap_or(false) {
            Ok(())
        } else {
            Err(Fault::Boot)
        }
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[derive(Default)]
    struct ProbeHost {
        touches: usize,
        hints: Vec<TouchHint>,
        cancel: bool,
    }
    impl Host for ProbeHost {
        fn emit(&mut self, e: Event) -> Result<()> {
            match e {
                Event::Touch => self.touches += 1,
                Event::TouchFeedback { hint } => self.hints.push(hint),
                _ => panic!("unexpected event during screen check"),
            }
            Ok(())
        }
        fn receive(&mut self) -> Result<crate::Request> {
            panic!("a physical tap never comes from the desktop")
        }
        fn poll_cancel(&mut self) -> Result<()> {
            if self.cancel {
                Err(Fault::Cancelled)
            } else {
                Ok(())
            }
        }
    }
    #[test]
    fn physical_touch_requires_ready_release_and_centered_tap() {
        let mut screen = ScreenCheck::default();
        let mut h = ProbeHost::default();
        for msg in [
            "AT2 TAP",
            "AT2 ARMED",
            "AT2 READY",
            "AT2 TAP",
            "AT2 LIFT",
            "AT2 ARMED",
            "AT2 ARMED",
            "AT1 TAP",
            "AT2 MISS",
            "AT2 TAP",
            "AT2 READY",
            "AT2 ARMED",
            "AT2 TAP!",
        ] {
            assert!(!screen.accept(msg.as_bytes(), &mut h).unwrap(), "{msg}");
        }
        assert_eq!(h.touches, 1);
        assert_eq!(
            h.hints,
            [TouchHint::Lift, TouchHint::Press, TouchHint::Miss]
        );
        assert!(screen.accept(b"AT2 TAP", &mut h).unwrap());
    }
    #[test]
    fn signal_loss_timeout_and_cancellation_fail_closed() {
        let mut screen = ScreenCheck::default();
        let mut h = ProbeHost::default();
        assert_eq!(screen.timeout(), Fault::Probe);
        for msg in ["AT2 READY", "AT2 ARMED", "AT2 SIGNAL", "AT2 TAP"] {
            assert!(!screen.accept(msg.as_bytes(), &mut h).unwrap());
        }
        assert_eq!(
            screen.accept(b"AT2 TIMEOUT", &mut h),
            Err(Fault::TouchSignal)
        );
        assert!(!screen.accept(b"AT2 ARMED", &mut h).unwrap());
        assert_eq!(screen.timeout(), Fault::TouchTimeout);
        h.cancel = true;
        assert_eq!(screen.accept(b"AT2 TAP", &mut h), Err(Fault::Cancelled));
    }
    #[test]
    fn reject_protected_and_unknown() {
        assert!(safe_chip(0, 0, 0, 0x1640ef).is_ok());
        for (a, b, c, d) in [
            (1 << 19, 0, 0, 0x1640ef),
            (1 << 20, 0, 0, 0x1640ef),
            (0, 0xf0000000, 0, 0x1640ef),
            (0, 0, 16, 0x1640ef),
            (0, 0, 32, 0x1640ef),
            (0, 0, 0, 0x1840ef),
            (0, 0, 0, 0x16ffff),
        ] {
            assert!(safe_chip(a, b, c, d).is_err());
        }
    }
    #[test]
    fn boot_requires_all_signals_in_same_boot() {
        let mut b = Boot::new();
        let version = b.release.clone();
        for l in [
            "update: mode=0 program=app0",
            "release=older",
            "ble: init ok,",
            "touch: graph memory=120",
            "update: mode=0 program=app1",
            &version,
            "update: mode=0 program=app0",
            &version,
            "touch: graph memory=14088",
        ] {
            assert!(!b.observe(l.as_bytes()))
        }
        assert!(b.observe(b"ble: init ok, heap=12000"));
    }
}
