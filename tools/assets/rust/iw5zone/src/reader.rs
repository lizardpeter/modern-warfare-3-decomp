//! Field access by name through the Store layouts, for the readers (xmodel.rs, material.rs, ...): Python's
//! xmodel.Reader.

use crate::layouts_gen::Ty;
use crate::view::{Value, View, field, struct_id, ty};

pub fn sid(name: &str) -> u16 {
    struct_id(name).unwrap_or_else(|| panic!("{name} is not in layouts_gen.rs"))
}

/// A float rounded to single precision, as the game's float arithmetic rounds (xanim.py `f32`).
pub fn f32r(x: f64) -> f64 {
    x as f32 as f64
}

pub fn floats(v: impl IntoIterator<Item = f64>) -> Value {
    Value::List(v.into_iter().map(Value::Float).collect())
}

pub fn ints(v: impl IntoIterator<Item = i128>) -> Value {
    Value::List(v.into_iter().map(Value::Int).collect())
}

pub fn opt_str(s: Option<String>) -> Value {
    s.map(Value::Str).unwrap_or(Value::Null)
}

impl<'z> View<'z> {
    /// An integer or pointer field (a pointer's value, not followed).
    pub fn u(&mut self, st: &str, name: &str, a: u64) -> i128 {
        let f = field(sid(st), name);
        match ty(f.ty) {
            Ty::Ptr(_) => self.u64(a + f.offset as u64) as i128,
            _ => self.value(f.ty, a + f.offset as u64, 0, None).as_int().unwrap_or(0),
        }
    }

    /// A float field.
    pub fn fl(&mut self, st: &str, name: &str, a: u64) -> f64 {
        let f = field(sid(st), name);
        match self.value(f.ty, a + f.offset as u64, 0, None) {
            Value::Float(x) => x,
            v => v.as_int().unwrap_or(0) as f64,
        }
    }

    pub fn at(&self, st: &str, name: &str, a: u64) -> u64 {
        a + field(sid(st), name).offset as u64
    }

    pub fn size_of(&self, st: &str) -> u64 {
        crate::layouts_gen::STRUCTS[sid(st) as usize].size as u64
    }

    pub fn floats_at(&mut self, a: u64, n: usize) -> Vec<f64> {
        self.rd(a, 4 * n).chunks(4).map(|c| f32::from_le_bytes(c.try_into().unwrap()) as f64).collect()
    }

    pub fn u16s(&mut self, a: u64, n: usize) -> Vec<u16> {
        if a == 0 || n == 0 {
            return vec![];
        }
        self.rd(a, 2 * n).chunks(2).map(|c| u16::from_le_bytes(c.try_into().unwrap())).collect()
    }

    pub fn i16s(&mut self, a: u64, n: usize) -> Vec<i16> {
        if a == 0 || n == 0 {
            return vec![];
        }
        self.rd(a, 2 * n).chunks(2).map(|c| i16::from_le_bytes(c.try_into().unwrap())).collect()
    }

    /// (asset name, header) of every asset of the type the zone links, once each, in link order.
    pub fn linked(&mut self, kind: &str) -> Vec<(Option<String>, u64)> {
        let t = crate::loaders_gen::stand_ins::ASSET_TYPES.iter().position(|&k| k == kind).unwrap() as u32;
        let mut seen = std::collections::HashSet::new();
        let hs: Vec<u64> = self.z.linked.iter().filter(|&&(tt, h)| tt == t && seen.insert(h)).map(|&(_, h)| h).collect();
        hs.into_iter().map(|h| (self.asset_name(kind, h), h)).collect()
    }
}
