//! What the generated loaders (loaders_gen.rs) run on: memory, the C stack pointer, string constants, indirect
//! calls and the stand-ins. A port of tools/assets/loaders/runtime.py, with load.py's WatchedMem: the same
//! addresses for the stack and the string constants, so a load leaves the same memory as the Python reader's.
//!
//! Values are i128 as in the generated code: wide enough for every C type Ghidra uses (at most 80 bits), so
//! wrapping to a type's width gives the bits Python's unbounded integers give.

use std::cell::{Cell, RefCell};
use std::collections::{HashMap, HashSet};
use std::fmt;
use std::sync::Arc;

use crate::loaders_gen::stand_ins as S;
use crate::pe::Image;

/// A translated function (loaders_gen.rs `FUNCS`).
pub type Func = fn(&Rt, &[i128]) -> Res;

/// One build's translated loaders and stand-in addresses (stand_ins.for_build): each generated loaders_gen.rs has
/// its `BUILD`. Multiplayer's and single player's load zones with the same code at different addresses
/// (docs/assets/single-player.md).
pub struct Build {
    pub id: &'static str,
    /// the exe's SHA-256 in target.toml (lower-case hex): which exe this table belongs to
    pub exe_sha256: &'static str,
    pub funcs: &'static [(u64, Func)],
    pub read: u64,
    pub link_asset: u64,
    pub find_asset: u64,
    pub sl_get_string: u64,
    pub init_streams: u64,
    pub push_stream: u64,
    pub pop_stream: u64,
    pub load_stream: u64,
    pub create_texture: u64,
    pub alloc_stream_pos_8: u64,
    pub load_script_string_list: u64,
    pub load_xasset: u64,
    pub size_handlers: u64,
    pub name_handlers: u64,
    pub g_asset_list: u64,
    pub g_script_string_list: u64,
    pub g_var_xasset: u64,
    pub g_block_pos: u64,
    pub g_stream_pos: u64,
    pub g_stream_block: u64,
    pub asset_list: u64,
    /// functions answered with 0 (thread priority only)
    pub skipped: &'static [u64],
    /// (dvar_t * global, current value) of the dvars load.py gives values, in DVAR_AT order
    pub dvars: &'static [(u64, u64)],
    /// the wavelet decoder's code tables (image.py `WAVELET_TABLES`: last, first, chroma), at this build's addresses
    pub wavelet_tables: [u64; 3],
}

impl Build {
    /// A translated function by address.
    pub fn func(&self, va: u64) -> Option<Func> {
        self.funcs.binary_search_by_key(&va, |&(a, _)| a).ok().map(|k| self.funcs[k].1)
    }
}

/// The builds this crate reads, and which one an exe is (by its SHA-256).
pub static BUILDS: &[&Build] = &[&crate::loaders_gen::BUILD, &crate::loaders_gen_sp::BUILD];

pub fn build_of(exe: &[u8]) -> Option<&'static Build> {
    use sha2::{Digest, Sha256};
    let hex: String = Sha256::digest(exe).iter().map(|b| format!("{b:02x}")).collect();
    BUILDS.iter().copied().find(|b| b.exe_sha256 == hex)
}

#[derive(Debug)]
pub enum Error {
    /// A call to code outside the translated loaders with no stand-in, or a function the generator could not
    /// translate: (address, why).
    Untranslated(u64, &'static str),
    /// Something the C model cannot express (Ghidra's jump-table labels read as data), reached at run time.
    Unrunnable(&'static str),
    /// A read past the end of the zone data.
    Eof(String),
    /// Anything else a stand-in rejects.
    Other(String),
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        match self {
            Error::Untranslated(va, why) => write!(f, "{va:X}: untranslated ({why})"),
            Error::Unrunnable(what) => write!(f, "unrunnable: {what}"),
            Error::Eof(m) | Error::Other(m) => f.write_str(m),
        }
    }
}

impl std::error::Error for Error {}

pub type Res = Result<i128, Error>;

// ---- integer helpers the generated code uses (generate.py's Python operators) ----

/// Argument i, or 0 when the caller passed fewer (C lets a call pass fewer or more than the callee declares).
#[inline]
pub fn arg(a: &[i128], i: usize) -> i128 {
    a.get(i).copied().unwrap_or(0)
}

/// v wrapped to a signed `bits`-bit integer.
#[inline]
pub fn s(v: i128, bits: u32) -> i128 {
    let m = (1i128 << bits) - 1;
    let v = v & m;
    if (v >> (bits - 1)) & 1 == 1 { v - (1i128 << bits) } else { v }
}

#[inline]
pub fn wadd(a: i128, b: i128) -> i128 {
    a.wrapping_add(b)
}

#[inline]
pub fn wsub(a: i128, b: i128) -> i128 {
    a.wrapping_sub(b)
}

#[inline]
pub fn wmul(a: i128, b: i128) -> i128 {
    a.wrapping_mul(b)
}

#[inline]
pub fn wneg(a: i128) -> i128 {
    a.wrapping_neg()
}

#[inline]
pub fn wshl(a: i128, n: u32) -> i128 {
    a.wrapping_shl(n)
}

/// Python's `//` (floor division). A division by zero is a fault in the C too.
#[inline]
pub fn fdiv(a: i128, b: i128) -> i128 {
    assert!(b != 0, "division by zero in a translated loader");
    let q = a / b;
    if a % b != 0 && ((a < 0) != (b < 0)) { q - 1 } else { q }
}

/// Python's `%` (the remainder takes the divisor's sign).
#[inline]
pub fn fmod(a: i128, b: i128) -> i128 {
    assert!(b != 0, "division by zero in a translated loader");
    let r = a % b;
    if r != 0 && ((r < 0) != (b < 0)) { r + b } else { r }
}

/// C's signed division (truncating), wrapped to `bits`. The Python reader computes int(a / b) in floating point,
/// the same for every value below 2^53; this is the exact one.
#[inline]
pub fn sdiv(a: i128, b: i128, bits: u32) -> i128 {
    assert!(b != 0, "division by zero in a translated loader");
    s(a / b, bits)
}

/// C's signed remainder (the dividend's sign), wrapped to `bits`.
#[inline]
pub fn smod(a: i128, b: i128, bits: u32) -> i128 {
    assert!(b != 0, "division by zero in a translated loader");
    s(a % b, bits)
}

// ---- memory ----

pub const PAGE: usize = 1 << 16;
const PAGE_MASK: u64 = PAGE as u64 - 1;

/// Sparse memory (c_model.Mem): 64 KiB pages created on first access, from the exe image where it is mapped and
/// zeroed elsewhere. Remembers where each 8-byte value was last stored in zone data (load.WatchedMem): the loaders
/// store a pointer field's new value just before they load what it points at, which tells which field an
/// allocation belongs to.
pub struct Mem {
    pub pages: HashMap<u64, Box<[u8]>>,
    pub backing: Option<Arc<Image>>,
    pub last_store: HashMap<u64, u64>,
}

impl Mem {
    pub fn new(backing: Option<Arc<Image>>) -> Mem {
        Mem { pages: HashMap::new(), backing, last_store: HashMap::new() }
    }

    /// The initial contents of a page: the exe image where mapped, zeros elsewhere.
    pub fn initial(&self, p: u64) -> Box<[u8]> {
        match self.backing.as_ref().and_then(|img| img.page(p, PAGE)) {
            Some(v) => v.into_boxed_slice(),
            None => vec![0u8; PAGE].into_boxed_slice(),
        }
    }

    fn page(&mut self, a: u64) -> &mut [u8] {
        let p = a & !PAGE_MASK;
        if !self.pages.contains_key(&p) {
            let init = self.initial(p);
            self.pages.insert(p, init);
        }
        self.pages.get_mut(&p).unwrap()
    }

    pub fn read(&mut self, mut a: u64, mut n: usize) -> Vec<u8> {
        let mut out = Vec::with_capacity(n);
        while n > 0 {
            let o = (a & PAGE_MASK) as usize;
            let k = n.min(PAGE - o);
            out.extend_from_slice(&self.page(a)[o..o + k]);
            a += k as u64;
            n -= k;
        }
        out
    }

    pub fn write(&mut self, a: u64, b: &[u8]) {
        // as load.py's WatchedMem: stores into zone data only (the blocks, the header pool and the heap)
        if b.len() == 8 && (S::BLOCKS..S::HEAP + S::HEAP_SIZE).contains(&a) {
            self.last_store.insert(u64::from_le_bytes(b.try_into().unwrap()), a);
        }
        let mut i = 0;
        while i < b.len() {
            let at = a + i as u64;
            let o = (at & PAGE_MASK) as usize;
            let k = (b.len() - i).min(PAGE - o);
            self.page(at)[o..o + k].copy_from_slice(&b[i..i + k]);
            i += k;
        }
    }

    #[inline]
    fn ld(&mut self, a: u64, n: usize) -> u128 {
        let o = (a & PAGE_MASK) as usize;
        let mut buf = [0u8; 16];
        if o + n <= PAGE {
            buf[..n].copy_from_slice(&self.page(a)[o..o + n]);
        } else {
            buf[..n].copy_from_slice(&self.read(a, n));
        }
        u128::from_le_bytes(buf)
    }

    pub fn q(&mut self, a: u64) -> u64 {
        self.ld(a, 8) as u64
    }

    pub fn d(&mut self, a: u64) -> u32 {
        self.ld(a, 4) as u32
    }

    pub fn set_q(&mut self, a: u64, v: u64) {
        self.write(a, &v.to_le_bytes());
    }

    pub fn set_d(&mut self, a: u64, v: u32) {
        self.write(a, &v.to_le_bytes());
    }
}

// ---- the runtime ----

/// The stand-ins: calls the loaders make that load.py answers in Python (stand_ins.py), by address or, for imports
/// called by name, by name. None: no stand-in.
pub trait Hooks {
    fn hook(&self, r: &Rt, target: u64, args: &[i128]) -> Option<Res>;
    fn hook_name(&self, r: &Rt, name: &str, args: &[i128]) -> Option<Res>;
}

pub struct Rt<'h> {
    pub mem: RefCell<Mem>,
    sp: Cell<i128>,
    strings: RefCell<(HashMap<Vec<u8>, i128>, u64)>,
    placed: RefCell<HashSet<u64>>,
    hooks: &'h dyn Hooks,
    pub build: &'static Build,
}

impl<'h> Rt<'h> {
    pub const STACK: i128 = 0x7FFE_0000_0000;
    const STRINGS: u64 = 0x7FF1_0000_0000;

    pub fn new(mem: Mem, hooks: &'h dyn Hooks, build: &'static Build) -> Rt<'h> {
        Rt { mem: RefCell::new(mem), sp: Cell::new(Self::STACK), strings: RefCell::new((HashMap::new(), 0)), placed: RefCell::new(HashSet::new()), hooks, build }
    }

    #[inline]
    pub fn sp(&self) -> i128 {
        self.sp.get()
    }

    #[inline]
    pub fn set_sp(&self, v: i128) {
        self.sp.set(v)
    }

    #[inline]
    pub fn ld(&self, a: i128, n: usize, signed: bool) -> i128 {
        let v = self.mem.borrow_mut().ld(a as u64, n);
        if signed { s(v as i128, 8 * n as u32) } else { v as i128 }
    }

    #[inline]
    pub fn st(&self, a: i128, n: usize, v: i128) {
        let b = (v as u128).to_le_bytes();
        self.mem.borrow_mut().write(a as u64, &b[..n]);
    }

    pub fn ldf(&self, a: i128, n: usize) -> f64 {
        let v = self.mem.borrow_mut().ld(a as u64, n);
        if n == 4 { f32::from_bits(v as u32) as f64 } else { f64::from_bits(v as u64) }
    }

    pub fn stf(&self, a: i128, n: usize, v: f64) {
        let mut m = self.mem.borrow_mut();
        if n == 4 { m.write(a as u64, &(v as f32).to_le_bytes()) } else { m.write(a as u64, &v.to_le_bytes()) }
    }

    pub fn memset(&self, d: i128, v: i128, n: i128) -> i128 {
        self.mem.borrow_mut().write(d as u64, &vec![v as u8; n as usize]);
        d
    }

    pub fn memcpy(&self, d: i128, src: i128, n: i128) -> i128 {
        let mut m = self.mem.borrow_mut();
        let b = m.read(src as u64, n as usize);
        m.write(d as u64, &b);
        d
    }

    /// A string constant's address: placed on first use, after the ones before it (compiler.Machine.cstring).
    pub fn cstring(&self, s: &[u8]) -> i128 {
        let mut st = self.strings.borrow_mut();
        if let Some(&a) = st.0.get(s) {
            return a;
        }
        let a = Self::STRINGS + st.1;
        st.1 += s.len() as u64;
        st.0.insert(s.to_vec(), a as i128);
        drop(st);
        self.mem.borrow_mut().write(a, s);
        a as i128
    }

    /// A function's string constants, placed on its first call as the reference engine (compiler.py) places them
    /// when it compiles it (generate.py `placed_strings`).
    pub fn place(&self, va: i128, strings: &[&[u8]]) {
        if self.placed.borrow_mut().insert(va as u64) {
            for s in strings {
                self.cstring(s);
            }
        }
    }

    /// An indirect call: a stand-in, else a translated function.
    pub fn call(&self, target: i128, args: &[i128]) -> Res {
        let t = target as u64;
        if let Some(r) = self.hooks.hook(self, t, args) {
            return r;
        }
        match self.build.func(t) {
            Some(f) => f(self, args),
            None => self.untranslated(target),
        }
    }

    /// A call to a stand-in by address.
    pub fn hook(&self, target: i128, args: &[i128]) -> Res {
        match self.hooks.hook(self, target as u64, args) {
            Some(r) => r,
            None => Err(Error::Untranslated(target as u64, "no stand-in")),
        }
    }

    /// A call to an import by name (locks, qsort).
    pub fn hook_name(&self, name: &str, args: &[i128]) -> Res {
        match self.hooks.hook_name(self, name, args) {
            Some(r) => r,
            None => Err(Error::Other(format!("no stand-in for the import {name}"))),
        }
    }

    pub fn untranslated(&self, target: i128) -> Res {
        Err(Error::Untranslated(target as u64, "outside the translated loaders and has no stand-in"))
    }

    pub fn fail(&self, what: &'static str) -> Res {
        Err(Error::Unrunnable(what))
    }
}
