//! Animations (XAnimParts) as key frames per bone, and sampling them as the game does: a port of
//! tools/assets/xanim.py, value for value (tests/assets/readers_check.py compares them, samples included).
//! docs/assets/animations.md has every rule and the code it comes from.

use crate::reader::{f32r, floats, ints, opt_str};
use crate::view::{Value, View};

/// 1403495F0: (float)(int)s * 3.051851e-05, the constant a float
pub fn quat_scale() -> f64 {
    3.051851e-05f32 as f64
}

struct Stream {
    data: Vec<u8>,
    size: usize,
    p: usize,
}

impl Stream {
    fn new(data: Vec<u8>, size: usize) -> Stream {
        Stream { data, size, p: 0 }
    }
    fn raw(&mut self) -> &[u8] {
        let o = self.p * self.size;
        self.p += 1;
        self.data.get(o..o + self.size).unwrap_or(&[0; 4][..self.size])
    }
    fn u(&mut self) -> u64 {
        let b = self.raw();
        b.iter().rev().fold(0u64, |a, &x| (a << 8) | x as u64)
    }
    fn i16(&mut self) -> i64 {
        self.u() as u16 as i16 as i64
    }
    fn f(&mut self) -> f64 {
        f32::from_bits(self.u() as u32) as f64
    }
}

pub struct Key {
    pub frame: i64,
    pub v: Vec<f64>,
}

pub struct Trans {
    pub keys: Vec<Key>,
    /// mins, size and the raw keys, for an animated translation
    pub scaled: Option<([f64; 3], [f64; 3], Vec<[f64; 3]>)>,
}

pub struct Part {
    pub name: Option<String>,
    pub rot: Option<(&'static str, Vec<Key>)>,
    pub trans: Option<Trans>,
}

pub struct Anim {
    pub value: Value,
    pub numframes: i64,
    pub parts: Vec<Part>,
    pub delta_rot: Option<(Vec<Key>, Vec<Vec<f64>>)>,
    pub delta_trans: Option<Trans>,
}

fn keys_value(keys: &[Key]) -> Value {
    Value::List(keys.iter().map(|k| Value::List(vec![Value::Int(k.frame as i128), floats(k.v.iter().copied())])).collect())
}

fn trans_value(t: &Trans) -> Value {
    let mut out = vec![("keys", keys_value(&t.keys))];
    if let Some((mins, size, raw)) = &t.scaled {
        out.push(("mins", floats(*mins)));
        out.push(("size", floats(*size)));
        out.push(("raw", Value::List(raw.iter().map(|r| ints(r.iter().map(|&x| x as i128))).collect())));
    }
    Value::map(out)
}

fn array(v: &mut View, h: u64, field: &str, n: usize, size: usize) -> Vec<u8> {
    // a pointer field (`indices` is a union of two pointers: read as the pointer at its offset)
    let at = v.at("XAnimParts", field, h);
    let p = v.u64(at);
    if p != 0 && n > 0 { v.rd(p, n * size) } else { vec![] }
}

/// The animation at `h` (xanim.py `Anim.read`).
pub fn read(v: &mut View, h: u64) -> Anim {
    let a = v.asset("xanim", h, 0);
    let counts: Vec<usize> = a.get("boneCount").map(Value::as_list).unwrap_or_default().iter()
        .map(|c| c.as_int().unwrap_or(0) as usize).collect();
    let nparts: usize = counts[..5].iter().sum();
    let names_raw = array(v, h, "names", counts[9], 2);
    let names: Vec<u16> = names_raw.chunks(2).map(|c| u16::from_le_bytes(c.try_into().unwrap())).collect();
    let sname = |v: &View, sid: u16| -> Option<String> {
        let sid = sid as usize;
        (sid > 0 && sid <= v.z.script_strings.len()).then(|| v.z.script_strings[sid - 1].iter().map(|&c| c as char).collect())
    };
    let nf = a.int("numframes") as i64;
    let big = nf >= 0x100;
    let count = |k: &str| a.int(k).max(0) as usize;
    let mut dbyte = Stream::new(array(v, h, "dataByte", count("dataByteCount"), 1), 1);
    let mut dshort = Stream::new(array(v, h, "dataShort", count("dataShortCount"), 2), 2);
    let mut dint = Stream::new(array(v, h, "dataInt", count("dataIntCount"), 4), 4);
    let mut rshort = Stream::new(array(v, h, "randomDataShort", count("randomDataShortCount"), 2), 2);
    let mut rbyte = Stream::new(array(v, h, "randomDataByte", count("randomDataByteCount"), 1), 1);
    let index_count = if big { count("indexCount") } else { 0 };
    let mut indices = Stream::new(array(v, h, "indices", index_count, 2), 2);
    let frames = |dbyte: &mut Stream, dshort: &mut Stream, indices: &mut Stream| -> Vec<i64> {
        let n = (dshort.i16() as u16) as usize;
        if !big {
            return (0..=n).map(|_| dbyte.u() as i64).collect();
        }
        if n < 0x40 {
            return (0..=n).map(|_| dshort.u() as i64).collect();
        }
        for _ in 0..((n - 1) >> 8) + 2 {
            dshort.u();
        }
        (0..=n).map(|_| indices.u() as i64).collect()
    };
    let qs = quat_scale();
    let mut parts: Vec<Part> = (0..nparts.max(names.len()))
        .map(|i| Part { name: names.get(i).and_then(|&s| sname(v, s)), rot: None, trans: None })
        .collect();
    let mut i = 0;
    for _ in 0..counts[0] {
        parts[i].rot = Some(("none", vec![Key { frame: 0, v: vec![0.0, 0.0, 0.0, 1.0] }]));
        i += 1;
    }
    for (kind, width, n) in [("simple", 2, counts[1]), ("full", 4, counts[2])] {
        for _ in 0..n {
            let fr = frames(&mut dbyte, &mut dshort, &mut indices);
            let keys = fr.iter().map(|&f| {
                let q: Vec<f64> = (0..width).map(|_| f32r(rshort.i16() as f64 * qs)).collect();
                Key { frame: f, v: if width == 2 { vec![0.0, 0.0, q[0], q[1]] } else { q } }
            }).collect();
            parts[i].rot = Some((kind, keys));
            i += 1;
        }
    }
    for (kind, width, n) in [("simple", 2, counts[3]), ("full", 4, counts[4])] {
        for _ in 0..n {
            let q: Vec<f64> = (0..width).map(|_| f32r(dshort.i16() as f64 * qs)).collect();
            parts[i].rot = Some((kind, vec![Key { frame: 0, v: if width == 2 { vec![0.0, 0.0, q[0], q[1]] } else { q } }]));
            i += 1;
        }
    }
    for (small, n) in [(true, counts[5]), (false, counts[6])] {
        for _ in 0..n {
            let part = dbyte.u() as usize;
            let fr = frames(&mut dbyte, &mut dshort, &mut indices);
            let mins = [dint.f(), dint.f(), dint.f()];
            let size = [dint.f(), dint.f(), dint.f()];
            let raw: Vec<[f64; 3]> = fr.iter().map(|_| {
                [0, 1, 2].map(|_| if small { rbyte.u() as f64 } else { (rshort.i16() as u16) as f64 })
            }).collect();
            let keys = fr.iter().zip(&raw).map(|(&f, r)| Key {
                frame: f,
                v: (0..3).map(|c| f32r(f32r(r[c] * size[c]) + mins[c])).collect(),
            }).collect();
            parts[part].trans = Some(Trans { keys, scaled: Some((mins, size, raw)) });
        }
    }
    for _ in 0..counts[7] {
        let part = dbyte.u() as usize;
        let t = vec![dint.f(), dint.f(), dint.f()];
        parts[part].trans = Some(Trans { keys: vec![Key { frame: 0, v: t }], scaled: None });
    }
    for _ in 0..counts[8] {
        dbyte.u();
    }
    let used = Value::map(vec![
        ("dataByte", ints([dbyte.p as i128, count("dataByteCount") as i128])),
        ("dataShort", ints([dshort.p as i128, count("dataShortCount") as i128])),
        ("dataInt", ints([dint.p as i128, count("dataIntCount") as i128])),
        ("randomDataShort", ints([rshort.p as i128, count("randomDataShortCount") as i128])),
        ("randomDataByte", ints([rbyte.p as i128, count("randomDataByteCount") as i128])),
        ("indices", ints([indices.p as i128, index_count as i128])),
    ]);
    let notify = array(v, h, "notify", count("notifyCount"), 8);
    let notes = notify.chunks(8).map(|c| {
        let sid = u16::from_le_bytes(c[0..2].try_into().unwrap());
        Value::map(vec![("name", opt_str(sname(v, sid))),
                        ("time", Value::Float(f32::from_le_bytes(c[4..8].try_into().unwrap()) as f64))])
    }).collect();
    let (delta_value, delta_rot, delta_trans) = delta(&a);
    let parts_value = parts.iter().map(|p| {
        let rot = p.rot.as_ref().map(|(k, keys)| Value::map(vec![("kind", Value::Str(k.to_string())), ("keys", keys_value(keys))]))
            .unwrap_or(Value::Null);
        Value::map(vec![("name", opt_str(p.name.clone())), ("rot", rot),
                        ("trans", p.trans.as_ref().map(trans_value).unwrap_or(Value::Null))])
    }).collect();
    let value = Value::map(vec![
        ("name", a.get("name").cloned().unwrap_or(Value::Null)),
        ("numframes", Value::Int(nf as i128)),
        ("framerate", a.get("framerate").cloned().unwrap_or(Value::Null)),
        ("frequency", a.get("frequency").cloned().unwrap_or(Value::Null)),
        ("looping", Value::Bool(a.int("flags") & 1 != 0)),
        ("flags", Value::Int(a.int("flags"))),
        ("assetType", Value::Int(a.int("assetType"))),
        ("boneCount", ints(counts.iter().map(|&c| c as i128))),
        ("parts", Value::List(parts_value)),
        ("notetracks", Value::List(notes)),
        ("delta", delta_value),
        ("used", used),
    ]);
    Anim { value, numframes: nf, parts, delta_rot, delta_trans }
}

/// The root motion (xanim.py `Anim.delta`), from the view's deltaPart.
fn delta(a: &Value) -> (Value, Option<(Vec<Key>, Vec<Vec<f64>>)>, Option<Trans>) {
    let d = match a.get("deltaPart") {
        Some(d @ Value::Map(_)) => d.clone(),
        _ => return (Value::Null, None, None),
    };
    let mut out = Vec::new();
    let mut trans = None;
    if let Some(t @ Value::Map(_)) = d.get("trans") {
        let fl = |x: Option<&Value>| -> Vec<f64> { x.map(Value::as_list).unwrap_or_default().iter().filter_map(|v| v.as_f64()).collect() };
        if t.int("size") == 0 {
            trans = Some(Trans { keys: vec![Key { frame: 0, v: fl(t.get("frame0")) }], scaled: None });
        } else {
            let n = t.int("size") as usize + 1;
            let raw = fl(t.get("frames"));
            let idx = fl(t.get("indices"));
            let (mins, size) = (fl(t.get("mins")), fl(t.get("size3")));
            let mins = [mins[0], mins[1], mins[2]];
            let size = [size[0], size[1], size[2]];
            let rows: Vec<[f64; 3]> = (0..n).map(|k| [raw[3 * k], raw[3 * k + 1], raw[3 * k + 2]]).collect();
            let keys = rows.iter().enumerate().map(|(k, r)| Key {
                frame: idx[k] as i64,
                v: (0..3).map(|c| f32r(f32r(r[c] * size[c]) + mins[c])).collect(),
            }).collect();
            trans = Some(Trans { keys, scaled: Some((mins, size, rows)) });
        }
        out.push(("trans", trans_value(trans.as_ref().unwrap())));
    }
    let mut rot = None;
    for (name, width) in [("quat2", 2usize), ("quat", 4usize)] {
        if let Some(q @ Value::Map(_)) = d.get(name) {
            let nums = |x: Option<&Value>| -> Vec<f64> { x.map(Value::as_list).unwrap_or_default().iter().filter_map(|v| v.as_f64()).collect() };
            let (vals, idx): (Vec<Vec<f64>>, Vec<i64>) = if q.int("size") == 0 {
                (vec![nums(q.get("frame0"))], vec![0])
            } else {
                let f = nums(q.get("frames"));
                ((0..=q.int("size") as usize).map(|k| f[width * k..width * k + width].to_vec()).collect(),
                 nums(q.get("indices")).iter().map(|&x| x as i64).collect())
            };
            let qs = quat_scale();
            let keys: Vec<Key> = idx.iter().zip(&vals).map(|(&fr, v)| {
                let q: Vec<f64> = v.iter().map(|c| c * qs).collect();
                Key { frame: fr, v: if width == 2 { vec![0.0, 0.0, q[0], q[1]] } else { q } }
            }).collect();
            out.retain(|(k, _)| *k != "rot");
            out.push(("rot", Value::map(vec![
                ("kind", Value::Str(if width == 2 { "simple" } else { "full" }.into())),
                ("keys", keys_value(&keys)),
                ("raw", Value::List(vals.iter().map(|v| ints(v.iter().map(|&x| x as i128))).collect())),
            ])));
            rot = Some((keys, vals));
        }
    }
    (Value::map(out), rot, trans)
}

/// xanim.py `key_at`
fn key_at(keys: &[Key], frame: i64) -> usize {
    (0..keys.len().saturating_sub(1)).find(|&k| keys[k].frame <= frame && frame < keys[k + 1].frame)
        .unwrap_or(keys.len().saturating_sub(2))
}

/// Every part at time t (0 <= t < 1) as XAnimCalcParts accumulates it with weight 1 (xanim.py `sample`):
/// [(rotation, translation)].
pub fn sample(an: &Anim, t: f64) -> Vec<(Vec<f64>, Option<Vec<f64>>)> {
    let ft = f32r(an.numframes as f64 * f32r(t));
    let frame = ft as i64;
    an.parts.iter().map(|p| {
        let lerp = |keys: &[Key]| -> Vec<f64> {
            if keys.len() == 1 {
                return keys[0].v.clone();
            }
            let k = key_at(keys, frame);
            let x = f32r(f32r(ft - keys[k].frame as f64) / (keys[k + 1].frame - keys[k].frame) as f64);
            keys[k].v.iter().zip(&keys[k + 1].v).map(|(u, w)| u * (1.0 - x) + w * x).collect()
        };
        let q = p.rot.as_ref().map(|(_, k)| lerp(k)).unwrap_or(vec![0.0, 0.0, 0.0, 1.0]);
        let tr = p.trans.as_ref().map(|t| match &t.scaled {
            Some((mins, size, raw)) if t.keys.len() > 1 => {
                let k = key_at(&t.keys, frame);
                let x = f32r(f32r(ft - t.keys[k].frame as f64) / (t.keys[k + 1].frame - t.keys[k].frame) as f64);
                let (r0, r1) = (raw[k], raw[k + 1]);
                (0..3).map(|c| f32r(f32r(f32r(f32r(f32r(r1[c] - r0[c]) * x) + r0[c]) * size[c]) + mins[c])).collect()
            }
            _ => t.keys[0].v.clone(),
        });
        (q, tr)
    }).collect()
}

/// The root motion at time t (xanim.py `sample_delta`): (rotation shorts or None, translation).
pub fn sample_delta(an: &Anim, t: f64) -> (Option<Vec<f64>>, Vec<f64>) {
    let ft = f32r(an.numframes as f64 * f32r(t));
    let frame = ft as i64;
    let end = t == 1.0 || an.numframes == 0;
    let lerp = |keys: &[Key], raw: &[Vec<f64>]| -> Vec<f64> {
        if raw.len() == 1 {
            return raw[0].clone();
        }
        if end {
            return raw[raw.len() - 1].clone();
        }
        let k = key_at(keys, frame);
        let x = f32r(f32r(ft - keys[k].frame as f64) / (keys[k + 1].frame - keys[k].frame) as f64);
        raw[k].iter().zip(&raw[k + 1]).map(|(a, b)| (b - a) * x + a).collect()
    };
    let rot = an.delta_rot.as_ref().map(|(k, r)| lerp(k, r));
    let trans = match &an.delta_trans {
        None => vec![0.0, 0.0, 0.0],
        Some(Trans { keys, scaled: None }) => keys[0].v.clone(),
        Some(Trans { keys, scaled: Some((mins, size, raw)) }) => {
            let rows: Vec<Vec<f64>> = raw.iter().map(|r| r.to_vec()).collect();
            let v = lerp(keys, &rows);
            (0..3).map(|c| f32r(f32r(f32r(v[c]) * size[c]) + mins[c])).collect()
        }
    };
    (rot, trans)
}

pub const TIMES: [f64; 5] = [0.0, 0.137, 0.5, 0.731, 0.999];

/// read() with the samples at TIMES (and the root motion's at TIMES and 1), as readers_check.py compares them.
pub fn read_with_samples(v: &mut View, h: u64) -> Value {
    let an = read(v, h);
    let mut out = an.value.clone();
    let samples = TIMES.iter().map(|&t| Value::List(sample(&an, t).into_iter().map(|(q, tr)| {
        Value::List(vec![floats(q), tr.map(floats).unwrap_or(Value::Null)])
    }).collect())).collect();
    let deltas = TIMES.iter().chain([1.0].iter()).map(|&t| {
        let (r, tr) = sample_delta(&an, t);
        Value::List(vec![r.map(floats).unwrap_or(Value::Null), floats(tr)])
    }).collect();
    if let Value::Map(m) = &mut out {
        m.push(("samples".into(), Value::List(samples)));
        m.push(("delta_samples".into(), Value::List(deltas)));
    }
    out
}
