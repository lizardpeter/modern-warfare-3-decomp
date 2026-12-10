//! Maps as neutral data: a port of tools/assets/mapdata.py, value for value (tests/assets/readers_check.py compares
//! them). docs/assets/maps.md has every rule and the code it comes from.

use crate::reader::{floats, ints, opt_str};
use crate::view::{Value, View, field};
use crate::xmodel::unit_vec;

pub const WORLD_VERTEX: usize = 0x2C;
static TOKENS_MP: &str = include_str!("../../../../../analysis/iw5mp_ship/assets/tokens.json");
static TOKENS_SP: &str = include_str!("../../../../../analysis/iw5sp_ship/assets/tokens.json");

/// Script token -> name, the build's own (tools/assets/tokens.py's tokens.json: the two builds' tokens differ).
pub fn token_names(build: &str) -> std::collections::HashMap<u32, String> {
    let json = if build == "iw5sp_ship" { TOKENS_SP } else { TOKENS_MP };
    let mut out = std::collections::HashMap::new();
    for line in json.lines() {
        let line = line.trim().trim_end_matches(',');
        if let Some((k, v)) = line.split_once(": ") {
            if let (Ok(k), Some(v)) = (k.trim_matches('"').parse(), v.strip_prefix('"').and_then(|v| v.strip_suffix('"'))) {
                out.insert(k, v.to_string());
            }
        }
    }
    out
}

/// The entity string as G_ParseSpawnVars (14015D880) reads it (mapdata.py `parse_entities`).
pub fn parse_entities(text: &str, names: &std::collections::HashMap<u32, String>) -> Vec<Vec<(String, String)>> {
    let mut out = Vec::new();
    let mut cur: Option<Vec<(String, String)>> = None;
    for line in text.lines() {
        let line = line.trim();
        if line == "{" {
            cur = Some(Vec::new());
        } else if line == "}" {
            if let Some(c) = cur.take() {
                out.push(c);
            }
        } else if let Some(c) = cur.as_mut() {
            let Some((key, rest)) = line.split_once(char::is_whitespace) else { continue };
            let rest = rest.trim_start();
            if !(rest.len() >= 2 && rest.starts_with('"') && rest.ends_with('"')) {
                continue;
            }
            let value = rest[1..rest.len() - 1].to_string();
            let key = if !key.is_empty() && key.bytes().all(|b| b.is_ascii_digit()) {
                key.parse::<u32>().ok().and_then(|k| names.get(&k).cloned()).unwrap_or_else(|| format!("#{key}"))
            } else {
                key.to_string()
            };
            match c.iter_mut().find(|(k, _)| *k == key) {
                Some(e) => e.1 = value,
                None => c.push((key, value)),
            }
        }
    }
    out
}

fn header(v: &mut View, kind: &str) -> Option<u64> {
    let t = crate::loaders_gen::stand_ins::ASSET_TYPES.iter().position(|&k| k == kind)? as u32;
    v.z.linked.iter().find(|&&(tt, _)| tt == t).map(|&(_, h)| h)
}

fn nm(x: Option<&Value>) -> Value {
    x.and_then(|v| v.get("name")).cloned().unwrap_or(Value::Null)
}

/// The world, split as readers_check.py compares it: (record name, value).
pub fn world(v: &mut View) -> Vec<(&'static str, Value)> {
    let Some(h) = header(v, "gfx_map") else { return vec![("world", Value::Null)] };
    let draw = v.at("GfxWorld", "draw", h);
    let dpvs = v.at("GfxWorld", "dpvs", h);
    let (np, bp) = (v.u("GfxWorld", "name", h) as u64, v.u("GfxWorld", "baseName", h) as u64);
    let mut head = vec![("name", Value::Str(v.cstr(np))), ("baseName", Value::Str(v.cstr(bp)))];
    let n = v.u("GfxWorldDraw", "vertexCount", draw) as usize;
    let vd = v.at("GfxWorldDraw", "vd", draw);
    let vp = v.u64(vd);
    let raw = if vp != 0 && n > 0 { v.rd(vp, n * WORLD_VERTEX) } else { vec![] };
    let f = |o: usize| f32::from_le_bytes(raw[o..o + 4].try_into().unwrap()) as f64;
    let u32at = |o: usize| u32::from_le_bytes(raw[o..o + 4].try_into().unwrap());
    let verts: Vec<Value> = (0..n).map(|k| {
        let o = WORLD_VERTEX * k;
        let c = &raw[o + 0x10..o + 0x14];
        Value::map(vec![
            ("position", floats([f(o), f(o + 4), f(o + 8)])),
            ("binormal_sign", Value::Float(f(o + 12))),
            ("color", ints([c[2], c[1], c[0], c[3]].map(|x| x as i128))),
            ("uv", floats([f(o + 0x14), f(o + 0x18)])),
            ("lightmap_uv", floats([f(o + 0x1C), f(o + 0x20)])),
            ("normal", floats(unit_vec(u32at(o + 0x24)))),
            ("tangent", floats(unit_vec(u32at(o + 0x28)))),
        ])
    }).collect();
    let ni = v.u("GfxWorldDraw", "indexCount", draw) as usize;
    let ip = v.u("GfxWorldDraw", "indices", draw) as u64;
    let indices = v.u16s(ip, ni);
    let sc = v.u("GfxWorld", "surfaceCount", h) as u64;
    let sp = v.u("GfxWorldDpvsStatic", "surfaces", dpvs) as u64;
    let ss = v.size_of("GfxSurface");
    let mut surfaces = Vec::new();
    for k in 0..sc {
        let a = sp + k * ss;
        let tris = v.at("GfxSurface", "tris", a);
        let first = v.u("srfTriangles_t", "firstVertex", tris) as usize;
        let base = v.u("srfTriangles_t", "baseIndex", tris) as usize;
        let tc = v.u("srfTriangles_t", "triCount", tris) as usize;
        let vc = v.u("srfTriangles_t", "vertexCount", tris);
        let laf = v.rd(v.at("GfxSurface", "laf", a), 4);
        let m = v.u64(v.at("GfxSurface", "material", a));
        let mat = if m != 0 { v.asset_name("material", m) } else { None };
        let triangles = (0..tc).map(|t| ints((0..3).map(|c| (first + indices[base + 3 * t + c] as usize) as i128))).collect();
        surfaces.push(Value::map(vec![
            ("material", opt_str(mat)),
            ("lightmapIndex", Value::Int(laf[0] as i128)),
            ("reflectionProbeIndex", Value::Int(laf[1] as i128)),
            ("primaryLightIndex", Value::Int(laf[2] as i128)),
            ("flags", Value::Int(laf[3] as i128)),
            ("firstVertex", Value::Int(first as i128)),
            ("vertexCount", Value::Int(vc)),
            ("triangles", Value::List(triangles)),
        ]));
    }
    let mc = v.u("GfxWorld", "modelCount", h) as u64;
    let mp = v.u("GfxWorld", "models", h) as u64;
    let es = v.size_of("GfxBrushModel");
    let brush_models = (0..mc).map(|k| Value::map(vec![
        ("startSurface", Value::Int(v.u("GfxBrushModel", "startSurfIndex", mp + k * es))),
        ("surfaceCount", Value::Int(v.u("GfxBrushModel", "surfaceCount", mp + k * es))),
    ])).collect();
    let smc = v.u("GfxWorldDpvsStatic", "smodelCount", dpvs) as u64;
    let dp = v.u("GfxWorldDpvsStatic", "smodelDrawInsts", dpvs) as u64;
    let es = v.size_of("GfxStaticModelDrawInst");
    let mut models = Vec::new();
    for k in 0..smc {
        let a = dp + k * es;
        let pl = v.floats_at(a, 13);
        let m = v.u64(v.at("GfxStaticModelDrawInst", "model", a));
        let model = if m != 0 { v.asset_name("xmodel", m) } else { None };
        models.push(Value::map(vec![
            ("model", opt_str(model)),
            ("origin", floats(pl[0..3].iter().copied())),
            ("axis", Value::List(vec![floats(pl[3..6].iter().copied()), floats(pl[6..9].iter().copied()),
                                      floats(pl[9..12].iter().copied())])),
            ("scale", Value::Float(pl[12])),
            ("cullDist", Value::Int(v.u("GfxStaticModelDrawInst", "cullDist", a))),
            ("reflectionProbeIndex", Value::Int(v.u("GfxStaticModelDrawInst", "reflectionProbeIndex", a))),
            ("primaryLightIndex", Value::Int(v.u("GfxStaticModelDrawInst", "primaryLightIndex", a))),
        ]));
    }
    let sky = v.asset("gfx_map", h, 2);
    let skies = sky.get("skies").map(Value::as_list).unwrap_or_default().iter().map(|s| Value::map(vec![
        ("image", match s.get("skyImage") { Some(i @ Value::Map(_)) => i.get("name").cloned().unwrap_or(Value::Null), _ => Value::Null }),
        ("surfaces", s.get("skyStartSurfs").cloned().unwrap_or(Value::Null)),
    ])).collect();
    let d = sky.get("draw").cloned().unwrap_or(Value::Null);
    let lightmaps = d.get("lightmaps").map(Value::as_list).unwrap_or_default().iter().map(|l| Value::map(vec![
        ("primary", nm(l.get("primary"))), ("secondary", nm(l.get("secondary"))),
    ])).collect();
    let origins = d.get("reflectionProbeOrigins").map(Value::as_list).unwrap_or_default();
    let probes = d.get("reflectionProbes").map(Value::as_list).unwrap_or_default().iter().enumerate().map(|(k, img)| Value::map(vec![
        ("image", nm(Some(img))),
        ("origin", origins.get(k).and_then(|o| o.get("origin")).cloned().unwrap_or(Value::Null)),
    ])).collect();
    head.push(("brushModels", Value::List(brush_models)));
    head.push(("skies", Value::List(skies)));
    head.push(("lightmaps", Value::List(lightmaps)));
    head.push(("reflectionProbes", Value::List(probes)));
    head.push(("sun", sky.get("sun").cloned().unwrap_or(Value::Null)));
    head.push(("outdoorImage", nm(sky.get("outdoorImage"))));
    head.push(("bounds", sky.get("bounds").cloned().unwrap_or(Value::Null)));
    vec![("world", Value::map(head)), ("world.vertices", Value::List(verts)), ("world.surfaces", Value::List(surfaces)),
         ("world.staticModels", Value::List(models))]
}

pub fn lights(v: &mut View) -> Value {
    let Some(h) = header(v, "com_map") else { return Value::List(vec![]) };
    let c = v.asset("com_map", h, 2);
    Value::List(c.get("primaryLights").map(Value::as_list).unwrap_or_default().into_iter().cloned().collect())
}

pub fn entities(v: &mut View) -> Value {
    let Some(h) = header(v, "map_ents") else { return Value::List(vec![]) };
    let n = v.u("MapEnts", "numEntityChars", h) as usize;
    let p = v.u("MapEnts", "entityString", h) as u64;
    let raw = v.rd(p, n);
    let end = raw.iter().position(|&c| c == 0).unwrap_or(raw.len());
    let text: String = raw[..end].iter().map(|&c| c as char).collect();
    Value::List(parse_entities(&text, &token_names(v.z.build)).into_iter().map(|e| {
        Value::Map(e.into_iter().map(|(k, val)| (k, Value::Str(val))).collect())
    }).collect())
}

pub fn collision(v: &mut View) -> Vec<(&'static str, Value)> {
    let Some(h) = header(v, "col_map_mp") else { return vec![("collision", Value::Null)] };
    let info = v.at("clipMap_t", "info", h);
    let np = v.u("clipMap_t", "name", h) as u64;
    let mut out = vec![("name", Value::Str(v.cstr(np)))];
    let nv = v.u("clipMap_t", "vertCount", h) as usize;
    let nt = v.u("clipMap_t", "triCount", h) as usize;
    let vp = v.u("clipMap_t", "verts", h) as u64;
    let tp = v.u("clipMap_t", "triIndices", h) as u64;
    let vs = if vp != 0 && nv > 0 { v.floats_at(vp, 3 * nv) } else { vec![] };
    let verts = (0..nv).map(|k| floats(vs[3 * k..3 * k + 3].iter().copied())).collect();
    let idx = v.u16s(tp, 3 * nt);
    let tris = idx.chunks(3).map(|t| ints(t.iter().map(|&x| x as i128))).collect();
    let nm_ = v.u("ClipInfo", "numMaterials", info) as u64;
    let mp = v.u("ClipInfo", "materials", info) as u64;
    let ms = v.size_of("ClipMaterial");
    let mats = (0..nm_).map(|k| {
        let a = mp + k * ms;
        let n = v.u("ClipMaterial", "name", a) as u64;
        Value::map(vec![("name", Value::Str(v.cstr(n))),
                        ("surfaceFlags", Value::Int(v.u("ClipMaterial", "surfaceFlags", a))),
                        ("contents", Value::Int(v.u("ClipMaterial", "contents", a)))])
    }).collect();
    let npl = v.u("ClipInfo", "planeCount", info) as u64;
    let pp = v.u("ClipInfo", "planes", info) as u64;
    let nb = v.u("ClipInfo", "numBrushes", info) as u64;
    let (bp, bbp, bcp) = (v.u("ClipInfo", "brushes", info) as u64, v.u("ClipInfo", "brushBounds", info) as u64,
                          v.u("ClipInfo", "brushContents", info) as u64);
    let bs = v.size_of("cbrush_t");
    let axial_f = field(crate::reader::sid("cbrush_t"), "axialMaterialNum");
    let mut brushes = Vec::new();
    for k in 0..nb {
        let a = bp + k * bs;
        let ns = v.u("cbrush_t", "numsides", a) as u64;
        let sides_p = v.u("cbrush_t", "sides", a) as u64;
        let mut sides = Vec::new();
        for j in 0..ns {
            let sa = sides_p + 0x10 * j;
            let plane_p = v.u64(sa);
            let pl = if pp != 0 && plane_p >= pp && (plane_p - pp) % 0x14 == 0 && (plane_p - pp) / 0x14 < npl {
                v.floats_at(plane_p, 4)
            } else if pp != 0 && plane_p >= pp && (plane_p - pp) / 0x14 < npl {
                v.floats_at(pp + (plane_p - pp) / 0x14 * 0x14, 4)
            } else {
                v.floats_at(plane_p, 4)
            };
            sides.push(Value::map(vec![("normal", floats(pl[0..3].iter().copied())), ("dist", Value::Float(pl[3])),
                                       ("material", Value::Int(v.u("cbrushside_t", "materialNum", sa)))]));
        }
        let (mid, half) = if bbp != 0 {
            (v.floats_at(bbp + 0x18 * k, 3), v.floats_at(bbp + 0x18 * k + 12, 3))
        } else {
            (vec![0.0; 3], vec![0.0; 3])
        };
        let axial = v.value(axial_f.ty, a + axial_f.offset as u64, 0, None);
        let contents = if bcp != 0 {
            Value::Int(i32::from_le_bytes(v.rd(bcp + 4 * k, 4).try_into().unwrap()) as i128)
        } else {
            Value::Null
        };
        brushes.push(Value::map(vec![
            ("mins", floats((0..3).map(|c| mid[c] - half[c]))),
            ("maxs", floats((0..3).map(|c| mid[c] + half[c]))),
            ("axialMaterial", axial),
            ("contents", contents),
            ("sides", Value::List(sides)),
        ]));
    }
    let ns = v.u("clipMap_t", "numStaticModels", h) as u64;
    let sp = v.u("clipMap_t", "staticModelList", h) as u64;
    let es = v.size_of("cStaticModel_s");
    let smodels = (0..ns).map(|k| {
        let a = sp + k * es;
        let m = v.u64(a);
        let vals = v.floats_at(a + 8, 12);
        let model = if m != 0 { v.asset_name("xmodel", m) } else { None };
        Value::map(vec![("model", opt_str(model)), ("origin", floats(vals[0..3].iter().copied())),
                        ("invScaledAxis", Value::List(vec![floats(vals[3..6].iter().copied()),
                            floats(vals[6..9].iter().copied()), floats(vals[9..12].iter().copied())]))])
    }).collect();
    out.push(("materials", Value::List(mats)));
    out.push(("staticModels", Value::List(smodels)));
    out.push(("submodels", Value::Int(v.u("clipMap_t", "numSubModels", h))));
    vec![("collision", Value::map(out)), ("collision.vertices", Value::List(verts)),
         ("collision.triangles", Value::List(tris)), ("collision.brushes", Value::List(brushes))]
}

/// Every record of the map (mapdata.py `Map.read`, split by readers_check.py's `map_records`).
pub fn read(v: &mut View) -> Vec<(&'static str, Value)> {
    let mut out = world(v);
    out.push(("lights", lights(v)));
    out.push(("entities", entities(v)));
    out.extend(collision(v));
    out
}
