use super::*;
#[derive(Default)]
struct FakeHost {
    events: Vec<Event>,
    reject: bool,
    wrong_hash: bool,
    wrong_token: bool,
    fail_save: bool,
    lose_ui: bool,
    snapshot: Vec<u8>,
}
impl Host for FakeHost {
    fn emit(&mut self, event: Event) -> Result<()> {
        if self.lose_ui
            && matches!(
                &event,
                Event::Progress {
                    stage: "verify" | "boot",
                    ..
                } | Event::Complete { .. }
            )
        {
            return Err(Fault::Protocol);
        }
        if let Event::Block { data, index } = &event {
            assert_eq!(index * CHUNK, self.snapshot.len());
            self.snapshot.extend(STANDARD.decode(data).unwrap());
        } else {
            self.events.push(event);
        }
        Ok(())
    }
    fn receive(&mut self) -> Result<Request> {
        match self.events.last().unwrap() {
            Event::Ready { .. } if self.reject => Ok(Request::Cancel),
            Event::Ready { token, .. } => Ok(Request::Install {
                token: if self.wrong_token {
                    "invalid".into()
                } else {
                    token.clone()
                },
            }),
            Event::Seal { .. } if self.fail_save => Err(Fault::Backup),
            Event::Seal { digest, token } => {
                assert_eq!(self.snapshot.len(), SIZE);
                assert_eq!(*digest, hash(&self.snapshot));
                Ok(Request::Saved {
                    token: token.clone(),
                    digest: if self.wrong_hash {
                        "wrong".into()
                    } else {
                        digest.clone()
                    },
                })
            }
            _ => Err(Fault::Protocol),
        }
    }
}
struct FakeDevice {
    bytes: Vec<u8>,
    swapped: bool,
    short: bool,
    writes: usize,
    read_count: usize,
    corrupt: bool,
    damage_settings: bool,
    no_boot: bool,
    booted: bool,
    drop_after: Option<usize>,
}
impl Default for FakeDevice {
    fn default() -> Self {
        Self {
            bytes: vec![255; SIZE],
            swapped: false,
            short: false,
            writes: 0,
            read_count: 0,
            corrupt: false,
            damage_settings: false,
            no_boot: false,
            booted: false,
            drop_after: None,
        }
    }
}
impl Device for FakeDevice {
    fn test(&mut self, _: &mut dyn Host) -> Result<Identity> {
        Ok(Simulation::identity())
    }
    fn reconnect(&mut self) -> Result<Identity> {
        if self.swapped {
            Ok(Identity {
                mac: "02:00:00:00:de:02".into(),
            })
        } else {
            Ok(Simulation::identity())
        }
    }
    fn read(&mut self, a: usize, n: usize) -> Result<Vec<u8>> {
        self.read_count += 1;
        Ok(self.bytes[a..a + n - usize::from(self.short)].to_vec())
    }
    fn write(&mut self, segments: &[Segment], _: &mut dyn Host) -> Result<()> {
        self.writes += 1;
        for (i, seg) in segments.iter().enumerate() {
            self.bytes[seg.start..seg.end()].copy_from_slice(&seg.bytes);
            if self.drop_after == Some(i) {
                return Err(Fault::Write);
            }
        }
        if self.corrupt {
            self.bytes[0x10010] ^= 1
        }
        if self.damage_settings {
            self.bytes[0x9001] ^= 1
        }
        Ok(())
    }
    fn boot(&mut self) -> Result<()> {
        self.booted = true;
        if self.no_boot {
            Err(Fault::Boot)
        } else {
            Ok(())
        }
    }
}
#[test]
fn rejects_bad_requests_and_arbitrary_commands() {
    for line in [
        r#"{"op":"install","token":"stale","offset":12}"#,
        r#"{"op":"erase"}"#,
        r#"{"op":"check","port":"x","firmware":"/tmp/x"}"#,
    ] {
        assert!(serde_json::from_str::<Request>(line).is_err())
    }
    assert_eq!(
        run(
            Request::Install {
                token: String::new()
            },
            &mut FakeHost::default()
        ),
        Err(Fault::Protocol)
    );
}
#[test]
fn cannot_write_without_both_confirmations() {
    for mut h in [
        FakeHost {
            reject: true,
            ..Default::default()
        },
        FakeHost {
            wrong_token: true,
            ..Default::default()
        },
        FakeHost {
            wrong_hash: true,
            ..Default::default()
        },
        FakeHost {
            fail_save: true,
            ..Default::default()
        },
    ] {
        let mut d = FakeDevice::default();
        assert!(install(&mut d, false, &mut h).is_err());
        assert_eq!(d.writes, 0);
        if h.reject || h.wrong_token {
            assert_eq!(d.read_count, 0)
        }
    }
}
#[test]
fn port_swap_and_short_read_are_fatal() {
    let mut d = FakeDevice {
        swapped: true,
        ..Default::default()
    };
    assert_eq!(
        install(&mut d, false, &mut FakeHost::default()),
        Err(Fault::Different)
    );
    assert_eq!(d.read_count, 0);
    d.swapped = false;
    d.short = true;
    assert_eq!(
        install(&mut d, false, &mut FakeHost::default()),
        Err(Fault::Backup)
    );
    assert_eq!(d.writes, 0);
}
#[test]
fn rejects_corruption_and_failed_restart() {
    for mode in 0..3 {
        let mut d = FakeDevice {
            corrupt: mode == 0,
            damage_settings: mode == 1,
            no_boot: mode == 2,
            ..Default::default()
        };
        let mut h = FakeHost::default();
        let error = if mode == 2 {
            Fault::Boot
        } else {
            Fault::Verify
        };
        assert_eq!(install(&mut d, false, &mut h), Err(error));
        assert!(!h.events.iter().any(|e| matches!(e, Event::Complete { .. })));
    }
}
#[test]
fn recovery_at_each_write_boundary_and_repeat_install() {
    for n in 0..5 {
        let mut d = FakeDevice {
            drop_after: Some(n),
            ..Default::default()
        };
        assert_eq!(
            install(&mut d, false, &mut FakeHost::default()),
            Err(Fault::Write)
        );
        d.drop_after = None;
        install(&mut d, false, &mut FakeHost::default()).unwrap();
        let before = d.writes;
        let mut h = FakeHost::default();
        install(&mut d, false, &mut h).unwrap();
        assert!(matches!(
            h.events.last(),
            Some(Event::Complete {
                changed: false,
                demo: false,
                ..
            })
        ));
        assert_eq!(before, d.writes);
    }
}

#[test]
fn loss_of_ui_after_write_does_not_skip_checks_or_restart() {
    for corrupt in [false, true] {
        let mut h = FakeHost {
            lose_ui: true,
            ..Default::default()
        };
        let mut d = FakeDevice {
            corrupt,
            ..Default::default()
        };
        let err = install(&mut d, false, &mut h).unwrap_err();
        assert_eq!(d.writes, 1);
        assert!(d.read_count > SIZE / CHUNK);
        assert_eq!(d.booted, !corrupt);
        assert_eq!(
            err,
            if corrupt {
                Fault::Verify
            } else {
                Fault::Protocol
            }
        );
    }
}
