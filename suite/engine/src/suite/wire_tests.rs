use super::*;
use crate::suite::tests::Sandbox;
struct Broken {
    demo: Demo,
    reads: usize,
    cut: bool,
    damage: bool,
    rollback: bool,
    cut_ota: bool,
    offsets: Vec<usize>,
}
impl Broken {
    fn new(lib: &Library) -> Self {
        Self {
            demo: Demo::new(lib).unwrap(),
            reads: 0,
            cut: false,
            damage: false,
            rollback: false,
            cut_ota: false,
            offsets: vec![],
        }
    }
}
impl Peer for Broken {
    fn request(&mut self, cmd: &str) -> Result<Value> {
        if cmd.contains(" READ ") {
            self.reads += 1;
            if self.cut && self.reads == 4 {
                return Err(E::Disconnected);
            }
            self.offsets
                .push(cmd.split(' ').next_back().unwrap().parse().unwrap())
        }
        if cmd.contains(" DATA ") && self.cut_ota && self.demo.image.len() >= 5 * CHUNK {
            return Err(E::Disconnected);
        }
        let mut v = self.demo.request(cmd)?;
        if cmd == "HEALTH" && self.rollback {
            v["rollback"] = json!(true)
        }
        if cmd.contains(" READ ") && self.damage && self.reads == 3 {
            v["data"] = json!(STANDARD.encode([0u8; CHUNK]))
        }
        Ok(v)
    }
}
#[test]
fn interrupted_usb_resumes_with_correct_offset_and_verifies_original() {
    let tmp = Sandbox::new();
    let lib = tmp.open();
    let mut peer = Broken::new(&lib);
    let d = info(&mut peer).unwrap();
    let files = contents(&lib, &mut peer, &d).unwrap();
    let e = &files[0];
    peer.cut = true;
    assert_eq!(
        download(&lib, &mut peer, &d, e, &mut |_, _| Ok(())),
        Err(E::Disconnected)
    );
    assert!(lib.list().unwrap().is_empty());
    drop(peer);
    drop(lib);
    let lib = tmp.open();
    let mut peer = Broken::new(&lib);
    download(&lib, &mut peer, &d, e, &mut |_, _| Ok(())).unwrap();
    assert_eq!(peer.offsets[0], 3 * CHUNK);
    let files = contents(&lib, &mut peer, &d).unwrap();
    assert!(files[0].saved && !files[1].saved);
    assert_eq!(lib.list().unwrap()[0].digest, hash(EXAMPLES[0]));
}
#[test]
fn corrupt_download_never_publishes_and_can_retry() {
    let tmp = Sandbox::new();
    let lib = tmp.open();
    let mut p = Broken::new(&lib);
    let d = info(&mut p).unwrap();
    let files = contents(&lib, &mut p, &d).unwrap();
    p.damage = true;
    assert_eq!(
        download(&lib, &mut p, &d, &files[1], &mut |_, _| Ok(())),
        Err(E::Verify)
    );
    assert!(lib.list().unwrap().is_empty());
    p.damage = false;
    p.offsets.clear();
    download(&lib, &mut p, &d, &files[1], &mut |_, _| Ok(())).unwrap();
    assert_eq!(p.offsets[0], 0)
}
#[test]
fn ota_interrupt_resume_and_trial_rollback_independent_of_card() {
    for slot in [0, 1] {
        for rollback in [true, false] {
            let tmp = Sandbox::new();
            let lib = tmp.open();
            let mut p = Broken::new(&lib);
            p.demo.device.slot = slot;
            p.demo.device.card = "missing".into();
            p.demo.device.catalogue = 123;
            let d = info(&mut p).unwrap();
            assert!(contents(&lib, &mut p, &d).unwrap().is_empty());
            p.cut_ota = true;
            assert_eq!(
                update(&mut p, &d, true, &mut |_, _| Ok(())).unwrap_err(),
                E::Disconnected
            );
            assert_eq!(p.demo.device.slot, slot);
            p.cut_ota = false;
            p.rollback = rollback;
            let mut resume = None;
            let r = update(&mut p, &d, true, &mut |n, _| {
                resume.get_or_insert(n);
                Ok(())
            });
            assert_eq!(resume, Some(5 * CHUNK));
            if rollback {
                assert_eq!(r.unwrap_err(), E::Rollback)
            } else {
                let updated = r.unwrap();
                assert_eq!(updated.slot, 1 - slot);
                assert_eq!(
                    update(&mut p, &updated, true, &mut |_, _| Ok(())).unwrap_err(),
                    E::Newer
                );
            }
        }
    }
}
#[test]
fn live_legacy_package_never_offered_as_desktop_trial() {
    let tmp = Sandbox::new();
    let lib = tmp.open();
    let mut p = Broken::new(&lib);
    let d = info(&mut p).unwrap();
    assert!(!compatible_release());
    assert_eq!(
        update(&mut p, &d, false, &mut |_, _| Ok(())).unwrap_err(),
        E::Unavailable
    );
    assert!(p.demo.image.is_empty());
    for session in [d.session.clone(), String::from("wrong")] {
        assert!(
            handle(
                &lib,
                &mut p,
                Action::Update {
                    demo: true,
                    session,
                    confirmed: true,
                    skip_import: false
                }
            )
            .is_err()
        );
        assert!(p.demo.image.is_empty());
    }
    p.demo.device.recording = true;
    assert_eq!(info(&mut p).unwrap_err(), E::Consent);
    p.demo.device.recording = false;
    p.demo.device.connected = true;
    assert_eq!(info(&mut p).unwrap_err(), E::Consent);
}
#[test]
fn settings_require_valid_pick_list_and_revision() {
    let tmp = Sandbox::new();
    let lib = tmp.open();
    let mut p = Demo::new(&lib).unwrap();
    let d = info(&mut p).unwrap();
    let mut c = d.settings.clone().unwrap();
    c.mode = 2;
    c.layout[1] = 3;
    c.interval = 100;
    assert!(!c.valid());
    c.picks = vec![0, 0];
    assert!(!c.valid());
    c.picks = vec![0, 6, 17, 66];
    c.units = 0;
    let got = settings(&mut p, &d, &c).unwrap();
    assert_eq!(got.settings.as_ref().unwrap().units, 0);
    assert_eq!(settings(&mut p, &got, &c).unwrap_err(), E::Settings);
}
#[test]
fn serial_packet_requires_crc_and_matching_request_id() {
    let prefix = "@AS1 abcdef0123456789 ";
    let msg = format!(r#"{prefix}{{"ok":true}}"#);
    let wire = format!("{msg} *{:08x}\n", crc32fast::hash(msg.as_bytes()));
    assert!(parse(&wire, prefix).unwrap()["ok"] == true);
    assert_eq!(
        parse(&wire.replace("true", "false"), prefix),
        Err(E::Verify)
    );
    assert_eq!(parse(&wire, "@AS1 abcdef0123456790 "), Err(E::Changed));
}

#[test]
fn one_bad_drive_does_not_block_import_and_local_corruption_is_detected() {
    let tmp = Sandbox::new();
    let lib = tmp.open();
    let mut p = Broken::new(&lib);
    let d = info(&mut p).unwrap();
    p.damage = true;
    let download = || Action::Download {
        demo: true,
        session: d.session.clone(),
    };
    let r = handle(&lib, &mut p, download()).unwrap();
    assert_eq!(r["skipped"], 1);
    assert_eq!(r["imported"], 1);
    let saved = lib.list().unwrap();
    assert_eq!(saved.len(), 1);
    assert_eq!(saved[0].digest, hash(EXAMPLES[1]));
    p.damage = false;
    let r = handle(&lib, &mut p, download()).unwrap();
    assert_eq!(r["skipped"], 0);
    assert_eq!(r["imported"], 1);
    let original = lib.root.join(&saved[0].digest).join("original.aod");
    let mut b = fs::read(&original).unwrap();
    b[400] ^= 1;
    fs::write(original, b).unwrap();
    let listed = contents(&lib, &mut p, &d).unwrap();
    assert!(listed[0].saved && !listed[1].saved);
}
#[test]
fn unreadable_card_needs_explicit_skip_and_no_card_needs_no_import() {
    for card in ["error", "missing"] {
        let tmp = Sandbox::new();
        let lib = tmp.open();
        let mut peer = Demo::new(&lib).unwrap();
        peer.device.card = card.into();
        let session = peer.device.session.clone();
        let op = |skip_import| Action::Update {
            demo: true,
            session: session.clone(),
            confirmed: true,
            skip_import,
        };
        if card == "error" {
            assert_eq!(handle(&lib, &mut peer, op(false)), Err(E::Consent));
            assert!(peer.image.is_empty());
        }
        let r = handle(&lib, &mut peer, op(card == "error")).unwrap();
        assert_eq!(r["updated"], true);
    }
}
