//! Loading a zone: what DB_LoadXFile (1400F4F30) does once the XFile is read, and the stand-ins for the calls the
//! loaders make outside the translated range. A port of tools/assets/loaders/load.py (ZoneLoad), with the same
//! memory layout, so a load leaves the same memory as the Python reader's (tests/assets/loaders_gen_check.py) and as
//! the Store exe's own code in the emulator (tests/assets/test_translation.py). stand_ins.py documents each
//! stand-in and why it is faithful for reading a zone.

use std::cell::RefCell;
use std::collections::HashMap;
use std::sync::Arc;

use crate::fastfile::{XFILE_BLOCKS, XFILE_SIZE, parse_xfile};
use crate::loaders_gen::stand_ins as S;
use crate::pe::Image;
use crate::rt::{Build, Error, Hooks, Mem, Res, Rt};

/// A C string of at most about 4 KiB (load.py `_cstr`: 64-byte reads until a terminator or 4096 bytes).
pub fn cstr(m: &mut Mem, mut a: u64) -> Vec<u8> {
    let mut out = Vec::new();
    while a != 0 && out.len() < 4096 {
        let b = m.read(a, 64);
        match b.iter().position(|&c| c == 0) {
            Some(k) => {
                out.extend_from_slice(&b[..k]);
                break;
            }
            None => out.extend_from_slice(&b),
        }
        a += 64;
    }
    out
}

/// What a load produced, besides the memory.
#[derive(Default)]
pub struct State {
    /// the build whose loaders read the zone (rt::Build::id)
    pub build: &'static str,
    pub data: Vec<u8>,
    /// bytes of the zone data read so far
    pub pos: usize,
    pub block_sizes: [u32; XFILE_BLOCKS],
    pub blocks: Vec<u64>,
    /// (type, header) of each asset-list entry, after loading
    pub assets: Vec<(u32, u64)>,
    /// (type, header copy) as each loader linked it
    pub linked: Vec<(u32, u64)>,
    pool: u64,
    pub heap: u64,
    /// script strings, numbered from 1 in the order they are added (SL_GetStringOfSize's stand-in)
    pub script_strings: Vec<Vec<u8>>,
    /// (type, name) asked for by name (sound aliases) and not linked by this load
    pub missing: Vec<(u32, Vec<u8>)>,
    by_name: HashMap<(u32, Vec<u8>), u64>,
    /// where each type's header keeps its name pointer (DB_GetXAssetName's handlers)
    pub name_at: Vec<Option<u64>>,
    /// pointer field address -> bytes the loaders loaded for it: how many elements a pointer has
    pub field_sizes: HashMap<u64, u64>,
    /// address -> (size, block) of every Load_Stream that allocated
    pub allocations: HashMap<u64, (u64, u32)>,
    /// image name -> its loaded data (GfxImageLoadDef and pixels), when it has any (stand_ins.CREATE_TEXTURE)
    pub textures: HashMap<String, Vec<u8>>,
}

pub struct Loader {
    pub state: RefCell<State>,
}

fn i(v: i128) -> u64 {
    v as u64
}

fn arg(args: &[i128], k: usize) -> i128 {
    args.get(k).copied().unwrap_or(0)
}

/// A translated function called directly, as load.py's `_direct` (not through the stand-ins).
fn direct(r: &Rt, va: u64, args: &[i128]) -> Res {
    match r.build.func(va) {
        Some(f) => f(r, args),
        None => r.untranslated(va as i128),
    }
}

impl Loader {
    fn read(&self, r: &Rt, dst: u64, size: u32) -> Res {
        let mut st = self.state.borrow_mut();
        let (pos, n) = (st.pos, size as usize);
        if pos + n > st.data.len() {
            return Err(Error::Eof(format!("zone ends at {:#x}; read of {size:#x} at {pos:#x}", st.data.len())));
        }
        if dst != 0 {
            r.mem.borrow_mut().write(dst, &st.data[pos..pos + n]);
        }
        st.pos += n;
        Ok(0)
    }

    fn load_stream(&self, r: &Rt, args: &[i128]) -> Res {
        let start = arg(args, 0) & 0xFF;
        let ptr = i(arg(args, 1));
        let size = (arg(args, 2) & 0xFFFF_FFFF) as u64;
        if start != 0 && size < 0x8000_0000 {
            let mut m = r.mem.borrow_mut();
            let block = m.d(r.build.g_stream_block);
            // an empty array's pointer is only where the stream was: the store is used up either way
            let field = m.last_store.remove(&ptr);
            drop(m);
            let mut st = self.state.borrow_mut();
            if let Some(f) = field {
                st.field_sizes.insert(f, size);
            }
            if size != 0 {
                st.allocations.insert(ptr, (size, block));
            }
        }
        direct(r, r.build.load_stream, args)
    }

    /// Load_Texture's creation (stand_ins.CREATE_TEXTURE): records the image's loaded data, keyed by its name, then
    /// runs the translated no-renderer path (load.py `_texture`).
    fn texture(&self, r: &Rt, args: &[i128]) -> Res {
        let (slot, img) = (i(arg(args, 0)), i(arg(args, 1)));
        let found = {
            let mut m = r.mem.borrow_mut();
            let ld = m.q(slot);
            let size = if ld != 0 { m.d(ld + 0xC) as i32 } else { 0 };
            if size > 0 {
                let p = m.q(img + 0x20);
                let name: String = cstr(&mut m, p).iter().map(|&c| c as char).collect();
                Some((name, m.read(ld, 0x10 + size as usize)))
            } else {
                None
            }
        };
        if let Some((name, data)) = found {
            self.state.borrow_mut().textures.insert(name, data);
        }
        direct(r, r.build.create_texture, args)
    }

    /// DB_GetXAssetTypeSize's handler for the type: `mov eax, <size>; ret` (B8 imm32 C3).
    fn header_size(m: &mut Mem, b: &Build, t: u32) -> Result<u64, Error> {
        let f = m.q(b.size_handlers + 8 * t as u64);
        let code = m.read(f, 6);
        if f == 0 || code[0] != 0xB8 || code[5] != 0xC3 {
            return Err(Error::Other(format!("size handler of type {t} is not mov eax, imm32; ret: {code:02x?}")));
        }
        Ok(u32::from_le_bytes(code[1..5].try_into().unwrap()) as u64)
    }

    /// Where DB_GetXAssetName's handler for the type reads the name (stand_ins.name_offsets).
    fn name_offset(m: &mut Mem, b: &Build, t: u32) -> Option<u64> {
        let h = m.q(b.name_handlers + 8 * t as u64);
        if h == 0 {
            return None;
        }
        let code = m.read(h, 8);
        if code[..6] == [0x48, 0x8b, 0x01, 0x48, 0x8b, 0x00] {
            return Some(0);
        }
        if code[..6] == [0x48, 0x8b, 0x01, 0x48, 0x8b, 0x40] {
            return Some(code[6] as u64);
        }
        None
    }

    fn link(&self, r: &Rt, args: &[i128]) -> Res {
        let t = (arg(args, 0) & 0xFFFF_FFFF) as u32;
        let mut m = r.mem.borrow_mut();
        let header = m.q(i(arg(args, 1)));
        let size = Self::header_size(&mut m, r.build, t)?;
        let mut st = self.state.borrow_mut();
        // as zone_emu's: 16-aligned, a 0x10-byte entry (type, copy) and the copy right after it
        st.pool = (st.pool + 15) & !15;
        let (e, copy) = (st.pool, st.pool + 0x10);
        st.pool = copy + size;
        let b = m.read(header, size as usize);
        m.write(copy, &b);
        let moved: Vec<u64> = st.field_sizes.keys().copied().filter(|&f| header <= f && f < header + size).collect();
        for f in moved {
            let v = st.field_sizes.remove(&f).unwrap();
            st.field_sizes.insert(copy + f - header, v);
        }
        m.set_q(e, t as u64);
        m.set_q(e + 8, copy);
        st.linked.push((t, copy));
        if let Some(off) = st.name_at.get(t as usize).copied().flatten() {
            let p = m.q(copy + off);
            let mut name = cstr(&mut m, p);
            let skip = name.iter().take_while(|&&c| c == b',').count();
            name.drain(..skip);
            name.make_ascii_lowercase();
            st.by_name.insert((t, name), copy);
        }
        Ok(e as i128)
    }

    fn find(&self, r: &Rt, args: &[i128]) -> Res {
        let t = (arg(args, 0) & 0xFFFF_FFFF) as u32;
        let name = cstr(&mut r.mem.borrow_mut(), i(arg(args, 1)));
        let mut st = self.state.borrow_mut();
        let header = st.by_name.get(&(t, name.to_ascii_lowercase())).copied().unwrap_or(0);
        if header == 0 {
            st.missing.push((t, name));
        }
        Ok(header as i128)
    }

    fn sl(&self, r: &Rt, args: &[i128]) -> Res {
        let text = cstr(&mut r.mem.borrow_mut(), i(arg(args, 0)));
        let mut st = self.state.borrow_mut();
        st.script_strings.push(text);
        Ok(st.script_strings.len() as i128)
    }

    fn malloc(&self, args: &[i128]) -> Res {
        let mut st = self.state.borrow_mut();
        st.heap = (st.heap + 15) & !15;
        let a = st.heap;
        st.heap = st.heap.wrapping_add(i(arg(args, 0)));
        Ok(a as i128)
    }

    fn strstr(&self, r: &Rt, args: &[i128]) -> Res {
        let mut m = r.mem.borrow_mut();
        let hay = cstr(&mut m, i(arg(args, 0)));
        let needle = cstr(&mut m, i(arg(args, 1)));
        Ok(match hay.windows(needle.len().max(1)).position(|w| w == needle.as_slice()) {
            _ if needle.is_empty() => arg(args, 0),
            Some(k) => arg(args, 0) + k as i128,
            None => 0,
        })
    }
}

impl Hooks for Loader {
    fn hook(&self, r: &Rt, target: u64, args: &[i128]) -> Option<Res> {
        let b = r.build;
        Some(match target {
            t if t == b.read => self.read(r, i(arg(args, 0)), (arg(args, 1) & 0xFFFF_FFFF) as u32),
            t if t == b.load_stream => self.load_stream(r, args),
            t if t == b.create_texture => self.texture(r, args),
            t if t == b.link_asset => self.link(r, args),
            t if t == b.find_asset => self.find(r, args),
            t if t == b.sl_get_string => self.sl(r, args),
            _ if b.skipped.contains(&target) => Ok(0),
            _ => return None,
        })
    }

    fn hook_name(&self, r: &Rt, name: &str, args: &[i128]) -> Option<Res> {
        if S::NO_OPS.contains(&name) {
            return Some(Ok(0));
        }
        Some(match name {
            "malloc" => self.malloc(args),
            "free" => Ok(0),
            "strstr" => self.strstr(r, args),
            "strlen" => Ok(cstr(&mut r.mem.borrow_mut(), i(arg(args, 0))).len() as i128),
            "tolower" => {
                let c = arg(args, 0);
                Ok(if (65..=90).contains(&(c & 0xFF)) { c | 0x20 } else { c })
            }
            _ => return None,
        })
    }
}

/// A finished load: the stand-ins' record and the memory.
pub struct ZoneLoad {
    pub state: State,
    pub mem: Mem,
}

/// Load zone data (the inflated fastfile: XFile header first) with multiplayer's translated loaders.
pub fn load(image: Arc<Image>, data: Vec<u8>) -> Result<ZoneLoad, Error> {
    load_build(image, &crate::loaders_gen::BUILD, data)
}

/// Load zone data with a build's translated loaders (`rt::build_of` names the build of an exe); the image must be
/// that build's exe.
pub fn load_build(image: Arc<Image>, build: &'static Build, data: Vec<u8>) -> Result<ZoneLoad, Error> {
    if data.len() < XFILE_SIZE {
        return Err(Error::Eof("zone data shorter than the XFile header".into()));
    }
    let xfile = parse_xfile(&data);
    let loader = Loader {
        state: RefCell::new(State {
            build: build.id,
            data,
            pos: XFILE_SIZE, // the XFile header is read by DB_LoadXFile before the blocks exist
            block_sizes: xfile.block_size,
            pool: S::LINK_POOL,
            heap: S::HEAP,
            ..Default::default()
        }),
    };
    let r = Rt::new(Mem::new(Some(image)), &loader, build);
    {
        let mut m = r.mem.borrow_mut();
        let name_at = (0..S::ASSET_TYPES.len() as u32).map(|t| Loader::name_offset(&mut m, build, t)).collect();
        loader.state.borrow_mut().name_at = name_at;
    }
    run(&r, &loader)?;
    let mem = r.mem.into_inner();
    Ok(ZoneLoad { state: loader.state.into_inner(), mem })
}

/// DB_LoadXFile's tail (1400F4F30), as load.py `run`.
fn run(r: &Rt, loader: &Loader) -> Result<(), Error> {
    let table = S::POOL + 0x1000;
    let sizes = loader.state.borrow().block_sizes;
    let mut blocks = Vec::new();
    {
        let mut m = r.mem.borrow_mut();
        for (k, &(at, v)) in r.build.dvars.iter().enumerate() {
            // a dvar_t with only its current value set
            let dvar = S::DVAR_AT + 0x80 * k as u64;
            m.set_q(dvar + 0x10, v);
            m.set_q(at, dvar);
        }
        let mut addr = S::BLOCKS;
        for (k, &size) in sizes.iter().enumerate() {
            blocks.push(addr);
            m.set_q(table + 16 * k as u64, addr);
            m.set_q(table + 16 * k as u64 + 8, size as u64);
            addr += (size as u64 + 0x10000 + 0xFFFF) & !0xFFFF;
        }
    }
    loader.state.borrow_mut().blocks = blocks;
    direct(r, r.build.init_streams, &[table as i128])?;
    let lst = r.build.asset_list;
    r.mem.borrow_mut().set_q(r.build.g_asset_list, lst);
    loader.read(r, lst, S::XASSETLIST_SIZE as u32)?;
    direct(r, r.build.push_stream, &[3])?;
    r.mem.borrow_mut().set_q(r.build.g_script_string_list, lst);
    direct(r, r.build.load_script_string_list, &[0])?;
    direct(r, r.build.pop_stream, &[])?;
    direct(r, r.build.push_stream, &[3])?;
    let assets_ptr = r.mem.borrow_mut().q(lst + 0x18);
    if assets_ptr != 0 {
        let p = i(direct(r, r.build.alloc_stream_pos_8, &[])?);
        let count = {
            let mut m = r.mem.borrow_mut();
            m.set_q(lst + 0x18, p);
            m.d(lst + 0x10) as u64
        };
        direct(r, r.build.load_stream, &[1, p as i128, (count << 4) as i128])?;
        for k in 0..count {
            let a = p + 16 * k;
            r.mem.borrow_mut().set_q(r.build.g_var_xasset, a);
            direct(r, r.build.load_xasset, &[0])?;
            let entry = {
                let mut m = r.mem.borrow_mut();
                (m.d(a), m.q(a + 8))
            };
            loader.state.borrow_mut().assets.push(entry);
        }
    }
    direct(r, r.build.pop_stream, &[])?;
    Ok(())
}
