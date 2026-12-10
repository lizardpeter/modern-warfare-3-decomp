//! iw5zone <iw5mp_ship exe> <zone.ff>: load a Store zone with the translated loaders and print what
//! tests/assets/loaders_gen_check.py compares with the Python reader: the asset count and the CRC-32 of every
//! memory page the load touched. A summary goes to stderr.

use std::sync::Arc;
use std::time::Instant;

use iw5zone::{fastfile, loaders_gen::stand_ins::ASSET_TYPES, pe::Image, zone};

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

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.len() != 3 {
        eprintln!("usage: iw5zone <iw5mp_ship exe> <zone.ff>");
        std::process::exit(2);
    }
    let raw = std::fs::read(&args[1]).unwrap_or_else(|e| fail(&format!("{}: {e}", args[1])));
    let image = Arc::new(Image::parse(&raw).unwrap_or_else(|e| fail(&e)));
    let file = std::fs::read(&args[2]).unwrap_or_else(|e| fail(&format!("{}: {e}", args[2])));
    let t0 = Instant::now();
    let (_, data) = fastfile::read_zone(&file, None).unwrap_or_else(|e| fail(&e.to_string()));
    let size = data.len();
    let t1 = Instant::now();
    let z = zone::load(image, data).unwrap_or_else(|e| fail(&e.to_string()));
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
