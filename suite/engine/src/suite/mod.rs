//! Normal desktop operations. No ROM loader, reset pins, arbitrary bytes or vehicle commands.
mod library;
mod recording;
mod wire;
use crate::release::VERSION;
use serde::{Deserialize, Serialize};
use serde_json::{Value, json};
use std::{
    io::{self, BufRead, Read, Write},
    path::PathBuf,
};

#[derive(Debug, Clone, Copy, Serialize, PartialEq, Eq)]
#[serde(rename_all = "snake_case")]
enum E {
    Invalid,
    Catalogue,
    Conflict,
    Verify,
    Storage,
    Busy,
    Device,
    Consent,
    Disconnected,
    Changed,
    Unavailable,
    Newer,
    Update,
    Rollback,
    Package,
    Settings,
}
impl From<io::Error> for E {
    fn from(_: io::Error) -> Self {
        Self::Storage
    }
}
type Result<T> = std::result::Result<T, E>;

#[derive(Deserialize)]
#[serde(tag = "op", rename_all = "snake_case", deny_unknown_fields)]
enum Action {
    List,
    Examples,
    ResetDemo,
    Import {
        path: PathBuf,
    },
    Review {
        key: String,
    },
    Device {
        demo: bool,
    },
    Download {
        demo: bool,
        session: String,
    },
    Settings {
        demo: bool,
        session: String,
        config: wire::Settings,
    },
    Update {
        demo: bool,
        session: String,
        confirmed: bool,
        skip_import: bool,
    },
}
fn dispatch(root: PathBuf, action: Action) -> Result<Value> {
    let lib = library::Library::open(root)?;
    match action {
        Action::ResetDemo => {
            let path = lib.root.join(".demo.json");
            if path.try_exists()? {
                std::fs::remove_file(path)?;
            }
            let mut peer = wire::Demo::new(&lib)?;
            wire::handle(&lib, &mut peer, Action::Device { demo: true })
        }
        Action::List | Action::Examples => {
            if matches!(action, Action::Examples) {
                lib.examples()?;
            }
            Ok(json!({"list":lib.list()?,"version":VERSION,"usbReady":wire::compatible_release()}))
        }
        Action::Import { path } => {
            let (m, new) = lib.ingest(&path)?;
            Ok(json!({"imported":usize::from(new),"key":m.digest}))
        }
        Action::Review { key } => Ok(json!({"drive":lib.load(&key)?})),
        Action::Device { demo }
        | Action::Download { demo, .. }
        | Action::Settings { demo, .. }
        | Action::Update { demo, .. } => {
            let mut peer: Box<dyn wire::Peer> = if demo {
                Box::new(wire::Demo::new(&lib)?)
            } else {
                return Err(E::Unavailable);
            };
            wire::handle(&lib, &mut *peer, action)
        }
    }
}
fn send(value: Value) -> Result<()> {
    let mut out = io::stdout().lock();
    serde_json::to_writer(&mut out, &value).map_err(|_| E::Storage)?;
    out.write_all(b"\n")?;
    out.flush()?;
    Ok(())
}
pub fn main(root: PathBuf) -> bool {
    let mut line = vec![];
    let result = io::stdin()
        .lock()
        .take(16385)
        .read_until(b'\n', &mut line)
        .map_err(|_| E::Invalid)
        .and_then(|n| {
            if n > 16384 || !line.ends_with(b"\n") {
                return Err(E::Invalid);
            }
            dispatch(root, serde_json::from_slice(&line).map_err(|_| E::Invalid)?)
        });
    match result {
        Ok(v) => send(v).is_ok(),
        Err(e) => {
            let _ = send(json!({"error":e}));
            false
        }
    }
}
#[cfg(test)]
mod tests;
