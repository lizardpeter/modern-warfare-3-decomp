//! iw5zone <iw5mp_ship exe> <zone.ff>: load a Store zone with the translated loaders and print what
//! tests/assets/loaders_gen_check.py compares with the Python reader: the asset count and the CRC-32 of every
//! memory page the load touched. A summary goes to stderr.
//!
//! iw5zone view <exe> <zone.ff> [--type T] [--name N] [--depth D]: every asset as JSON, one per line, as
//! tools/assets/view.py prints it (tests/assets/views_check.py compares the two).

use std::sync::Arc;
use std::time::Instant;

use iw5zone::{fastfile, loaders_gen::stand_ins::ASSET_TYPES, pe::Image, view, zone};

fn crc32(data: &[u8]) -> u32 {
    static TABLE: std::sync::OnceLock<[u32; 256]> = std::sync::OnceLock::new();
    let t = TABLE.get_or_init(|| {
        std::array::from_fn(|n| {
            let mut c = n as u32;
            for _ in 0..8 {
                c = if c & 1 != 0 { 0xEDB8_8320 ^ (c >> 1) } else { c >> 1 };
            }
            c
        })
    });
    !data.iter().fold(!0u32, |c, &b| t[((c ^ b as u32) & 0xFF) as usize] ^ (c >> 8))
}

/// Elements per record of a map's big arrays in `read maps`.
const MAP_CHUNK: usize = 65536;

fn load(exe: &str, zone_path: &str) -> zone::ZoneLoad {
    let raw = std::fs::read(exe).unwrap_or_else(|e| fail(&format!("{exe}: {e}")));
    let image = Arc::new(Image::parse(&raw).unwrap_or_else(|e| fail(&e)));
    let build = iw5zone::rt::build_of(&raw).unwrap_or_else(|| fail(&format!("{exe}: not a Store exe this crate reads")));
    let file = std::fs::read(zone_path).unwrap_or_else(|e| fail(&format!("{zone_path}: {e}")));
    let (_, data) = fastfile::read_zone_build(&file, None, build.id).unwrap_or_else(|e| fail(&e.to_string()));
    zone::load_build(image, build, data).unwrap_or_else(|e| fail(&e.to_string()))
}

fn view_main(args: &[String]) {
    let (mut kind, mut name, mut depth) = (None, None, 64i64);
    let mut pos = Vec::new();
    let mut i = 0;
    while i < args.len() {
        match args[i].as_str() {
            "--type" => { kind = args.get(i + 1).cloned(); i += 1; }
            "--name" => { name = args.get(i + 1).cloned(); i += 1; }
            "--depth" => { depth = args.get(i + 1).and_then(|d| d.parse().ok()).unwrap_or(64); i += 1; }
            a => pos.push(a.to_string()),
        }
        i += 1;
    }
    if pos.len() != 2 {
        fail("usage: iw5zone view <exe> <zone.ff> [--type T] [--name N] [--depth D]");
    }
    let mut z = load(&pos[0], &pos[1]);
    let mut v = view::View::new(&z.state, &mut z.mem);
    let mut out = String::new();
    for (k, n, h, st) in v.assets(kind.as_deref(), name.as_deref()) {
        if st.is_none() {
            continue;
        }
        let data = v.asset(k, h, depth);
        let line = view::Value::Map(vec![
            ("type".into(), view::Value::Str(k.into())),
            ("name".into(), n.map(view::Value::Str).unwrap_or(view::Value::Null)),
            ("data".into(), data),
        ]);
        out.clear();
        line.to_json(&mut out);
        println!("{out}");
    }
    for ((s, f), (size, es)) in &v.mismatches {
        eprintln!("layout mismatch: {s}.{f}: allocation of {size} bytes, element {es}");
    }
}

/// iw5zone read <kind> <exe> <zone.ff>...: each asset of a kind, from every zone given, as JSON lines
/// {"zone": i, "name", "data"}, the zones together resolving stubs (tests/assets/readers_check.py compares them with
/// the Python readers).
/// main/ of an install at a URL, read with curl's range requests (an importer would use its own HTTP client: the
/// reader only needs iwd::Source).
struct Curl(String);

impl Curl {
    fn get(&self, rel: &str, range: Option<(u64, u64)>, head: bool) -> Result<Vec<u8>, String> {
        let mut cmd = std::process::Command::new("curl");
        cmd.args(["-fsS", "--retry", "3", "--connect-timeout", "20"]);
        if head {
            cmd.arg("-I");
        }
        if let Some((a, b)) = range {
            cmd.args(["-r", &format!("{a}-{}", b - 1)]);
        }
        let out = cmd.arg(format!("{}/main/{rel}", self.0)).output().map_err(|e| e.to_string())?;
        if !out.status.success() {
            return Err(format!("{rel}: curl {}", String::from_utf8_lossy(&out.stderr).trim()));
        }
        Ok(out.stdout)
    }
}

impl iw5zone::iwd::Source for Curl {
    fn list(&self) -> Vec<String> {
        let mut out = Vec::new();
        for n in 0..iw5zone::iwd::MAX_IWD {
            let name = format!("iw_{n:02}.iwd");
            if self.size(&name).is_err() {
                break;
            }
            out.push(name);
        }
        for n in 0..100 {
            let name = format!("localized_english_iw{n:02}.iwd");
            if self.size(&name).is_err() {
                break;
            }
            out.push(name);
        }
        out
    }
    fn size(&self, rel: &str) -> Result<u64, String> {
        let head = String::from_utf8_lossy(&self.get(rel, None, true)?).to_lowercase();
        head.lines().rev().find_map(|l| l.strip_prefix("content-length:").map(|v| v.trim().parse().unwrap_or(0)))
            .ok_or(format!("{rel}: no content-length"))
    }
    fn read(&self, rel: &str, start: u64, end: u64) -> Result<Vec<u8>, String> {
        if start == end {
            return Ok(vec![]);
        }
        let b = self.get(rel, Some((start, end)), false)?;
        if b.len() as u64 != end - start {
            return Err(format!("{rel}: {} bytes of {}", b.len(), end - start));
        }
        Ok(b)
    }
}

enum Install {
    Folder(iw5zone::iwd::Iwd<iw5zone::iwd::Folder>),
    Url(iw5zone::iwd::Iwd<Curl>),
}

fn read_main(args: &[String]) {
    let (args, install) = match args.iter().position(|a| a == "--install") {
        Some(i) => ([&args[..i], &args[i + 2..]].concat(), args.get(i + 1).cloned()),
        None => (args.to_vec(), None),
    };
    let args = &args[..];
    if args.len() < 3 {
        fail("usage: iw5zone read <models|materials|anims|maps|images|sounds|tables|rawfiles> <exe> <zone.ff>...");
    }
    let kind = args[0].as_str();
    let mut zones: Vec<zone::ZoneLoad> = args[2..].iter().map(|z| load(&args[1], z)).collect();
    let mut views: Vec<view::View> = zones.iter_mut().map(|z| view::View::new(&z.state, &mut z.mem)).collect();
    let mut out = String::new();
    let mut emit = |zi: usize, name: Option<String>, data: view::Value| {
        let line = view::Value::Map(vec![
            ("zone".into(), view::Value::Int(zi as i128)),
            ("name".into(), name.map(view::Value::Str).unwrap_or(view::Value::Null)),
            ("data".into(), data),
        ]);
        out.clear();
        line.to_json(&mut out);
        println!("{out}");
    };
    match kind {
        "models" => {
            let surfs = iw5zone::xmodel::surfaces_by_name(&mut views);
            for zi in 0..views.len() {
                for (n, h) in views[zi].linked("xmodel") {
                    if n.as_deref().is_some_and(|n| n.starts_with(',')) {
                        continue;
                    }
                    let d = iw5zone::xmodel::read(&mut views, zi, h, &surfs);
                    emit(zi, n, d);
                }
            }
        }
        "materials" => {
            let techsets = iw5zone::material::techsets_by_name(&mut views);
            for zi in 0..views.len() {
                let local: std::collections::HashMap<String, u64> = views[zi].linked("techset").into_iter()
                    .filter_map(|(n, h)| n.map(|n| (n, h))).collect();
                for (n, h) in views[zi].linked("material") {
                    let d = iw5zone::material::read(&mut views, zi, h, &techsets, &local);
                    emit(zi, n, d);
                }
            }
        }
        "anims" => {
            for zi in 0..views.len() {
                for (n, h) in views[zi].linked("xanim") {
                    if n.as_deref().is_some_and(|n| n.starts_with(',')) {
                        continue;
                    }
                    let d = iw5zone::xanim::read_with_samples(&mut views[zi], h);
                    emit(zi, n, d);
                }
            }
        }
        "maps" => {
            // the big arrays in records of MAP_CHUNK elements, named <record>.<first index> (readers_check.py
            // map_records): a level's vertices do not fit in memory as one JSON value
            for zi in 0..views.len() {
                for (n, d) in iw5zone::mapdata::read(&mut views[zi]) {
                    match d {
                        view::Value::List(items) if n.contains('.') => {
                            for (k, chunk) in items.chunks(MAP_CHUNK).enumerate() {
                                emit(zi, Some(format!("{n}.{}", k * MAP_CHUNK)), view::Value::List(chunk.to_vec()));
                            }
                        }
                        d => emit(zi, Some(n.to_string()), d),
                    }
                }
            }
        }
        "cards" => emit(views.len() - 1, Some("cards".into()), iw5zone::misc::cards(&mut views)),
        "misc" => {
            for zi in 0..views.len() {
                for (n, d) in iw5zone::misc::zone_summary(&mut views[zi]) {
                    emit(zi, Some(n.to_string()), d);
                }
            }
        }
        "images" => {
            let raw = std::fs::read(&args[1]).unwrap_or_else(|e| fail(&e.to_string()));
            let build = iw5zone::rt::build_of(&raw).unwrap_or_else(|| fail("not a Store exe this crate reads"));
            let tables = iw5zone::image::Tables::from_exe_build(&Image::parse(&raw).unwrap_or_else(|e| fail(&e)), build);
            let inst = install.map(|w| if w.starts_with("http") {
                Install::Url(iw5zone::iwd::Iwd::new_build(Curl(w.trim_end_matches('/').to_string()), None, "english", build.id).unwrap_or_else(|e| fail(&e)))
            } else {
                Install::Folder(iw5zone::iwd::Iwd::new_build(iw5zone::iwd::Folder(w.into()), None, "english", build.id).unwrap_or_else(|e| fail(&e)))
            });
            for zi in 0..views.len() {
                for (n, h) in views[zi].linked("image") {
                    let r = match &inst {
                        Some(Install::Folder(i)) => iw5zone::image::read(&mut views, zi, h, Some(i), &tables),
                        Some(Install::Url(i)) => iw5zone::image::read(&mut views, zi, h, Some(i), &tables),
                        None => iw5zone::image::read::<iw5zone::iwd::Folder>(&mut views, zi, h, None, &tables),
                    };
                    let d = match r {
                        Ok(img) => iw5zone::image::summary(&img),
                        Err(_) => view::Value::Map(vec![("error".into(), view::Value::Bool(true))]),
                    };
                    emit(zi, n, d);
                }
            }
        }
        _ => fail(&format!("unknown kind {kind}")),
    }
}

/// iw5zone iwi <exe> <install folder or URL> <images/x.iwi>...: each file read as image.rs reads it, as JSON lines
/// (the summary readers_check.py compares).
fn iwi_main(args: &[String]) {
    if args.len() < 3 {
        fail("usage: iw5zone iwi <exe> <install folder or URL> <images/x.iwi>...");
    }
    let raw = std::fs::read(&args[0]).unwrap_or_else(|e| fail(&e.to_string()));
    let build = iw5zone::rt::build_of(&raw).unwrap_or_else(|| fail("not a Store exe this crate reads"));
    let tables = iw5zone::image::Tables::from_exe_build(&Image::parse(&raw).unwrap_or_else(|e| fail(&e)), build);
    let names: Vec<String> = args[2..].iter().map(|p| p.trim_start_matches("images/").trim_end_matches(".iwi").to_string()).collect();
    let emit = |img: Result<iw5zone::image::Image, String>| {
        let d = img.map(|i| iw5zone::image::summary(&i)).unwrap_or_else(|e| fail(&e));
        let mut out = String::new();
        d.to_json(&mut out);
        println!("{out}");
    };
    if args[1].starts_with("http") {
        let i = iw5zone::iwd::Iwd::new_build(Curl(args[1].trim_end_matches('/').to_string()), None, "english", build.id).unwrap_or_else(|e| fail(&e));
        names.iter().for_each(|n| emit(iw5zone::image::read_file(&i, n, &tables)));
    } else {
        let i = iw5zone::iwd::Iwd::new_build(iw5zone::iwd::Folder(args[1].clone().into()), None, "english", build.id).unwrap_or_else(|e| fail(&e));
        names.iter().for_each(|n| emit(iw5zone::image::read_file(&i, n, &tables)));
    }
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.get(1).map(String::as_str) == Some("iwi") {
        return iwi_main(&args[2..]);
    }
    if args.get(1).map(String::as_str) == Some("view") {
        return view_main(&args[2..]);
    }
    if args.get(1).map(String::as_str) == Some("read") {
        return read_main(&args[2..]);
    }
    if args.len() != 3 {
        eprintln!("usage: iw5zone <iw5mp_ship or iw5sp_ship exe> <zone.ff>");
        std::process::exit(2);
    }
    let raw = std::fs::read(&args[1]).unwrap_or_else(|e| fail(&format!("{}: {e}", args[1])));
    let image = Arc::new(Image::parse(&raw).unwrap_or_else(|e| fail(&e)));
    let build = iw5zone::rt::build_of(&raw).unwrap_or_else(|| fail(&format!("{}: not a Store exe this crate reads", args[1])));
    let file = std::fs::read(&args[2]).unwrap_or_else(|e| fail(&format!("{}: {e}", args[2])));
    let t0 = Instant::now();
    let (_, data) = fastfile::read_zone_build(&file, None, build.id).unwrap_or_else(|e| fail(&e.to_string()));
    let size = data.len();
    let t1 = Instant::now();
    let z = zone::load_build(image, build, data).unwrap_or_else(|e| fail(&e.to_string()));
    let t2 = Instant::now();
    if z.state.pos != size {
        fail(&format!("read {:#x} of {size:#x}", z.state.pos));
    }
    println!("assets {}", z.state.assets.len());
    let mut pages: Vec<_> = z.mem.pages.iter().map(|(&p, b)| (p, crc32(b))).collect();
    pages.sort();
    for (p, c) in pages {
        println!("page {p:x} {c:08x}");
    }
    let mut counts = std::collections::BTreeMap::new();
    for &(t, _) in &z.state.assets {
        *counts.entry(ASSET_TYPES.get(t as usize).copied().unwrap_or("?")).or_insert(0) += 1;
    }
    eprintln!(
        "{}: {} assets {:?}; {} linked; read {:#x} of {size:#x}; {} script strings, {} missing; inflate {:.2} s, load {:.2} s",
        args[2],
        z.state.assets.len(),
        counts,
        z.state.linked.len(),
        z.state.pos,
        z.state.script_strings.len(),
        z.state.missing.len(),
        (t1 - t0).as_secs_f64(),
        (t2 - t1).as_secs_f64()
    );
}

fn fail(msg: &str) -> ! {
    eprintln!("iw5zone: {msg}");
    std::process::exit(1);
}
