//! Sounds, string tables, raw files, script files, localized strings and the calling card tables: ports of
//! tools/assets/sound.py, stringtable.py, rawdata.py and cards.py, value for value (tests/assets/readers_check.py
//! compares them). docs/assets/sounds.md and cards.md have the rules.

use crate::reader::{ints, opt_str, sid};
use crate::view::{Value, View, field};

/// A loaded sound (sound.py `loaded`): the WAVEFORMATEX fields and the samples.
pub struct Loaded {
    pub name: String,
    pub fields: Vec<(&'static str, i128)>,
    pub data: Vec<u8>,
}

const WAVE_FIELDS: [&str; 7] = ["wFormatTag", "nChannels", "nSamplesPerSec", "nAvgBytesPerSec", "nBlockAlign",
                                "wBitsPerSample", "dataLen"];

pub fn loaded(v: &mut View, h: u64) -> Loaded {
    let fields: Vec<(&'static str, i128)> = WAVE_FIELDS.iter().map(|&k| (k, v.u("LoadedSound", k, h))).collect();
    let np = v.u("LoadedSound", "name", h) as u64;
    let name = v.cstr(np);
    let p = v.u("LoadedSound", "data", h) as u64;
    let n = fields[6].1 as usize;
    let data = if p != 0 && n > 0 { v.rd(p, n) } else { vec![] };
    Loaded { name, fields, data }
}

/// The samples in a RIFF WAVE file (sound.py `to_wav`).
pub fn to_wav(s: &Loaded) -> Vec<u8> {
    let f = |k: usize| s.fields[k].1;
    let mut fmt = Vec::new();
    fmt.extend_from_slice(&(f(0) as u16).to_le_bytes());
    fmt.extend_from_slice(&(f(1) as u16).to_le_bytes());
    fmt.extend_from_slice(&(f(2) as u32).to_le_bytes());
    fmt.extend_from_slice(&(f(3) as u32).to_le_bytes());
    fmt.extend_from_slice(&(f(4) as u16).to_le_bytes());
    fmt.extend_from_slice(&(f(5) as u16).to_le_bytes());
    let mut out = b"RIFF".to_vec();
    out.extend_from_slice(&((4 + 8 + fmt.len() + 8 + s.data.len()) as u32).to_le_bytes());
    out.extend_from_slice(b"WAVEfmt ");
    out.extend_from_slice(&(fmt.len() as u32).to_le_bytes());
    out.extend_from_slice(&fmt);
    out.extend_from_slice(b"data");
    out.extend_from_slice(&(s.data.len() as u32).to_le_bytes());
    out.extend_from_slice(&s.data);
    out
}

/// A SoundFile at p (sound.py `sound_file`).
fn sound_file(v: &mut View, p: u64) -> Value {
    if p == 0 {
        return Value::Null;
    }
    if v.rd(p, 1)[0] == 1 {
        let h = v.u64(p + 8);
        let n = if h != 0 { v.asset_name("loaded_sound", h) } else { None };
        return Value::map(vec![("loaded", opt_str(n))]);
    }
    let (d, n) = (v.u64(p + 8), v.u64(p + 0x10));
    let d = if d != 0 { v.cstr(d) } else { String::new() };
    let n = if n != 0 { v.cstr(n) } else { String::new() };
    Value::map(vec![("streamed", Value::Str(format!("sound/{d}/{n}")))])
}

/// Every alias of every alias list (sound.py `aliases`).
pub fn aliases(v: &mut View) -> Vec<Value> {
    let st = &crate::layouts_gen::STRUCTS[sid("snd_alias_t") as usize];
    let size = st.size as u64;
    let scalars: Vec<&'static str> = st.fields.iter()
        .filter(|f| !matches!(crate::view::ty(f.ty), crate::layouts_gen::Ty::Ptr(_))).map(|f| f.name).collect();
    let mut out = Vec::new();
    for (_, n, h, _) in v.assets(Some("sound"), None) {
        let head = v.u("snd_alias_list_t", "head", h) as u64;
        let count = v.u("snd_alias_list_t", "count", h) as u64;
        for i in 0..if head != 0 { count } else { 0 } {
            let a = head + i * size;
            let mut e = vec![("list", opt_str(n.clone()))];
            for name in ["aliasName", "subtitle", "secondaryAliasName", "chainAliasName", "mixerGroup"] {
                let p = v.u("snd_alias_t", name, a) as u64;
                e.push((name, if p != 0 { Value::Str(v.cstr(p)) } else { Value::Null }));
            }
            for &name in &scalars {
                let f = field(sid("snd_alias_t"), name);
                e.push((name, v.value(f.ty, a + f.offset as u64, 0, None)));
            }
            let sf = v.u("snd_alias_t", "soundFile", a) as u64;
            e.push(("file", sound_file(v, sf)));
            let c = v.u("snd_alias_t", "volumeFalloffCurve", a) as u64;
            e.push(("volumeFalloffCurve", opt_str(if c != 0 { v.asset_name("sndcurve", c) } else { None })));
            let sm = v.u("snd_alias_t", "speakerMap", a) as u64;
            let smn = if sm != 0 { v.u64(sm + 8) } else { 0 };
            e.push(("speakerMap", if smn != 0 { Value::Str(v.cstr(smn)) } else { Value::Null }));
            out.push(Value::map(e));
        }
    }
    out
}

/// A string table's rows (stringtable.py `read`).
pub fn string_table(v: &mut View, h: u64) -> (String, usize, Vec<Vec<String>>) {
    let cols = v.u("StringTable", "columnCount", h) as usize;
    let rows = v.u("StringTable", "rowCount", h) as usize;
    let p = v.u("StringTable", "values", h) as u64;
    let mut cells = Vec::new();
    for k in 0..if p != 0 { cols * rows } else { 0 } {
        let s = v.u64(p + 0x10 * k as u64);
        cells.push(if s != 0 { v.cstr(s) } else { String::new() });
    }
    let np = v.u("StringTable", "name", h) as u64;
    (v.cstr(np), cols, cells.chunks(cols.max(1)).map(|c| c.to_vec()).collect())
}

fn inflate(data: &[u8], size: usize, name: &str) -> Result<Vec<u8>, String> {
    let out = miniz_oxide::inflate::decompress_to_vec_zlib(data).map_err(|e| format!("{name}: {e:?}"))?;
    if out.len() != size {
        return Err(format!("{name}: inflates to {} bytes, the asset gives {size}", out.len()));
    }
    Ok(out)
}

/// rawdata.py `rawfile`
pub fn rawfile(v: &mut View, h: u64) -> Result<(String, Vec<u8>), String> {
    let np = v.u("RawFile", "name", h) as u64;
    let name = v.cstr(np);
    let (clen, n, p) = (v.u("RawFile", "compressedLen", h), v.u("RawFile", "len", h) as usize, v.u("RawFile", "buffer", h) as u64);
    if clen > 0 {
        let raw = v.rd(p, clen as usize);
        return Ok((name.clone(), inflate(&raw, n, &name)?));
    }
    Ok((name, if p != 0 && n > 0 { v.rd(p, n) } else { vec![] }))
}

/// rawdata.py `scriptfile`: (name, buffer, bytecode)
pub fn scriptfile(v: &mut View, h: u64) -> Result<(String, Vec<u8>, Vec<u8>), String> {
    let np = v.u("ScriptFile", "name", h) as u64;
    let name = v.cstr(np);
    let (clen, n, bn) = (v.u("ScriptFile", "compressedLen", h), v.u("ScriptFile", "len", h) as usize,
                         v.u("ScriptFile", "bytecodeLen", h) as usize);
    let (p, bp) = (v.u("ScriptFile", "buffer", h) as u64, v.u("ScriptFile", "bytecode", h) as u64);
    let buf = if clen > 0 { let raw = v.rd(p, clen as usize); inflate(&raw, n, &name)? }
              else if p != 0 && n > 0 { v.rd(p, n) } else { vec![] };
    let bc = if bp != 0 && bn > 0 { v.rd(bp, bn) } else { vec![] };
    Ok((name, buf, bc))
}

/// rawdata.py `localize`
pub fn localize(v: &mut View) -> Vec<(String, String)> {
    let mut out = Vec::new();
    for (_, _, h, _) in v.assets(Some("localize"), None) {
        let vp = v.u("LocalizeEntry", "value", h) as u64;
        let np = v.u("LocalizeEntry", "name", h) as u64;
        let value = if vp != 0 { v.cstr(vp) } else { String::new() };
        let key = v.cstr(np);
        match out.iter_mut().find(|(k, _): &&mut (String, String)| *k == key) {
            Some(e) => e.1 = value,
            None => out.push((key, value)),
        }
    }
    out
}

/// What readers_check.py compares for a zone: aliases, loaded sounds (fields, CRC of the samples), string tables,
/// raw and script files (sizes and CRCs), localized strings.
pub fn zone_summary(v: &mut View) -> Vec<(&'static str, Value)> {
    let crc = |d: &[u8]| Value::Int(crate::iwd::crc32(d) as i128);
    let al = aliases(v);
    let mut sounds = Vec::new();
    for (n, h) in v.linked("loaded_sound") {
        if n.as_deref().is_some_and(|n| n.starts_with(',')) {
            continue;
        }
        let s = loaded(v, h);
        let mut e = vec![("name", Value::Str(s.name.clone()))];
        e.extend(s.fields.iter().map(|&(k, x)| (k, Value::Int(x))));
        e.push(("crc", crc(&s.data)));
        sounds.push(Value::map(e));
    }
    let mut tables = Vec::new();
    for (_, _, h, _) in v.assets(Some("stringtable"), None) {
        let (name, cols, rows) = string_table(v, h);
        tables.push(Value::map(vec![("name", Value::Str(name)), ("columns", Value::Int(cols as i128)),
            ("rows", Value::List(rows.into_iter().map(|r| Value::List(r.into_iter().map(Value::Str).collect())).collect()))]));
    }
    let mut raws = Vec::new();
    for (_, _, h, _) in v.assets(Some("rawfile"), None) {
        raws.push(match rawfile(v, h) {
            Ok((n, d)) => Value::map(vec![("name", Value::Str(n)), ("size", Value::Int(d.len() as i128)), ("crc", crc(&d))]),
            Err(_) => Value::map(vec![("error", Value::Bool(true))]),
        });
    }
    let mut scripts = Vec::new();
    for (_, _, h, _) in v.assets(Some("scriptfile"), None) {
        scripts.push(match scriptfile(v, h) {
            Ok((n, b, c)) => Value::map(vec![("name", Value::Str(n)), ("size", Value::Int(b.len() as i128)), ("crc", crc(&b)),
                                             ("bytecode", ints([c.len() as i128, crate::iwd::crc32(&c) as i128]))]),
            Err(_) => Value::map(vec![("error", Value::Bool(true))]),
        });
    }
    let loc = Value::Map(localize(v).into_iter().map(|(k, x)| (k, Value::Str(x))).collect());
    vec![("aliases", Value::List(al)), ("loaded_sounds", Value::List(sounds)), ("stringtables", Value::List(tables)),
         ("rawfiles", Value::List(raws)), ("scriptfiles", Value::List(scripts)), ("localize", loc)]
}

const CARD_TABLES: [(&str, &str, &[&str]); 3] = [
    ("titles", "mp/cardtitletable.csv", &["id", "name", "material", "unlock1", "unlock2", "unlock3", "unused",
                                           "unlockedBy", "description", "extra"]),
    ("emblems", "mp/cardicontable.csv", &["id", "material", "unused", "description"]),
    ("nameplates", "mp/cardnameplatetable.csv", &["id", "material"]),
];

/// Calling cards, emblems and name plates joined with their pictures and names (cards.py `Cards.read`); the zones
/// in load order, later ones winning.
pub fn cards(views: &mut [View]) -> Value {
    use std::collections::HashMap;
    let mut tables: HashMap<String, Vec<Vec<String>>> = HashMap::new();
    let mut text: HashMap<String, String> = HashMap::new();
    let mut materials: HashMap<String, (usize, u64)> = HashMap::new();
    for (zi, v) in views.iter_mut().enumerate() {
        for (_, _, h, _) in v.assets(Some("stringtable"), None) {
            let (name, _, rows) = string_table(v, h);
            tables.insert(name, rows);
        }
        text.extend(localize(v));
        for (n, h) in v.linked("material") {
            if let Some(n) = n.filter(|n| !n.starts_with(',')) {
                materials.insert(n, (zi, h));
            }
        }
    }
    let (none, local): (HashMap<String, (usize, u64)>, HashMap<String, u64>) = (HashMap::new(), HashMap::new());
    let color_map = |mat: &str, views: &mut [View]| -> Option<String> {
        let &(zi, h) = materials.get(mat)?;
        let m = crate::material::read(views, zi, h, &none, &local);
        let mut tex: Vec<&Value> = m.get("textures").map(Value::as_list).unwrap_or_default();
        tex.sort_by_key(|t| t.get("semantic").and_then(Value::as_str) != Some("color_map"));
        let linked: Vec<Option<String>> = views[zi].linked("image").into_iter().map(|(n, _)| n).collect();
        tex.iter().filter_map(|t| t.get("image").and_then(Value::as_str))
            .find(|img| linked.iter().any(|n| n.as_deref() == Some(*img))).map(str::to_string)
    };
    let mut out = Vec::new();
    for (kind, table, cols) in CARD_TABLES {
        let mut rows = Vec::new();
        for row in tables.get(table).cloned().unwrap_or_default() {
            let mut e: Vec<(&str, Value)> = cols.iter().enumerate()
                .map(|(i, &c)| (c, Value::Str(row.get(i).cloned().unwrap_or_default()))).collect();
            for key in ["name", "description"] {
                let k = e.iter().find(|(c, _)| *c == key).and_then(|(_, v)| v.as_str()).unwrap_or("").to_string();
                if !k.is_empty() {
                    e.push((if key == "name" { "nameText" } else { "descriptionText" }, opt_str(text.get(&k).cloned())));
                }
            }
            let mat = e.iter().find(|(c, _)| *c == "material").and_then(|(_, v)| v.as_str()).unwrap_or("").to_string();
            let img = if mat.is_empty() { None } else { color_map(&mat, views) };
            e.push(("image", opt_str(img)));
            rows.push(Value::map(e));
        }
        out.push((kind, Value::List(rows)));
    }
    Value::map(out)
}
