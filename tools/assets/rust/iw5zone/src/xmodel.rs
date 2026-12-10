//! Models (XModel) as a neutral mesh: a port of tools/assets/xmodel.py, value for value (tests/assets/readers_check.py
//! compares them). docs/assets/models.md has every rule and the code it comes from.

use crate::reader::{floats, ints, opt_str};
use crate::view::{Value, View};

/// bytes per bone matrix: vertsBlend and XRigidVertList.boneOffset are byte offsets into them
pub const SKEL_MAT: u64 = 0x40;
/// 1401EB300: w * 1.5258789e-05
pub const WEIGHT_SCALE: f64 = 1.0 / 65536.0;
/// 140343180: (float)q * 3.051851e-05
pub const QUAT_SCALE: f64 = 3.051851e-05;
pub const VERTEX: u64 = 0x20;

/// A normal or tangent: bytes x, y, z, w; (b - 127) / 127 per axis times (w + 192) / 255 (xmodel.py `unit_vec`).
pub fn unit_vec(packed: u32) -> [f64; 3] {
    let b = packed.to_le_bytes();
    let s = (b[3] as f64 + 192.0) / 255.0;
    [0, 1, 2].map(|i| (b[i] as f64 - 127.0) / 127.0 * s)
}

/// One 16-bit texture coordinate as the vertex shaders decode it (xmodel.py `texcoord`).
pub fn texcoord(h: u16) -> f64 {
    let s = if h >> 15 != 0 { -1.0 } else { 1.0 };
    let e = ((h >> 10) & 31) as i32;
    let m = (h & 1023) as f64;
    s * (1.0 + m / 1024.0) * 2f64.powi(e - 15)
}

/// XModelSurfs assets by name over loaded zones (xmodel.py `Surfaces`): (zone index, header).
pub fn surfaces_by_name(views: &mut [View]) -> std::collections::HashMap<String, (usize, u64)> {
    let mut out = std::collections::HashMap::new();
    for (i, v) in views.iter_mut().enumerate() {
        for (n, h) in v.linked("xmodelsurfs") {
            if let Some(n) = n {
                if !n.starts_with(',') {
                    out.entry(n).or_insert((i, h));
                }
            }
        }
    }
    out
}

/// The model at `h` of zone `zi`, read with the other zones resolving stub surfaces (xmodel.py `Model.read`).
pub fn read(views: &mut [View], zi: usize, h: u64, surfs: &std::collections::HashMap<String, (usize, u64)>) -> Value {
    let v = &mut views[zi];
    let name_p = v.u("XModel", "name", h) as u64;
    let name = v.cstr(name_p);
    let scale = v.fl("XModel", "scale", h);
    let num_surfs = v.u("XModel", "numsurfs", h) as usize;
    let num_lods = v.u("XModel", "numLods", h) as usize;
    let bones = bones(v, h);
    // LODs and surface addresses
    let lod_at = v.at("XModel", "lodInfo", h);
    let es = v.size_of("XModelLodInfo");
    let ss = v.size_of("XSurface");
    let mut lods = Vec::new();
    let mut addrs: Vec<Option<(usize, u64)>> = vec![None; num_surfs];
    for i in 0..num_lods {
        let a = lod_at + i as u64 * es;
        let v = &mut views[zi];
        let first = v.u("XModelLodInfo", "surfIndex", a) as usize;
        let count = v.u("XModelLodInfo", "numsurfs", a) as usize;
        let ms = v.u("XModelLodInfo", "modelSurfs", a) as u64;
        let sname = v.asset_name("xmodelsurfs", ms);
        let mut at = (zi, v.u("XModelLodInfo", "surfs", a) as u64);
        if at.1 == 0 {
            if let Some(n) = sname.as_deref().filter(|n| n.starts_with(',')) {
                if let Some(&(oz, oh)) = surfs.get(&n[1..]) {
                    let off = crate::view::field(crate::reader::sid("XModelSurfs"), "surfs").offset as u64;
                    at = (oz, views[oz].u64(oh + off));
                }
            }
        }
        let v = &mut views[zi];
        lods.push(Value::map(vec![
            ("dist", Value::Float(v.fl("XModelLodInfo", "dist", a))),
            ("surfaces", ints((first..first + count).map(|x| x as i128))),
            ("surfs_asset", opt_str(sname)),
        ]));
        for k in 0..count {
            if first + k < num_surfs && at.1 != 0 {
                addrs[first + k] = Some((at.0, at.1 + k as u64 * ss));
            }
        }
    }
    let v = &mut views[zi];
    let mh = v.u("XModel", "materialHandles", h) as u64;
    let mats: Vec<Option<String>> = (0..num_surfs)
        .map(|i| {
            let m = if mh != 0 { v.u64(mh + 8 * i as u64) } else { 0 };
            if m != 0 { v.asset_name("material", m) } else { None }
        })
        .collect();
    let surfaces = addrs
        .iter()
        .enumerate()
        .map(|(i, a)| match a {
            Some((z, s)) => surface(&mut views[*z], *s, mats[i].clone()),
            None => Value::Null,
        })
        .collect();
    Value::map(vec![
        ("name", Value::Str(name)),
        ("scale", Value::Float(scale)),
        ("bones", Value::List(bones)),
        ("lods", Value::List(lods)),
        ("surfaces", Value::List(surfaces)),
    ])
}

fn bones(v: &mut View, h: u64) -> Vec<Value> {
    let n = v.u("XModel", "numBones", h) as usize;
    let roots = v.u("XModel", "numRootBones", h) as usize;
    let p = v.u("XModel", "boneNames", h) as u64;
    let names = v.u16s(p, n);
    let rest = n.saturating_sub(roots);
    let pp = v.u("XModel", "parentList", h) as u64;
    let parents = if rest > 0 { v.rd(pp, rest) } else { vec![] };
    let qp = v.u("XModel", "quats", h) as u64;
    let quats = v.i16s(qp, 4 * rest);
    let tp = v.u("XModel", "trans", h) as u64;
    let trans = if rest > 0 { v.floats_at(tp, 3 * rest) } else { vec![] };
    let base = v.u("XModel", "baseMat", h) as u64;
    let mut out = Vec::new();
    for i in 0..n {
        let sid = names[i] as usize;
        let name = if sid > 0 && sid <= v.z.script_strings.len() {
            Value::Str(v.z.script_strings[sid - 1].iter().map(|&c| c as char).collect())
        } else {
            Value::Null
        };
        let mut b = vec![("name", name)];
        if i < roots {
            b.push(("parent", Value::Int(-1)));
            b.push(("quat", floats([0.0, 0.0, 0.0, 1.0])));
            b.push(("trans", floats([0.0, 0.0, 0.0])));
        } else {
            let k = i - roots;
            b.push(("parent", Value::Int(i as i128 - parents[k] as i128)));
            b.push(("quat", floats((0..4).map(|c| quats[4 * k + c] as f64 * QUAT_SCALE))));
            b.push(("trans", floats(trans[3 * k..3 * k + 3].iter().copied())));
        }
        if base != 0 {
            let q = v.floats_at(base + 32 * i as u64, 8);
            b.push(("base_quat", floats(q[0..4].iter().copied())));
            b.push(("base_trans", floats(q[4..7].iter().copied())));
        }
        out.push(Value::map(b));
    }
    out
}

/// One surface (xmodel.py `Model.surface`).
pub fn surface(v: &mut View, s: u64, material: Option<String>) -> Value {
    let vcount = v.u("XSurface", "vertCount", s) as usize;
    let tcount = v.u("XSurface", "triCount", s) as usize;
    let verts = v.u("XSurface", "verts0", s) as u64;
    let raw = if verts != 0 && vcount > 0 { v.rd(verts, VERTEX as usize * vcount) } else { vec![] };
    let (mut pos, mut nrm, mut tan, mut sign, mut uvs, mut cols) = (vec![], vec![], vec![], vec![], vec![], vec![]);
    let f = |o: usize| f32::from_le_bytes(raw[o..o + 4].try_into().unwrap()) as f64;
    for k in 0..if verts != 0 { vcount } else { 0 } {
        let o = VERTEX as usize * k;
        pos.push(floats([f(o), f(o + 4), f(o + 8)]));
        sign.push(Value::Float(f(o + 12)));
        let c = &raw[o + 0x10..o + 0x14];
        cols.push(ints([c[2], c[1], c[0], c[3]].map(|x| x as i128)));
        let lo = u16::from_le_bytes(raw[o + 0x14..o + 0x16].try_into().unwrap());
        let hi = u16::from_le_bytes(raw[o + 0x16..o + 0x18].try_into().unwrap());
        uvs.push(floats([texcoord(hi), texcoord(lo)]));
        let n = u32::from_le_bytes(raw[o + 0x18..o + 0x1C].try_into().unwrap());
        let t = u32::from_le_bytes(raw[o + 0x1C..o + 0x20].try_into().unwrap());
        nrm.push(floats(unit_vec(n)));
        tan.push(floats(unit_vec(t)));
    }
    let tris = v.u("XSurface", "triIndices", s) as u64;
    let idx = v.u16s(tris, 3 * tcount);
    let triangles = idx.chunks(3).map(|t| ints(t.iter().map(|&x| x as i128))).collect();
    Value::map(vec![
        ("material", opt_str(material)),
        ("vertex_count", Value::Int(vcount as i128)),
        ("positions", Value::List(pos)),
        ("normals", Value::List(nrm)),
        ("tangents", Value::List(tan)),
        ("binormal_sign", Value::List(sign)),
        ("uvs", Value::List(uvs)),
        ("colors", Value::List(cols)),
        ("triangles", Value::List(triangles)),
        ("weights", Value::List(weights(v, s))),
    ])
}

/// Per vertex [[bone, weight], ...] (xmodel.py `weights`).
pub fn weights(v: &mut View, s: u64) -> Vec<Value> {
    let pair = |b: u64, w: f64| Value::List(vec![Value::Int(b as i128), Value::Float(w)]);
    let lists = v.u("XSurface", "vertListCount", s) as usize;
    if lists > 0 {
        let vl = v.u("XSurface", "vertList", s) as u64;
        let es = v.size_of("XRigidVertList");
        let mut out = Vec::new();
        for j in 0..lists {
            let a = vl + j as u64 * es;
            let bone = v.u("XRigidVertList", "boneOffset", a) as u64 / SKEL_MAT;
            for _ in 0..v.u("XRigidVertList", "vertCount", a) {
                out.push(Value::List(vec![pair(bone, 1.0)]));
            }
        }
        return out;
    }
    let vi = v.at("XSurface", "vertInfo", s);
    let counts: Vec<i64> = v.i16s(vi, 4).iter().map(|&c| c as i64).collect();
    let blend = v.u("XSurfaceVertexInfo", "vertsBlend", vi) as u64;
    let total = (counts[0] + 3 * counts[1] + 5 * counts[2] + 7 * counts[3]).max(0) as usize;
    let data = v.u16s(blend, total);
    let mut out = Vec::new();
    let mut p = 0;
    for (extra, &n) in counts.iter().enumerate() {
        for _ in 0..n.max(0) {
            let rec = &data[p..p + 1 + 2 * extra];
            p += 1 + 2 * extra;
            let ws: Vec<(u64, f64)> =
                (0..extra).map(|j| (rec[1 + 2 * j] as u64 / SKEL_MAT, rec[2 + 2 * j] as f64 * WEIGHT_SCALE)).collect();
            let rest = 1.0 - ws.iter().map(|w| w.1).sum::<f64>();
            let mut e = vec![pair(rec[0] as u64 / SKEL_MAT, rest)];
            e.extend(ws.iter().map(|&(b, w)| pair(b, w)));
            out.push(Value::List(e));
        }
    }
    out
}
