use super::{library::*, recording, *};
use std::{fs, path::PathBuf};

pub(crate) struct Sandbox(pub PathBuf);
impl Sandbox {
    pub fn new() -> Self {
        Self(std::env::temp_dir().join(format!("audobd-tests-{}", crate::token().unwrap())))
    }
    pub fn open(&self) -> Library {
        Library::open(self.0.clone()).unwrap()
    }
}
impl Drop for Sandbox {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}

#[test]
fn card_power_loss_and_broken_checksum_recover_only_complete_blocks() {
    let bytes = EXAMPLES[0];
    let good = recording::card(bytes).unwrap();
    assert!(!good.meta.incomplete);
    assert_eq!(good.meta.gaps, 1);
    assert_eq!(good.meta.lost, 50);
    assert_eq!(good.breaks, [92000]);
    for len in [0, 63, 64, 70, 95] {
        assert!(recording::card(&bytes[..len]).is_err())
    }
    for n in [2500, 3890, 15342, bytes.len() - 4] {
        let partial = recording::card(&bytes[..n]).unwrap();
        assert!(partial.meta.incomplete);
        assert!(partial.meta.frames <= good.meta.frames);
    }
    let mut broken = bytes.to_vec();
    broken[3800] ^= 1;
    let prefix = recording::card(&broken).unwrap();
    assert!(prefix.meta.incomplete && prefix.meta.frames < good.meta.frames);
    broken[8] ^= 1;
    assert!(recording::card(&broken).is_err());
}
#[test]
fn private_library_verifies_reopened_original_and_rejects_conflicting_ids() {
    let tmp = Sandbox::new();
    let lib = tmp.open();
    lib.examples().unwrap();
    lib.examples().unwrap();
    let list = lib.list().unwrap();
    assert_eq!(list.len(), 2);
    let data = EXAMPLES[0];
    let id = hex::encode(&data[8..24]);
    assert_eq!(
        lib.ingest_card(data[..5000].to_vec(), &id).unwrap_err(),
        E::Conflict
    );
    assert!(lib.load("../../not-a-key").is_err());
    let key = list[0].digest.clone();
    drop(lib);
    let lib = tmp.open();
    assert_eq!(lib.load(&key).unwrap().meta.id, list[0].id);
    fs::write(tmp.0.join(&key).join("original.aod"), b"corrupt").unwrap();
    assert_eq!(lib.load(&key).unwrap_err(), E::Verify);
}
#[test]
fn csv_distinguishes_absolute_pressure_from_relative_boost() {
    let csv = "utc_ms,boot,sequence,signal_id,signal,unit,value,quality,drive_id,catalogue_hash\n\
 1000,1,1,17,boost_actual_a,kPa,167,0,aa,3192949914\n\
 1100,1,2,31,baro_pressure,kPa,98,0,aa,3192949914\n\
 1200,1,3,17,boost_actual_a,kPa,170,0,aa,3192949914\n\
 1250,1,4,17,boost_actual_a,kPa,220,5,aa,3192949914\n\
 1300,1,5,17,boost_actual_a,kPa,132,0,aa,3192949914\n\
 67000,1,6,17,boost_actual_a,kPa,180,0,aa,3192949914\n";
    let d = recording::csv_export(csv.as_bytes()).unwrap();
    assert_eq!(d.series[1], vec![(200, 72.0, true), (300, 34.0, true)]);
    assert_eq!(d.meta.peaks[4], Some(180.0));
    assert_eq!(d.series[4].len(), 4);
    for bad in [
        csv.replace("kPa", "psi"),
        csv.replace("3192949914", "1"),
        csv.replace("boost_actual_a", "engine_speed"),
    ] {
        assert_eq!(
            recording::csv_export(bad.as_bytes()).unwrap_err(),
            E::Catalogue
        )
    }
}
#[test]
fn journal_offline_overlay_uses_original_frame_and_ignores_route() {
    let mut names = vec![json!({}); 45];
    for (id, name, u) in [
        (0, "engine_speed", "rpm"),
        (6, "pedal_d", "%"),
        (17, "boost_actual_a", "kPa"),
        (31, "baro_pressure", "kPa"),
    ] {
        names[id] = json!({"name":name,"unit":u})
    }
    let cat = json!({"catalogue_hash":472126319,"signals":names}).to_string();
    let m = json!({"catalogueHash":472126319,"status":"saved","id":"unique"}).to_string();
    let frame = |seq: u32, v: f32| {
        json!({"type":"frame","boot":5,"t":seq*100,"seq":seq,"samples":[{"id":0,"v":v,"q":0}]})
            .to_string()
    };
    let main = format!(
        "{}\n{}\n{}\n{{",
        frame(1, 800.0),
        json!({"type":"location","t":123}),
        frame(3, 900.0)
    );
    let offline = format!("{}\n{}\n", frame(1, 5000.0), frame(2, 850.0));
    let good = recording::journal(
        main.as_bytes(),
        offline.as_bytes(),
        m.as_bytes(),
        cat.as_bytes(),
    )
    .unwrap();
    assert_eq!(good.meta.frames, 3);
    assert_eq!(good.meta.peaks[0], Some(900.0));
    assert!(good.meta.incomplete);
    assert_eq!(good.meta.gaps, 0);
}
#[test]
fn suite_request_cannot_accept_an_image_or_override_a_port() {
    for s in [
        r#"{"op":"device","demo":false,"port":"/dev/a"}"#,
        r#"{"op":"update","demo":false,"session":"x","confirmed":true,"skip_import":true,"path":"/tmp/image"}"#,
        r#"{"op":"erase"}"#,
    ] {
        assert!(serde_json::from_str::<Action>(s).is_err())
    }
}
