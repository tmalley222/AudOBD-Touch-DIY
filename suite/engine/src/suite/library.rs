use super::{
    E, Result,
    recording::{self, Drive, LIMIT, Meta},
};
use crate::release::hash;
use sha2::{Digest, Sha256};
use std::{
    fs::{self, File},
    io::{Read, Write},
    path::{Path, PathBuf},
};

pub const EXAMPLES: [&[u8]; 2] = [
    include_bytes!("../../../examples/Example-1.aod"),
    include_bytes!("../../../examples/Example-2.aod"),
];
type Files = Vec<(&'static str, Vec<u8>)>;

pub fn key(s: &str, len: usize) -> bool {
    s.len() == len
        && s.bytes()
            .all(|c| c.is_ascii_digit() || (b'a'..=b'f').contains(&c))
}
pub fn safe_read(p: &Path, limit: usize) -> Result<Vec<u8>> {
    let meta = fs::symlink_metadata(p)?;
    if !meta.is_file() || meta.len() > limit as u64 {
        return Err(E::Invalid);
    }
    let mut buf = vec![];
    File::open(p)?
        .take(limit as u64 + 1)
        .read_to_end(&mut buf)?;
    if buf.len() != meta.len() as usize {
        return Err(E::Invalid);
    }
    Ok(buf)
}
fn private_dir(path: &Path) -> Result<()> {
    let mut builder = fs::DirBuilder::new();
    #[cfg(unix)]
    {
        use std::os::unix::fs::DirBuilderExt;
        builder.mode(0o700);
    }
    builder.recursive(true).create(path)?;
    if !fs::symlink_metadata(path)?.is_dir() {
        return Err(E::Invalid);
    }
    Ok(())
}
fn save(p: &Path, data: &[u8]) -> Result<()> {
    let mut f = File::create_new(p)?;
    f.write_all(data)?;
    f.sync_all()?;
    if safe_read(p, data.len())? != data {
        return Err(E::Verify);
    }
    Ok(())
}
fn sources(p: &Path) -> Result<Files> {
    if p.is_dir() {
        if !fs::symlink_metadata(p)?.is_dir() {
            return Err(E::Invalid);
        }
        let mut a = vec![];
        for name in [
            "recording.jsonl",
            "drive.json",
            "catalogue.json",
            "offline.jsonl",
        ] {
            let path = p.join(name);
            if name == "offline.jsonl" && !path.exists() {
                continue;
            }
            a.push((
                name,
                safe_read(
                    &path,
                    if name.ends_with("jsonl") {
                        LIMIT
                    } else {
                        2 * 1024 * 1024
                    },
                )?,
            ));
        }
        return Ok(a);
    }
    let ext = p
        .extension()
        .and_then(|x| x.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    match ext.as_str() {
        "aod" => Ok(vec![("original.aod", safe_read(p, LIMIT)?)]),
        "csv" => Ok(vec![("original.csv", safe_read(p, LIMIT)?)]),
        "jsonl" if p.file_name().is_some_and(|n| n == "recording.jsonl") => {
            sources(p.parent().ok_or(E::Invalid)?)
        }
        _ => Err(E::Invalid),
    }
}
fn digest(files: &Files) -> String {
    if files.len() == 1 {
        return hash(&files[0].1);
    }
    let mut h = Sha256::new();
    for (name, data) in files {
        h.update(name);
        h.update((data.len() as u64).to_le_bytes());
        h.update(data)
    }
    hex::encode(h.finalize())
}
fn decode(files: &Files) -> Result<Drive> {
    let mut drive = match files[0].0 {
        "original.aod" => recording::card(&files[0].1)?,
        "original.csv" => recording::csv_export(&files[0].1)?,
        _ => recording::journal(
            &files[0].1,
            files.get(3).map_or(&[], |x| &x.1),
            &files[1].1,
            &files[2].1,
        )?,
    };
    drive.meta.digest = digest(files);
    if EXAMPLES.iter().any(|b| hash(b) == drive.meta.digest) {
        drive.meta.kind = "Example".into()
    }
    Ok(drive)
}
pub struct Library {
    pub root: PathBuf,
    _lock: File,
}
impl Library {
    pub fn open(path: PathBuf) -> Result<Self> {
        if !path.is_absolute() {
            return Err(E::Invalid);
        }
        private_dir(&path)?;
        let lock = File::options()
            .create(true)
            .truncate(false)
            .read(true)
            .write(true)
            .open(path.join(".lock"))?;
        lock.try_lock().map_err(|_| E::Busy)?;
        Ok(Self {
            root: path,
            _lock: lock,
        })
    }
    pub fn list(&self) -> Result<Vec<Meta>> {
        let mut out = vec![];
        for entry in fs::read_dir(&self.root)? {
            let entry = entry?;
            let k = entry.file_name();
            if !entry.file_type()?.is_dir() || !key(&k.to_string_lossy(), 64) {
                continue;
            }
            if let Ok(raw) = safe_read(&entry.path().join("summary.json"), 8192)
                && let Ok(meta) = serde_json::from_slice::<Meta>(&raw)
                && meta.digest == k.to_string_lossy()
            {
                out.push(meta)
            }
        }
        out.sort_by(|a, b| {
            b.started
                .partial_cmp(&a.started)
                .unwrap_or(std::cmp::Ordering::Equal)
                .then(b.number.cmp(&a.number))
                .then(a.id.cmp(&b.id))
        });
        Ok(out)
    }
    pub fn load(&self, k: &str) -> Result<Drive> {
        if !key(k, 64) {
            return Err(E::Invalid);
        }
        let folder = self.root.join(k);
        if !fs::symlink_metadata(&folder)?.is_dir() {
            return Err(E::Invalid);
        }
        let path = ["original.aod", "original.csv"]
            .iter()
            .map(|name| folder.join(name))
            .find(|p| p.exists())
            .unwrap_or(folder);
        let data = sources(&path)?;
        if digest(&data) != k {
            return Err(E::Verify);
        }
        decode(&data)
    }
    pub fn ingest(&self, path: &Path) -> Result<(Meta, bool)> {
        self.commit(sources(path)?, None)
    }
    pub fn ingest_card(&self, bytes: Vec<u8>, id: &str) -> Result<(Meta, bool)> {
        self.commit(vec![("original.aod", bytes)], Some(id))
    }
    pub fn examples(&self) -> Result<()> {
        for bytes in EXAMPLES {
            self.commit(vec![("original.aod", bytes.to_vec())], None)?;
        }
        Ok(())
    }
    fn commit(&self, files: Files, id: Option<&str>) -> Result<(Meta, bool)> {
        let k = digest(&files);
        let folder = self.root.join(&k);
        if folder.exists() {
            let m = self.load(&k)?.meta;
            if id.is_some_and(|s| s != m.id) {
                return Err(E::Conflict);
            }
            return Ok((m, false));
        }
        let meta = decode(&files)?.meta;
        if id.is_some_and(|s| s != meta.id) || self.list()?.iter().any(|m| m.id == meta.id) {
            return Err(E::Conflict);
        }
        let temp = self.root.join(format!(
            ".staging-{}",
            crate::token().map_err(|_| E::Storage)?
        ));
        private_dir(&temp)?;
        let result = (|| {
            for (name, data) in files {
                save(&temp.join(name), &data)?
            }
            save(
                &temp.join("summary.json"),
                &serde_json::to_vec(&meta).map_err(|_| E::Invalid)?,
            )?;
            fs::rename(&temp, &folder)?;
            Ok((meta, true))
        })();
        if result.is_err() {
            let _ = fs::remove_dir_all(temp);
        }
        result
    }
}
