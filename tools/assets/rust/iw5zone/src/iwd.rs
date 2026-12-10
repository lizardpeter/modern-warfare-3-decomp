//! The game's archives (main\*.iwd, zip files) as the file system searches them: a port of tools/assets/iwd.py,
//! whose docstring has the rules (FS_AddIwdFilesForGameDirectory, multiplayer 140302670, single player 1402B7150):
//! the non-localized archives are searched first, the last in the game's sort first, then the localized ones of the
//! game's language the same way. Names match without regard to case or slash direction.

use std::collections::HashMap;
use std::path::PathBuf;

pub const MAX_IWD: u32 = 37;

/// Where the archives' bytes come from: a folder, or anything else that can read byte ranges (an HTTP client in an
/// importer; the CLI uses curl).
pub trait Source {
    /// The archive names under main/ (only used when none are given).
    fn list(&self) -> Vec<String>;
    fn size(&self, rel: &str) -> Result<u64, String>;
    /// Bytes start..end (exclusive) of main/<rel>.
    fn read(&self, rel: &str, start: u64, end: u64) -> Result<Vec<u8>, String>;
}

pub struct Folder(pub PathBuf);

impl Source for Folder {
    fn list(&self) -> Vec<String> {
        std::fs::read_dir(self.0.join("main")).map(|d| d.filter_map(|e| e.ok())
            .map(|e| e.file_name().to_string_lossy().to_string()).filter(|n| n.to_lowercase().ends_with(".iwd")).collect())
            .unwrap_or_default()
    }
    fn size(&self, rel: &str) -> Result<u64, String> {
        std::fs::metadata(self.0.join("main").join(rel)).map(|m| m.len()).map_err(|e| format!("{rel}: {e}"))
    }
    fn read(&self, rel: &str, start: u64, end: u64) -> Result<Vec<u8>, String> {
        use std::io::{Read, Seek, SeekFrom};
        let mut f = std::fs::File::open(self.0.join("main").join(rel)).map_err(|e| format!("{rel}: {e}"))?;
        f.seek(SeekFrom::Start(start)).map_err(|e| e.to_string())?;
        let mut buf = vec![0; (end - start) as usize];
        f.read_exact(&mut buf).map_err(|e| format!("{rel}: {e}"))?;
        Ok(buf)
    }
}

/// The 15 languages the game knows (the table at 140569100 / 140508710), and multiplayer's highest localized
/// archive number for each (1404B62F8).
pub const LANGUAGES: [&str; 15] = ["english", "french", "german", "italian", "spanish", "british", "russian", "polish",
    "korean", "taiwanese", "japanese", "chinese", "thai", "leet", "czech"];
pub const MP_LOCALIZED_MAX: [u32; 15] = [11, 12, 12, 12, 12, 12, 12, 11, 12, 12, 12, 12, 12, 12, 12];

fn is_localized(n: &str) -> bool {
    n.len() >= 10 && n[..10].eq_ignore_ascii_case("localized_")
}

/// The letters after "localized_" (1403067E0 / 1402BAA50), lower-case.
fn language_of(n: &str) -> String {
    n[10..].chars().take_while(|c| c.is_ascii_alphabetic()).collect::<String>().to_lowercase()
}

/// Two digits then ".iwd" after `prefix` (case-insensitive): the number.
fn numbered(n: &str, prefix: &str) -> Option<u32> {
    let l = n.to_lowercase();
    let d = l.strip_prefix(prefix)?.strip_suffix(".iwd")?;
    (d.len() == 2 && d.bytes().all(|b| b.is_ascii_digit())).then(|| d.parse().unwrap())
}

/// The archives multiplayer searches, highest priority first (iwd.py `search_order`).
pub fn search_order(names: &[String], language: &str) -> Vec<String> {
    search_order_build(names, language, "iw5mp_ship")
}

/// The archives a build searches, highest priority first (iwd.py `search_order`).
pub fn search_order_build(names: &[String], language: &str, build: &str) -> Vec<String> {
    let key = |n: &String| {
        let loc = is_localized(n);
        let blank = if loc { format!("{}{}", " ".repeat(10), &n[10..]) } else { n.clone() };
        (!loc, loc && language_of(n) != "english", blank.to_uppercase().replace(['\\', ':'], "/"))
    };
    let mut sorted: Vec<&String> = names.iter().collect();
    sorted.sort_by_key(|n| key(n));
    let mut loaded: Vec<(bool, String)> = Vec::new();
    for n in sorted {
        if is_localized(n) {
            let lang = language_of(n);
            let Some(k) = LANGUAGES.iter().position(|&l| l == lang) else { continue };
            if build == "iw5mp_ship"
                && !numbered(n, &format!("localized_{lang}_iw")).is_some_and(|d| d <= MP_LOCALIZED_MAX[k])
            {
                continue;
            }
            if lang == language {
                loaded.push((true, n.clone()));
            }
        } else if build != "iw5mp_ship" || numbered(n, "iw_").is_some_and(|d| d < MAX_IWD) {
            loaded.push((false, n.clone()));
        }
    }
    let mut out: Vec<String> = loaded.iter().rev().filter(|(l, _)| !l).map(|(_, n)| n.clone()).collect();
    out.extend(loaded.iter().rev().filter(|(l, _)| *l).map(|(_, n)| n.clone()));
    out
}

#[derive(Clone)]
pub struct Entry {
    pub iwd: String,
    pub method: u16,
    pub crc: u32,
    pub csize: u64,
    pub usize: u64,
    pub offset: u64,
}

pub struct Iwd<S: Source> {
    pub src: S,
    pub files: HashMap<String, Entry>,
}

fn u16le(b: &[u8], o: usize) -> u16 {
    u16::from_le_bytes(b[o..o + 2].try_into().unwrap())
}
fn u32le(b: &[u8], o: usize) -> u32 {
    u32::from_le_bytes(b[o..o + 4].try_into().unwrap())
}

impl<S: Source> Iwd<S> {
    /// Index the archives (`archives`: the main/ names to use; None: every one the source lists).
    pub fn new(src: S, archives: Option<Vec<String>>, language: &str) -> Result<Self, String> {
        Self::new_build(src, archives, language, "iw5mp_ship")
    }

    /// As `new`, with a build's rules for which archives load and in what order (iwd.py `search_order`).
    pub fn new_build(src: S, archives: Option<Vec<String>>, language: &str, build: &str) -> Result<Self, String> {
        let names = archives.unwrap_or_else(|| src.list());
        let mut files = HashMap::new();
        for name in search_order_build(&names, language, build).into_iter().rev() {
            let size = src.size(&name)?;
            let tail_start = size.saturating_sub(65557);
            let tail = src.read(&name, tail_start, size)?;
            let i = tail.windows(4).rposition(|w| w == b"PK\x05\x06").ok_or(format!("{name}: no end of central directory"))?;
            let count = u16le(&tail, i + 10) as usize;
            let (cd_size, cd_off) = (u32le(&tail, i + 12) as u64, u32le(&tail, i + 16) as u64);
            let cd = src.read(&name, cd_off, cd_off + cd_size)?;
            let mut p = 0;
            for _ in 0..count {
                let (nl, el, cl) = (u16le(&cd, p + 28) as usize, u16le(&cd, p + 30) as usize, u16le(&cd, p + 32) as usize);
                let path: String = cd[p + 46..p + 46 + nl].iter().map(|&c| c as char).collect();
                let path = path.replace('\\', "/").to_lowercase();
                if !path.ends_with('/') {
                    files.insert(path, Entry {
                        iwd: name.clone(), method: u16le(&cd, p + 10), crc: u32le(&cd, p + 16),
                        csize: u32le(&cd, p + 20) as u64, usize: u32le(&cd, p + 24) as u64, offset: u32le(&cd, p + 42) as u64,
                    });
                }
                p += 46 + nl + el + cl;
            }
        }
        Ok(Iwd { src, files })
    }

    /// The file's bytes, or None when no archive has it (checks size and CRC, as iwd.py does).
    pub fn read(&self, path: &str) -> Result<Option<Vec<u8>>, String> {
        let Some(e) = self.files.get(&path.replace('\\', "/").to_lowercase()) else { return Ok(None) };
        let head = self.src.read(&e.iwd, e.offset, e.offset + 30)?;
        if &head[..4] != b"PK\x03\x04" {
            return Err(format!("{}: no local header for {path}", e.iwd));
        }
        let start = e.offset + 30 + u16le(&head, 26) as u64 + u16le(&head, 28) as u64;
        let raw = if e.csize > 0 { self.src.read(&e.iwd, start, start + e.csize)? } else { vec![] };
        let data = match e.method {
            0 => raw,
            8 => miniz_oxide::inflate::decompress_to_vec(&raw).map_err(|err| format!("{path}: {err:?}"))?,
            m => return Err(format!("{path}: compression method {m}")),
        };
        if data.len() as u64 != e.usize || crc32(&data) != e.crc {
            return Err(format!("{path}: size or CRC differs from the archive's directory"));
        }
        Ok(Some(data))
    }
}

pub fn crc32(data: &[u8]) -> u32 {
    let mut table = [0u32; 256];
    for (i, t) in table.iter_mut().enumerate() {
        let mut c = i as u32;
        for _ in 0..8 {
            c = if c & 1 != 0 { 0xEDB88320 ^ (c >> 1) } else { c >> 1 };
        }
        *t = c;
    }
    !data.iter().fold(!0u32, |c, &b| table[((c ^ b as u32) & 0xFF) as usize] ^ (c >> 8))
}
