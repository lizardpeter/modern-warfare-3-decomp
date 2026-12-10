//! Images: IWI version 8 (tools/assets/iwi.py), the wavelet formats, loaded data, and where an image's pixels come
//! from (tools/assets/image.py), value for value (tests/assets/readers_check.py compares them).
//! docs/assets/images.md has every rule and the code it comes from.

use crate::iwd::{Iwd, Source};
use crate::reader::opt_str;
use crate::view::{Value, View};

pub const HEADER: usize = 0x20;
pub const VERSION: u8 = 8;

/// IWI format -> (name, D3DFORMAT, bytes per pixel or per 4x4 block, layout): 1401DCD80
pub fn iwi_format(f: u8) -> Option<(&'static str, u32, usize, &'static str)> {
    Some(match f {
        0x01 => ("ARGB32", 0x15, 4, "pixels"),
        0x02 => ("RGB24", 0x16, 3, "pixels"),
        0x03 => ("LA16", 0x33, 2, "pixels"),
        0x04 => ("L8", 0x32, 1, "pixels"),
        0x05 => ("A8", 0x1C, 1, "pixels"),
        0x06 => ("WAVELET_ARGB32", 0x15, 4, "wavelet"),
        0x07 => ("WAVELET_RGB24", 0x16, 3, "wavelet"),
        0x08 => ("WAVELET_LA16", 0x33, 2, "wavelet"),
        0x09 => ("WAVELET_L8", 0x32, 1, "wavelet"),
        0x0A => ("WAVELET_A8", 0x1C, 1, "wavelet"),
        0x0B => ("DXT1", 0x31545844, 8, "blocks"),
        0x0C => ("DXT3", 0x33545844, 16, "blocks"),
        0x0D => ("DXT5", 0x35545844, 16, "blocks"),
        0x17 => ("RGBA32F", 0x74, 16, "pixels"),
        0x18 => ("R32F", 0x72, 4, "pixels"),
        _ => return None,
    })
}

/// D3DFORMAT -> (name, bytes per pixel or per 4x4 block, block-compressed): 1401DC0A0
pub fn d3d(f: u32) -> Option<(&'static str, usize, bool)> {
    Some(match f {
        0x15 => ("A8R8G8B8", 4, false), 0x16 => ("X8R8G8B8", 4, false), 0x1C => ("A8", 1, false),
        0x32 => ("L8", 1, false), 0x33 => ("A8L8", 2, false), 0x4B => ("D3DFMT_4B", 4, false), 0x50 => ("D16", 2, false),
        0x70 => ("G16R16F", 4, false), 0x72 => ("R32F", 4, false), 0x74 => ("A32B32G32R32F", 16, false),
        0x31545844 => ("DXT1", 8, true), 0x33545844 => ("DXT3", 16, true), 0x35545844 => ("DXT5", 16, true),
        _ => return None,
    })
}

pub fn level_size(fmt: u32, w: usize, h: usize, d: usize) -> usize {
    let (_, unit, blocks) = d3d(fmt).unwrap();
    if blocks { ((w + 3) >> 2) * ((h + 3) >> 2) * d * unit } else { w * h * d * unit }
}

/// 1401DC070
pub fn level_count(flags: u32, w: usize, h: usize, d: usize) -> usize {
    if flags & 2 != 0 {
        return 1;
    }
    let (mut n, mut s) = (1, 1);
    while s < w || s < h || s < d {
        s *= 2;
        n += 1;
    }
    n
}

pub struct Mip {
    pub level: usize,
    pub face: usize,
    pub width: usize,
    pub height: usize,
    pub depth: Option<usize>,
    pub data: Vec<u8>,
}

pub struct Image {
    pub name: String,
    pub source: String,
    pub d3d: u32,
    pub map: &'static str,
    pub width: usize,
    pub height: usize,
    pub depth: usize,
    pub faces: usize,
    pub levels: usize,
    pub mips: Vec<Mip>,
}

pub struct Iwi {
    pub format: u8,
    pub flags: u32,
    pub map: &'static str,
    pub width: usize,
    pub height: usize,
    pub depth: usize,
    pub faces: usize,
    pub levels: usize,
    /// (level, face, width, height, offset, size), largest level first; empty for a wavelet file
    pub mips: Vec<(usize, usize, usize, usize, usize, usize)>,
}

/// iwi.py `parse`
pub fn parse_iwi(data: &[u8]) -> Result<Iwi, String> {
    if data.len() < HEADER || &data[..3] != b"IWi" {
        return Err("not an IWI".into());
    }
    if data[3] != VERSION {
        return Err(format!("IWI version {}, the loader takes {VERSION}", data[3]));
    }
    let flags = u32::from_le_bytes(data[4..8].try_into().unwrap());
    let fmt = data[8];
    let rd = |o: usize| i16::from_le_bytes(data[o..o + 2].try_into().unwrap()) as usize;
    let (w, h, d) = (rd(0xA), rd(0xC), rd(0xE));
    let size0 = i32::from_le_bytes(data[0x10..0x14].try_into().unwrap()) as usize;
    let (_, d3dfmt, _, layout) = iwi_format(fmt).ok_or(format!("IWI format {fmt:#x} has no case in the loader (1401DCD80)"))?;
    if size0 != data.len() {
        return Err(format!("the header gives {size0:#x} bytes, the file has {:#x} (\"Image file corrupt.\")", data.len()));
    }
    let map = match flags & 0x30000 { 0 => "2d", 0x10000 => "cube", 0x20000 => "3d", m => return Err(format!("map type flags {m:#x}")) };
    let faces = if map == "cube" { 6 } else { 1 };
    let levels = level_count(flags, w, h, d);
    let mut mips = Vec::new();
    if layout != "wavelet" {
        let mut p = HEADER;
        for level in (0..levels).rev() {
            let (mw, mh) = ((w >> level).max(1), (h >> level).max(1));
            // the file's own bytes per pixel or block (RGB24 is three in the file, four once uploaded)
            let unit = iwi_format(fmt).unwrap().2;
            let size = if layout == "blocks" { ((mw + 3) >> 2) * ((mh + 3) >> 2) * unit } else { mw * mh * unit };
            let _ = d3dfmt;
            for face in 0..faces {
                mips.push((level, face, mw, mh, p, size));
                p += size;
            }
        }
        if p != data.len() {
            return Err(format!("the levels end at {p:#x}, the file at {:#x}", data.len()));
        }
        mips.sort_by_key(|m| (m.0, m.1));
    }
    Ok(Iwi { format: fmt, flags, map, width: w, height: h, depth: d, faces, levels, mips })
}

/// The wavelet decoder's three code tables (image.py `WAVELET_TABLES`), read from the exe.
pub struct Tables {
    pub last: Vec<(i16, i16)>,
    pub first: Vec<(i16, i16)>,
    pub chroma: Vec<(i16, i16)>,
}

impl Tables {
    /// Multiplayer's exe.
    pub fn from_exe(image: &crate::pe::Image) -> Tables {
        Self::from_exe_build(image, &crate::loaders_gen::BUILD)
    }

    /// A build's exe: single player's decoder is multiplayer's code, its tables the same bytes at its own addresses.
    pub fn from_exe_build(image: &crate::pe::Image, build: &crate::rt::Build) -> Tables {
        let t = |a: u64| -> Vec<(i16, i16)> {
            let raw = image.page(a, 0x4000).expect("wavelet table outside the exe");
            raw.chunks(4).map(|c| (i16::from_le_bytes([c[0], c[1]]), i16::from_le_bytes([c[2], c[3]]))).collect()
        };
        let [last, first, chroma] = build.wavelet_tables;
        Tables { last: t(last), first: t(first), chroma: t(chroma) }
    }
}

/// 1401DD6A0's bit reader (image.py `_Bits`).
struct Bits<'a> {
    data: &'a [u8],
    byte: usize,
    bit: u32,
    window: u32,
}

impl Bits<'_> {
    fn u32at(&self) -> u32 {
        let mut b = [0u8; 4];
        for (i, x) in b.iter_mut().enumerate() {
            *x = *self.data.get(self.byte + i).unwrap_or(&0);
        }
        u32::from_le_bytes(b)
    }
    fn start(&mut self) {
        let lo = *self.data.get(self.byte).unwrap_or(&0) as u32;
        let hi = *self.data.get(self.byte + 1).unwrap_or(&0) as u32;
        self.window = lo | (hi << 8);
        self.byte += 2;
    }
    fn take(&mut self, n: u32) -> u32 {
        let v = self.window & ((1 << n) - 1);
        self.window = ((self.window >> n) | ((self.u32at() >> self.bit) << (16 - n))) & 0xFFFF;
        let p = self.bit + n;
        self.byte += (p >> 3) as usize;
        self.bit = p & 7;
        v
    }
    fn code(&mut self, table: &[(i16, i16)], raw_bits: u32, bias: i32) -> i32 {
        let (value, n) = table[(self.window & 0xFFF) as usize];
        self.take((n as u16 & 0xFF) as u32);
        if value == -0x8000 { self.take(raw_bits) as i32 - bias } else { value as i32 }
    }
}

/// The levels of a wavelet IWI as 1401DD130 uploads them (image.py `decode_wavelet`).
pub fn decode_wavelet(data: &[u8], info: &Iwi, t: &Tables) -> Result<Vec<Mip>, String> {
    let channels = iwi_format(info.format).unwrap().2;
    let stride = if channels == 3 { 4 } else { channels };
    let mut bits = Bits { data, byte: HEADER, bit: 0, window: 0 };
    let mut started = false;
    let (w0, h0) = (info.width, info.height);
    let mut prev: Vec<Vec<u8>> = vec![vec![]; info.faces];
    let mut out = Vec::new();
    for level in (0..info.levels).rev() {
        for face in 0..info.faces {
            let (mut w, mut h) = (w0 >> level, h0 >> level);
            let mut pix = vec![0u8; w.max(1) * h.max(1) * stride];
            if w < 2 || h < 2 {
                w = w.max(1);
                h = h.max(1);
                for k in 0..w * h {
                    for c in 0..channels {
                        pix[k * stride + c] = *data.get(bits.byte).unwrap_or(&0);
                        bits.byte += 1;
                    }
                    if stride != channels {
                        pix[k * stride + 3] = 0xFF;
                    }
                }
            } else {
                if !started {
                    bits.start();
                    started = true;
                }
                let mut base = prev[face].clone();
                if bits.take(1) != 0 {
                    for k in 0..w * h / 4 {
                        for c in 0..channels {
                            let d = bits.code(&t.last, 9, 0xFF);
                            base[k * stride + c] = (base[k * stride + c] as i32 + d) as u8;
                        }
                    }
                }
                let row = w * stride;
                let put = |pix: &mut Vec<u8>, o: usize, p: u8, lsb: u32, a: i32, b: i32, c: i32| {
                    let q = p as i32 * 2;
                    pix[o] = (((c + b + a + q) >> 1) + lsb as i32) as u8;
                    pix[o + stride] = ((a - c - b + q) >> 1) as u8;
                    pix[o + row] = ((b - c - a + q) >> 1) as u8;
                    pix[o + row + stride] = ((c - b - a + q) >> 1) as u8;
                };
                let (mut o, mut src) = (0, 0);
                for _ in 0..((h - 1) >> 1) + 1 {
                    for _ in 0..((w - 1) >> 1) + 1 {
                        let n = channels;
                        if n != 1 {
                            let lsb = bits.take(1);
                            let (a, b, c) = (bits.code(&t.first, 9, 0xFF), bits.code(&t.first, 9, 0xFF), bits.code(&t.first, 9, 0xFF));
                            put(&mut pix, o, base[src], lsb, a, b, c);
                            if n > 2 {
                                for ch in [1usize, 2] {
                                    let lsb = bits.take(1);
                                    let a2 = a + bits.code(&t.chroma, 10, 0x1FE);
                                    let b2 = b + bits.code(&t.chroma, 10, 0x1FE);
                                    let c2 = c + bits.code(&t.chroma, 10, 0x1FE);
                                    put(&mut pix, o + ch, base[src + ch], lsb, a2, b2, c2);
                                }
                            }
                        }
                        if n == 3 {
                            if stride != 3 {
                                for d in [0, stride, row, row + stride] {
                                    pix[o + 3 + d] = 0xFF;
                                }
                            }
                        } else {
                            let lsb = bits.take(1);
                            let (a, b, c) = (bits.code(&t.last, 9, 0xFF), bits.code(&t.last, 9, 0xFF), bits.code(&t.last, 9, 0xFF));
                            let last = n - 1;
                            put(&mut pix, o + last, base[src + last], lsb, a, b, c);
                        }
                        o += 2 * stride;
                        src += stride;
                    }
                    o += row;
                }
            }
            prev[face] = pix.clone();
            out.push(Mip { level, face, width: (w0 >> level).max(1), height: (h0 >> level).max(1), depth: None, data: pix });
        }
    }
    let end = bits.byte - if started { 2 } else { 0 };
    if end > data.len() {
        return Err(format!("wavelet data ends at {:#x}, decoding used it to {end:#x}", data.len()));
    }
    out.sort_by_key(|m| (m.level, m.face));
    Ok(out)
}

/// A built-in image's in-zone data, as Load_Texture (1401DB500) uploads it (image.py `Images.read_loaded`).
pub fn read_loaded(d: &Value, raw: &[u8]) -> Result<Image, String> {
    let name = d.get("name").and_then(Value::as_str).unwrap_or("").to_string();
    let flags = u32::from_le_bytes(raw[4..8].try_into().unwrap());
    let fmt = u32::from_le_bytes(raw[8..12].try_into().unwrap());
    let size = i32::from_le_bytes(raw[12..16].try_into().unwrap()) as usize;
    d3d(fmt).ok_or(format!("{name}: Direct3D format {fmt:#x}"))?;
    let map = match d.int("mapType") { 4 => "3d", 5 => "cube", _ => "2d" };
    let (w, h, dd) = (d.int("width") as usize, d.int("height") as usize, d.int("depth") as usize);
    let faces = if map == "cube" { 6 } else { 1 };
    let levels = level_count(flags, w, h, dd);
    let mut mips = Vec::new();
    let mut p = 0x10;
    for face in 0..faces {
        for level in 0..levels {
            let (mw, mh, md) = ((w >> level).max(1), (h >> level).max(1), (dd >> level).max(1));
            let n = level_size(fmt, mw, mh, md);
            mips.push(Mip { level, face, width: mw, height: mh, depth: Some(md), data: raw.get(p..p + n).unwrap_or(&[]).to_vec() });
            p += n;
        }
    }
    if p != 0x10 + size {
        return Err(format!("{name}: levels end at {:#x}, resourceSize {size:#x}", p - 0x10));
    }
    Ok(Image { name, source: "zone".into(), d3d: fmt, map, width: w, height: h, depth: dd, faces, levels, mips })
}

/// `images/<name>.iwi` (image.py `Images.read_file`).
pub fn read_file<S: Source>(iwd: &Iwd<S>, name: &str, t: &Tables) -> Result<Image, String> {
    let path = format!("images/{name}.iwi");
    let data = iwd.read(&path)?.ok_or(format!("{name}: {path} is in no archive (\"Couldn't load image\")"))?;
    let info = parse_iwi(&data)?;
    let (_, fmt, _, layout) = iwi_format(info.format).unwrap();
    let mut mips = if layout == "wavelet" {
        decode_wavelet(&data, &info, t)?
    } else {
        info.mips.iter().map(|&(level, face, w, h, o, n)| Mip { level, face, width: w, height: h, depth: None, data: data[o..o + n].to_vec() }).collect()
    };
    if info.format == 2 {
        for m in &mut mips {
            m.data = m.data.chunks(3).flat_map(|c| [c[0], c[1], c[2], 0xFF]).collect();
        }
    }
    Ok(Image { name: name.into(), source: path, d3d: fmt, map: info.map, width: info.width, height: info.height,
               depth: info.depth, faces: info.faces, levels: info.levels, mips })
}

/// Where an image's pixels are (image.py `kind`).
pub fn kind(d: &Value, textures: &std::collections::HashMap<String, Vec<u8>>) -> &'static str {
    let name = d.get("name").and_then(Value::as_str).unwrap_or("");
    if name.starts_with(',') {
        "stub"
    } else if textures.contains_key(name) {
        "loaded"
    } else if d.int("category") == 3 {
        "file"
    } else {
        "none"
    }
}

/// The image at `h` of zone `zi` (image.py `Images.read`), stubs resolved in the zones (in order), then by file.
pub fn read<S: Source>(views: &mut [View], zi: usize, h: u64, iwd: Option<&Iwd<S>>, t: &Tables) -> Result<Image, String> {
    let d = views[zi].asset("image", h, 1);
    match kind(&d, &views[zi].z.textures) {
        "stub" => {
            let name = d.get("name").and_then(Value::as_str).unwrap_or("")[1..].to_string();
            for oz in 0..views.len() {
                let found = views[oz].linked("image").into_iter().find(|(n, _)| n.as_deref() == Some(name.as_str()));
                if let Some((_, oh)) = found {
                    return read(views, oz, oh, iwd, t);
                }
            }
            read_file(iwd.ok_or(format!("{name}: no archives given"))?, &name, t)
        }
        "loaded" => {
            let name = d.get("name").and_then(Value::as_str).unwrap_or("").to_string();
            let raw = views[zi].z.textures[&name].clone();
            read_loaded(&d, &raw)
        }
        "file" => read_file(iwd.ok_or("no archives given")?, d.get("name").and_then(Value::as_str).unwrap_or(""), t),
        _ => Err(format!("{}: category {} with no loaded data in its zone", d.get("name").and_then(Value::as_str).unwrap_or(""), d.int("category"))),
    }
}

/// The summary readers_check.py compares: every field, and each mip's size and CRC-32.
pub fn summary(img: &Image) -> Value {
    let mips = img.mips.iter().map(|m| {
        let mut e = vec![("level", Value::Int(m.level as i128)), ("face", Value::Int(m.face as i128)),
                         ("width", Value::Int(m.width as i128)), ("height", Value::Int(m.height as i128))];
        if let Some(d) = m.depth {
            e.push(("depth", Value::Int(d as i128)));
        }
        e.push(("size", Value::Int(m.data.len() as i128)));
        e.push(("crc", Value::Int(crate::iwd::crc32(&m.data) as i128)));
        Value::map(e)
    }).collect();
    Value::map(vec![
        ("name", Value::Str(img.name.clone())), ("source", Value::Str(img.source.clone())),
        ("d3d", Value::Int(img.d3d as i128)), ("format", opt_str(d3d(img.d3d).map(|x| x.0.to_string()))),
        ("map", Value::Str(img.map.into())), ("width", Value::Int(img.width as i128)),
        ("height", Value::Int(img.height as i128)), ("depth", Value::Int(img.depth as i128)),
        ("faces", Value::Int(img.faces as i128)), ("levels", Value::Int(img.levels as i128)),
        ("mips", Value::List(mips)),
    ])
}

/// A DDS file of every level and face (image.py `dds_bytes`).
pub fn dds(img: &Image) -> Result<Vec<u8>, String> {
    let (name, unit, blocks) = d3d(img.d3d).ok_or("format")?;
    let (w, h) = (img.width as u32, img.height as u32);
    let mut flags = 0x1 | 0x2 | 0x4 | 0x1000 | if img.levels > 1 { 0x20000 } else { 0 };
    flags |= if blocks { 0x80000 } else { 0x8 };
    let pitch = if blocks { ((w + 3) / 4).max(1) * unit as u32 } else { w * unit as u32 };
    let pf: (u32, [u8; 4], u32, u32, u32, u32, u32) = match img.d3d {
        0x31545844 => (4, *b"DXT1", 0, 0, 0, 0, 0),
        0x33545844 => (4, *b"DXT3", 0, 0, 0, 0, 0),
        0x35545844 => (4, *b"DXT5", 0, 0, 0, 0, 0),
        0x15 => (0x41, [0; 4], 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000),
        0x16 => (0x40, [0; 4], 32, 0xFF0000, 0xFF00, 0xFF, 0),
        0x32 => (0x20000, [0; 4], 8, 0xFF, 0, 0, 0),
        0x1C => (0x2, [0; 4], 8, 0, 0, 0, 0xFF),
        0x33 => (0x20001, [0; 4], 16, 0xFF, 0, 0, 0xFF00),
        0x72 => (4, 0x72u32.to_le_bytes(), 0, 0, 0, 0, 0),
        0x74 => (4, 0x74u32.to_le_bytes(), 0, 0, 0, 0, 0),
        _ => return Err(format!("no DDS pixel format for {name}")),
    };
    let mut out = Vec::new();
    out.extend_from_slice(b"DDS ");
    for v in [124, flags, h, w, pitch, 0, img.levels as u32] {
        out.extend_from_slice(&v.to_le_bytes());
    }
    out.extend_from_slice(&[0; 44]);
    out.extend_from_slice(&32u32.to_le_bytes());
    out.extend_from_slice(&pf.0.to_le_bytes());
    out.extend_from_slice(&pf.1);
    for v in [pf.2, pf.3, pf.4, pf.5, pf.6] {
        out.extend_from_slice(&v.to_le_bytes());
    }
    let caps: u32 = 0x1000 | if img.levels > 1 { 0x400008 } else { 0 };
    let caps2 = if img.map == "cube" { 0xFE00 } else { 0 };
    for v in [caps, caps2, 0u32, 0, 0] {
        out.extend_from_slice(&v.to_le_bytes());
    }
    let mut mips: Vec<&Mip> = img.mips.iter().collect();
    mips.sort_by_key(|m| (m.face, m.level));
    for m in mips {
        out.extend_from_slice(&m.data);
    }
    Ok(out)
}
