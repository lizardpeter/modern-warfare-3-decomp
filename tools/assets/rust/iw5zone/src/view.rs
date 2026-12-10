//! Named views of loaded assets: a port of tools/assets/view.py. The memory the loaders filled, read through the
//! Xbox 360 PDB's types at the Store's x64 offsets (layouts_gen.rs, generated from layout.py and store_types.h),
//! pointers followed as the loaders laid the data out:
//!
//! - how many elements a pointer points at comes from what the loaders loaded for that field (State::field_sizes),
//!   over the element size; for a pointer the loaders did not load (an alias), from the allocation holding it. A
//!   size that is not a whole number of elements is a layout mismatch (View::mismatches).
//! - a pointer to another asset's header becomes {"asset", "name"}.
//! - data reached a second time becomes {"ref": address}; `void *` data {"blob": address, "size": n}; arrays over
//!   64 KiB are described ({"at", "count", "type"}) and read with View::elements.
//! - unions another field chooses, and variable-length tails, are read the way the Store loaders read them (their
//!   docs cite the loaders).
//!
//! Value for value the same as view.py: tests/assets/views_check.py compares every asset's JSON. Ported from
//! lizardpeter/black-ops-2-decomp's t6zone view.rs.

use std::collections::{BTreeMap, HashMap, HashSet};
use std::fmt::Write as _;

use crate::layouts_gen::*;
use crate::loaders_gen::stand_ins::ASSET_TYPES;
use crate::rt::Mem;
use crate::zone::{State, cstr};

/// A JSON value. Objects keep their keys in insertion order (view.py's dicts).
#[derive(Clone, Debug, PartialEq)]
pub enum Value {
    Null,
    Bool(bool),
    Int(i128),
    Float(f64),
    Str(String),
    List(Vec<Value>),
    Map(Vec<(String, Value)>),
}

impl Value {
    pub fn map(pairs: Vec<(&str, Value)>) -> Value {
        Value::Map(pairs.into_iter().map(|(k, v)| (k.to_string(), v)).collect())
    }

    pub fn get(&self, key: &str) -> Option<&Value> {
        match self {
            Value::Map(m) => m.iter().find(|(k, _)| k == key).map(|(_, v)| v),
            _ => None,
        }
    }

    pub fn as_list(&self) -> Vec<&Value> {
        match self {
            Value::List(v) => v.iter().collect(),
            Value::Null => vec![],
            x => vec![x],
        }
    }

    pub fn as_str(&self) -> Option<&str> {
        match self {
            Value::Str(s) => Some(s),
            _ => None,
        }
    }

    pub fn as_f64(&self) -> Option<f64> {
        match self {
            Value::Float(x) => Some(*x),
            Value::Int(v) => Some(*v as f64),
            _ => None,
        }
    }

    /// `get(key)` as an integer (0 when absent).
    pub fn int(&self, key: &str) -> i128 {
        self.get(key).and_then(Value::as_int).unwrap_or(0)
    }

    pub fn as_int(&self) -> Option<i128> {
        match self {
            Value::Int(v) => Some(*v),
            Value::Bool(b) => Some(*b as i128),
            _ => None,
        }
    }

    /// JSON text, as Python's json module would parse it (NaN and infinities as Python writes them).
    pub fn to_json(&self, out: &mut String) {
        match self {
            Value::Null => out.push_str("null"),
            Value::Bool(b) => out.push_str(if *b { "true" } else { "false" }),
            Value::Int(v) => {
                let _ = write!(out, "{v}");
            }
            Value::Float(f) => {
                if f.is_nan() {
                    out.push_str("NaN")
                } else if f.is_infinite() {
                    out.push_str(if *f > 0.0 { "Infinity" } else { "-Infinity" })
                } else {
                    let _ = write!(out, "{f:?}");
                }
            }
            Value::Str(s) => json_str(s, out),
            Value::List(l) => {
                out.push('[');
                for (i, v) in l.iter().enumerate() {
                    if i > 0 {
                        out.push_str(", ");
                    }
                    v.to_json(out);
                }
                out.push(']');
            }
            Value::Map(m) => {
                out.push('{');
                for (i, (k, v)) in m.iter().enumerate() {
                    if i > 0 {
                        out.push_str(", ");
                    }
                    json_str(k, out);
                    out.push_str(": ");
                    v.to_json(out);
                }
                out.push('}');
            }
        }
    }
}

fn json_str(s: &str, out: &mut String) {
    out.push('"');
    for c in s.chars() {
        match c {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c if (c as u32) < 0x20 || (0x7F..0xA0).contains(&(c as u32)) => {
                let _ = write!(out, "\\u{:04x}", c as u32);
            }
            c => out.push(c),
        }
    }
    out.push('"');
}

/// Bytes as latin-1 text (view.py decodes every string so).
fn latin1(b: &[u8]) -> String {
    b.iter().map(|&c| c as char).collect()
}

fn hex(a: u64) -> Value {
    Value::Str(format!("{a:X}"))
}


pub fn ty(t: u16) -> Ty {
    TYPES[t as usize].0
}

pub fn sizeof(t: u16) -> u64 {
    TYPES[t as usize].1 as u64
}

/// A struct's field by name.
pub fn field(s: u16, name: &str) -> &'static Field {
    STRUCTS[s as usize].fields.iter().find(|f| f.name == name).unwrap_or_else(|| panic!("{}.{name}", STRUCTS[s as usize].name))
}

pub fn struct_id(name: &str) -> Option<u16> {
    STRUCTS.iter().position(|s| s.name == name).map(|i| i as u16)
}

const INLINE_LIMIT: u64 = 1 << 16;

/// The item types whose typeData is an edit field (140104130's mask 0xC74E11 over types below 0x18).
fn edit_field_type(t: i128) -> bool {
    (0..0x18).contains(&t) && (0xC74E11u32 >> t) & 1 != 0
}

pub struct View<'z> {
    pub z: &'z State,
    pub mem: &'z mut Mem,
    starts: Vec<u64>,
    headers: HashMap<u64, &'static str>,
    /// (struct, field) -> (bytes the loaders loaded, element size): a size that is not a whole number of elements
    pub mismatches: BTreeMap<(&'static str, &'static str), (u64, u64)>,
    seen: HashSet<(u64, u16)>,
}

type Owner = Option<(&'static str, &'static str)>;

impl<'z> View<'z> {
    pub fn new(z: &'z State, mem: &'z mut Mem) -> View<'z> {
        let mut starts: Vec<u64> = z.allocations.keys().copied().collect();
        starts.sort_unstable();
        let mut headers = HashMap::new();
        for &(t, h) in &z.linked {
            headers.entry(h).or_insert(ASSET_TYPES[t as usize]);
        }
        View { z, mem, starts, headers, mismatches: BTreeMap::new(), seen: HashSet::new() }
    }

    // --- memory ---
    pub fn rd(&mut self, a: u64, n: usize) -> Vec<u8> {
        self.mem.read(a, n)
    }

    pub fn u64(&mut self, a: u64) -> u64 {
        self.mem.q(a)
    }

    pub fn cstr(&mut self, a: u64) -> String {
        latin1(&cstr(self.mem, a))
    }

    fn allocation(&self, p: u64) -> Option<(u64, u64)> {
        let i = self.starts.partition_point(|&s| s <= p);
        if i == 0 {
            return None;
        }
        let s = self.starts[i - 1];
        let (size, _) = self.z.allocations[&s];
        (p < s + size).then_some((s, size))
    }

    // --- assets ---
    /// (type name, asset name, header, header struct) of each asset in the zone's list, filtered.
    pub fn assets(&mut self, kind: Option<&str>, name: Option<&str>) -> Vec<(&'static str, Option<String>, u64, Option<u16>)> {
        let mut out = Vec::new();
        for &(t, h) in &self.z.assets {
            let k = ASSET_TYPES[t as usize];
            if kind.is_some_and(|x| x != k) {
                continue;
            }
            let st = HEADER_STRUCTS.iter().find(|(n, _)| *n == k).map(|&(_, s)| s);
            let n = self.asset_name(k, h);
            if name.is_some() && n.as_deref() != name {
                continue;
            }
            out.push((k, n, h, st));
        }
        out
    }

    /// The asset's name where DB_GetXAssetName (1400F4750) reads it: each type's handler reads one pointer field of
    /// the header (zone::State::name_at).
    pub fn asset_name(&mut self, kind: &str, h: u64) -> Option<String> {
        if h == 0 || !HEADER_STRUCTS.iter().any(|(n, _)| *n == kind) {
            return None;
        }
        let t = ASSET_TYPES.iter().position(|&k| k == kind)?;
        let off = self.z.name_at.get(t).copied().flatten()?;
        let p = self.u64(h + off);
        if p != 0 { Some(self.cstr(p)) } else { None }
    }

    pub fn asset(&mut self, kind: &str, h: u64, depth: i64) -> Value {
        let s = HEADER_STRUCTS.iter().find(|(n, _)| *n == kind).unwrap().1;
        let t = struct_type(s);
        self.seen = HashSet::from([(h, t)]);
        self.value(t, h, depth, None)
    }

    // --- values ---
    /// The n elements of type t at p (for an array the views describe instead of reading).
    pub fn elements(&mut self, t: u16, p: u64, n: u64, depth: i64) -> Vec<Value> {
        let es = sizeof(t);
        (0..n).map(|i| self.value(t, p + i * es, depth, None)).collect()
    }

    pub fn value(&mut self, t: u16, a: u64, depth: i64, owner: Owner) -> Value {
        match ty(t) {
            Ty::Int { size, signed } => Value::Int(int(&self.rd(a, size as usize), signed)),
            Ty::Enum(size) => Value::Int(int(&self.rd(a, size as usize), true)),
            Ty::Bool => Value::Bool(self.rd(a, 1)[0] != 0),
            Ty::Float(4) => Value::Float(f32::from_le_bytes(self.rd(a, 4).try_into().unwrap()) as f64),
            Ty::Float(_) => Value::Float(f64::from_le_bytes(self.rd(a, 8).try_into().unwrap())),
            Ty::Array(e, n) => {
                if e == T_CHAR {
                    // char[n]: a string
                    let raw = self.rd(a, n as usize);
                    let end = raw.iter().position(|&c| c == 0).unwrap_or(raw.len());
                    return Value::Str(latin1(&raw[..end]));
                }
                let es = sizeof(e);
                Value::List((0..n as u64).map(|i| self.value(e, a + i * es, depth, owner)).collect())
            }
            Ty::Struct(s) => self.struct_(s, a, depth),
            Ty::Ptr(target) => {
                let p = self.u64(a);
                self.pointer(target, p, depth, owner, Some(a))
            }
            Ty::Void => Value::Null,
        }
    }

    fn struct_(&mut self, s: u16, a: u64, depth: i64) -> Value {
        match s {
            S_MATERIALTECHNIQUE => return self.material_technique(a, depth),
            S_MATERIALSHADERARGUMENT => return self.shader_argument(a, depth),
            S_MATERIALTEXTUREDEF => return self.texture_def(a, depth),
            S_SOUNDFILE => return self.sound_file(a, depth),
            S_XANIMPARTS => return self.xanim_parts(a, depth),
            S_FXELEMDEF => return self.fx_elem_def(a, depth),
            S_ITEMDEF_T => return self.item_def(a, depth),
            S_PATHNODE_TREE_T => return self.pathnode_tree(a, depth),
            _ => {}
        }
        let st = &STRUCTS[s as usize];
        match st.mode {
            Mode::Opaque => Value::map(vec![("bytes", Value::Str(hexbytes(&self.rd(a, st.size as usize))))]),
            Mode::Unknown => Value::map(vec![
                ("bytes", Value::Str(hexbytes(&self.rd(a, st.size as usize)))),
                ("layout", Value::Str("unknown".into())),
            ]),
            Mode::Fields => self.plain_struct(s, a, depth, &[]),
        }
    }

    fn plain_struct(&mut self, s: u16, a: u64, depth: i64, skip: &[&str]) -> Value {
        let st = &STRUCTS[s as usize];
        if st.mode != Mode::Fields {
            return Value::map(vec![
                ("bytes", Value::Str(hexbytes(&self.rd(a, st.size as usize)))),
                ("layout", Value::Str("unknown".into())),
            ]);
        }
        if st.union {
            let f = &st.fields[st.union_member as usize];
            return self.value(f.ty, a + f.offset as u64, depth, Some((st.name, f.name)));
        }
        let mut out = Vec::new();
        let mut done = HashSet::new();
        for f in st.fields {
            if skip.contains(&f.name) {
                continue;
            }
            if let Some((pos, width)) = f.bits {
                let word = u32::from_le_bytes(self.rd(a + f.offset as u64, 4).try_into().unwrap()) as u64;
                out.push((f.name.to_string(), Value::Int(((word >> pos) & ((1u64 << width) - 1)) as i128)));
                continue;
            }
            if done.contains(&f.offset) && matches!(ty(f.ty), Ty::Ptr(_)) {
                continue; // an anonymous union's other name for the same pointer
            }
            done.insert(f.offset);
            let v = self.value(f.ty, a + f.offset as u64, depth, Some((st.name, f.name)));
            out.push((f.name.to_string(), v));
        }
        Value::Map(out)
    }

    fn pointer(&mut self, t: u16, p: u64, depth: i64, owner: Owner, at: Option<u64>) -> Value {
        if p == 0 {
            return Value::Null;
        }
        if t == T_CHAR {
            return Value::Str(self.cstr(p));
        }
        if let Some(&kind) = self.headers.get(&p) {
            let name = self.asset_name(kind, p);
            return Value::map(vec![("asset", Value::Str(kind.into())), ("name", opt_str(name))]);
        }
        // how much the loaders loaded for this field; else the allocation that starts or holds p
        let (size, exact) = match at.and_then(|a| self.z.field_sizes.get(&a).copied()) {
            Some(size) => (size, true),
            None => match self.allocation(p) {
                Some((s, n)) => (s + n - p, false), // an alias: the count is a guess, so it checks nothing
                None => return Value::map(vec![("unresolved", hex(p))]),
            },
        };
        if size == 0 {
            return Value::List(vec![]); // an empty array: its pointer is just where the stream was
        }
        let es = sizeof(t);
        // data reached a second time is a reference; keyed by type too, since a struct and its first field share
        // an address
        if !self.seen.insert((p, t)) {
            return Value::map(vec![("ref", hex(p))]);
        }
        if ty(t) == Ty::Void || (t == T_U8 && size > 4096) {
            return Value::map(vec![("blob", hex(p)), ("size", Value::Int(size as i128))]);
        }
        if es == 0 {
            return Value::map(vec![
                ("blob", hex(p)),
                ("size", Value::Int(size as i128)),
                ("type", Value::Str(TYPES[t as usize].3.into())),
            ]);
        }
        let n = size / es;
        if exact && size % es != 0 {
            if let Some(o) = owner {
                self.mismatches.entry(o).or_insert((size, es));
            }
        }
        if depth <= 0 || n * es > INLINE_LIMIT {
            // large arrays (vertices, indices, lightmaps) stay in memory: View::elements reads them
            return Value::map(vec![("at", hex(p)), ("count", Value::Int(n as i128)), ("type", type_name(t))]);
        }
        if n == 1 {
            return self.value(t, p, depth - 1, owner);
        }
        Value::List((0..n).map(|i| self.value(t, p + i * es, depth - 1, owner)).collect())
    }

    fn get_int(m: &Value, key: &str) -> i128 {
        m.get(key).and_then(Value::as_int).unwrap_or(0)
    }

    fn push(m: &mut Value, key: &str, v: Value) {
        if let Value::Map(pairs) = m {
            pairs.push((key.to_string(), v));
        }
    }

    // --- unions another field chooses, and variable-length tails, read the way the Store loaders read them ---

    /// MaterialTechnique: the header, then passCount passes of MaterialPass right after it (1400FB340).
    fn material_technique(&mut self, a: u64, depth: i64) -> Value {
        let mut out = self.plain_struct(S_MATERIALTECHNIQUE, a, depth, &["passArray"]);
        let es = STRUCTS[S_MATERIALPASS as usize].size as u64;
        let n = Self::get_int(&out, "passCount").max(0) as u64;
        let passes = (0..n).map(|i| self.struct_(S_MATERIALPASS, a + 0x10 + i * es, depth)).collect();
        Self::push(&mut out, "passArray", Value::List(passes));
        out
    }

    /// MaterialShaderArgument: type 1 or 8 points at a 16-byte literal (1400FAFF0); any other type keeps a value in
    /// the union, read as its first 4 bytes.
    fn shader_argument(&mut self, a: u64, depth: i64) -> Value {
        let mut out = self.plain_struct(S_MATERIALSHADERARGUMENT, a, depth, &["u"]);
        let t = Self::get_int(&out, "type");
        let u = if t == 1 || t == 8 {
            let p = self.u64(a + 8);
            let v = if p != 0 {
                let b = self.rd(p, 16);
                Value::List(
                    (0..4).map(|k| Value::Float(f32::from_le_bytes(b[4 * k..4 * k + 4].try_into().unwrap()) as f64)).collect(),
                )
            } else {
                Value::Null
            };
            Value::map(vec![("literalConst", v)])
        } else {
            let b = self.rd(a + 8, 4);
            Value::map(vec![("value", Value::Int(u32::from_le_bytes(b.try_into().unwrap()) as i128))])
        };
        Self::push(&mut out, "u", u);
        out
    }

    /// MaterialTextureDef: semantic 11 is a water map (Load_water_t 140105D30), anything else an image (1400FAB90).
    fn texture_def(&mut self, a: u64, depth: i64) -> Value {
        let mut out = self.plain_struct(S_MATERIALTEXTUREDEF, a, depth, &["u"]);
        let t = if Self::get_int(&out, "semantic") == 11 { T_WATER } else { T_IMAGE };
        let p = self.u64(a + 8);
        let u = self.pointer(t, p, depth, Some(("MaterialTextureDef", "u")), Some(a + 8));
        Self::push(&mut out, "u", u);
        out
    }

    /// SoundFile: type 1 is a loaded sound, anything else a streamed one (1400FCD40).
    fn sound_file(&mut self, a: u64, depth: i64) -> Value {
        let mut out = self.plain_struct(S_SOUNDFILE, a, depth, &["u"]);
        let u = if Self::get_int(&out, "type") == 1 {
            let p = self.u64(a + 8);
            let v = self.pointer(T_LOADED_SOUND, p, depth, Some(("SoundFile", "u")), Some(a + 8));
            Value::map(vec![("loadSnd", v)])
        } else {
            let v = self.struct_(S_STREAMEDSOUND, a + 8, depth);
            Value::map(vec![("streamSnd", v)])
        };
        Self::push(&mut out, "u", u);
        out
    }

    /// view.py `pathnode_tree`: axis 0 or more splits into two child trees, a negative axis is a leaf whose union
    /// holds its nodes (1401056D0).
    fn pathnode_tree(&mut self, a: u64, depth: i64) -> Value {
        let mut out = self.plain_struct(S_PATHNODE_TREE_T, a, depth, &["u"]);
        let u = if Self::get_int(&out, "axis") >= 0 {
            let kids = (0..2u64)
                .map(|k| {
                    let (at, p) = (a + 8 + 8 * k, self.u64(a + 8 + 8 * k));
                    if p != 0 && !self.z.field_sizes.contains_key(&at) {
                        // an alias to a tree already loaded: a reference, not the rest of its array
                        return Value::map(vec![("ref", hex(p))]);
                    }
                    self.pointer(T_PATHNODE_TREE, p, depth - 1, Some(("pathnode_tree_t", "child")), Some(at))
                })
                .collect();
            Value::map(vec![("child", Value::List(kids))])
        } else {
            let v = self.struct_(S_PATHNODE_TREE_NODES_T, a + 8, depth);
            Value::map(vec![("s", v)])
        };
        Self::push(&mut out, "u", u);
        out
    }

    fn ints(&mut self, a: u64, n: u64, width: usize, signed: bool) -> Value {
        if a == 0 || n == 0 {
            return Value::List(vec![]);
        }
        let b = self.rd(a, n as usize * width);
        Value::List(b.chunks(width).map(|c| Value::Int(int(c, signed))).collect())
    }

    fn f32s(&mut self, a: u64, n: usize) -> Value {
        let b = self.rd(a, 4 * n);
        Value::List(b.chunks(4).map(|c| Value::Float(f32::from_le_bytes(c.try_into().unwrap()) as f64)).collect())
    }

    /// One delta track (140101720's three kinds, 140101860, 140101900, 140101C80); view.py `_anim_track`.
    fn anim_track(&mut self, a: u64, numframes: i128, frame_bytes: u64, frame_width: usize, small: bool) -> Value {
        if a == 0 {
            return Value::Null;
        }
        let size = u16::from_le_bytes(self.rd(a, 2).try_into().unwrap()) as u64;
        let mut out = vec![("size".to_string(), Value::Int(size as i128))];
        let u = a + 8;
        let width = if numframes < 0x100 { 1 } else { 2 };
        let ptr_at;
        if small {
            let small_trans = self.rd(a + 2, 1)[0];
            out.push(("smallTrans".into(), Value::Int(small_trans as i128)));
            if size == 0 {
                out.push(("frame0".into(), self.f32s(u, 3)));
                return Value::Map(out);
            }
            out.push(("mins".into(), self.f32s(u, 3)));
            out.push(("size3".into(), self.f32s(u + 12, 3)));
            ptr_at = u + 0x18;
            let fw = if small_trans != 0 { 1 } else { 2 };
            let p = self.u64(ptr_at);
            out.push(("frames".into(), self.ints(p, 3 * (size + 1), fw, false)));
        } else {
            if size == 0 {
                out.push(("frame0".into(), self.ints(u, frame_bytes / frame_width as u64, frame_width, true)));
                return Value::Map(out);
            }
            ptr_at = u;
            let p = self.u64(ptr_at);
            out.push(("frames".into(), self.ints(p, (size + 1) * frame_bytes / frame_width as u64, frame_width, true)));
        }
        out.push(("indices".into(), self.ints(ptr_at + 8, size + 1, width, false)));
        Value::Map(out)
    }

    /// XAnimParts: indices are bytes when numframes < 256, else u16 (140101BE0); the delta part's tracks
    /// (140101720) are variable-length (anim_track).
    fn xanim_parts(&mut self, a: u64, depth: i64) -> Value {
        let mut out = self.plain_struct(S_XANIMPARTS, a, depth, &["indices", "deltaPart"]);
        let n = Self::get_int(&out, "numframes");
        let p = self.u64(a + 0x70);
        let count = Self::get_int(&out, "indexCount").max(0) as u64;
        let indices = if p != 0 { self.ints(p, count, if n < 0x100 { 1 } else { 2 }, false) } else { Value::Null };
        Self::push(&mut out, "indices", indices);
        let d = self.u64(a + 0x80);
        let delta = if d != 0 {
            let (pt, pq2, pq) = (self.u64(d), self.u64(d + 8), self.u64(d + 0x10));
            let trans = self.anim_track(pt, n, 12, 4, true);
            let quat2 = self.anim_track(pq2, n, 4, 2, false);
            let quat = self.anim_track(pq, n, 8, 2, false);
            Value::map(vec![("trans", trans), ("quat2", quat2), ("quat", quat)])
        } else {
            Value::Null
        };
        Self::push(&mut out, "deltaPart", delta);
        out
    }

    /// One FxElemVisuals by the element type, as 1400F74D0 loads it: 7 a model, 12 an effect named by a string, 10 a
    /// sound alias name, 9 a light, 8 nothing, anything else a material.
    fn fx_visual(&mut self, elem_type: i128, a: u64, depth: i64, owner: Owner) -> Value {
        let p = self.u64(a);
        if elem_type == 8 {
            return Value::Null;
        }
        if elem_type == 10 || elem_type == 12 {
            let s = if p != 0 { Value::Str(self.cstr(p)) } else { Value::Null };
            return Value::map(vec![(if elem_type == 12 { "effect" } else { "soundName" }, s)]);
        }
        let kind = match elem_type {
            7 => T_XMODEL,
            9 => T_LIGHTDEF,
            _ => T_MATERIAL,
        };
        self.pointer(kind, p, depth, owner, Some(a))
    }

    /// FxElemDef: visuals (+0xC8) by elemType (+0xB0) and visualCount (+0xB1) as 1400F7260 loads them, extended
    /// (+0x110) by elemType as 1400F73D0 loads it.
    fn fx_elem_def(&mut self, a: u64, depth: i64) -> Value {
        let mut out = self.plain_struct(S_FXELEMDEF, a, depth, &["visuals", "extended"]);
        let (t, n) = (Self::get_int(&out, "elemType"), Self::get_int(&out, "visualCount"));
        let at = a + 0xC8;
        let owner = Some(("FxElemDef", "visuals"));
        let visuals = if t == 11 {
            let p = self.u64(at);
            self.pointer(T_FXMARKVISUALS, p, depth, owner, Some(at))
        } else if n < 2 {
            self.fx_visual(t, at, depth, owner)
        } else {
            let p = self.u64(at);
            if p == 0 {
                Value::Null
            } else {
                Value::List((0..n as u64).map(|i| self.fx_visual(t, p + 8 * i, depth, owner)).collect())
            }
        };
        Self::push(&mut out, "visuals", visuals);
        let ext = match t {
            3 => Some(("trailDef", T_TRAILDEF)),
            6 => Some(("sparkFountainDef", T_SPARKFOUNTAINDEF)),
            9 => Some(("spotLightDef", T_SPOTLIGHTDEF)),
            _ => None,
        };
        let p = self.u64(a + 0x110);
        let extended = match ext {
            Some((name, kind)) if p != 0 => {
                let v = self.pointer(kind, p, depth, Some(("FxElemDef", "extended")), Some(a + 0x110));
                Value::map(vec![(name, v)])
            }
            _ => Value::Null,
        };
        Self::push(&mut out, "extended", extended);
        out
    }

    /// itemDef_t: typeData (+0x190) by type (+0xC4), as 140104130 loads it.
    fn item_def(&mut self, a: u64, depth: i64) -> Value {
        let mut out = self.plain_struct(S_ITEMDEF_T, a, depth, &["typeData"]);
        let t = Self::get_int(&out, "type");
        let at = a + 0x190;
        let p = self.u64(at);
        let owner = Some(("itemDef_t", "typeData"));
        let data = if t == 13 {
            let s = if p != 0 { Value::Str(self.cstr(p)) } else { Value::Null };
            Value::map(vec![("enumDvarName", s)])
        } else {
            let kind = match t {
                6 => Some(("listBoxDef_s", T_LISTBOX)),
                12 => Some(("multiDef_s", T_MULTI)),
                20 => Some(("newsTickerDef_s", T_NEWSTICKER)),
                21 => Some(("textScrollDef_s", T_TEXTSCROLL)),
                _ if edit_field_type(t) => Some(("editFieldDef_s", T_EDITFIELD)),
                _ => None,
            };
            match kind {
                Some((name, k)) => {
                    let v = self.pointer(k, p, depth, owner, Some(at));
                    Value::map(vec![(name, v)])
                }
                None => Value::Null,
            }
        };
        Self::push(&mut out, "typeData", data);
        out
    }
}

fn struct_type(s: u16) -> u16 {
    TYPES.iter().position(|e| e.0 == Ty::Struct(s)).expect("a header struct's type is in TYPES") as u16
}

fn type_name(t: u16) -> Value {
    Value::Str(TYPES[t as usize].2.into())
}

fn opt_str(s: Option<String>) -> Value {
    s.map(Value::Str).unwrap_or(Value::Null)
}

fn int(b: &[u8], signed: bool) -> i128 {
    let mut buf = [0u8; 16];
    buf[..b.len()].copy_from_slice(b);
    let v = u128::from_le_bytes(buf) as i128;
    let bits = 8 * b.len() as u32;
    if signed && bits < 128 && (v >> (bits - 1)) & 1 == 1 { v - (1i128 << bits) } else { v }
}

fn hexbytes(b: &[u8]) -> String {
    b.iter().map(|c| format!("{c:02x}")).collect()
}
