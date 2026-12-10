//! Materials as a neutral description: a port of tools/assets/material.py, value for value
//! (tests/assets/readers_check.py compares them). docs/assets/materials.md has every rule and the code it comes from.

use std::collections::HashMap;

use crate::reader::opt_str;
use crate::view::{Value, View};

/// The hash MaterialTextureDef.nameHash and MaterialConstantDef.nameHash hold (material.py `name_hash`).
pub fn name_hash(name: &str) -> u32 {
    name.bytes().fold(0u32, |h, c| (c as u32 | 0x20) ^ h.wrapping_mul(33))
}

pub const TEXTURE_NAMES: &[&str] = &["colorMap", "colorMap2", "detailMap", "dustMap", "heatmap", "normalMap",
    "oceanDetailNormalMap", "oceanDisplacementMap", "oceanEnvMap", "oceanFoamMap", "oceanHeightNormalMap",
    "specularMap"];

const LIT: [&str; 16] = ["lit", "lit_dfog", "lit_sun", "lit_sun_dfog", "lit_sun_shadow", "lit_sun_shadow_dfog",
    "lit_spot", "lit_spot_dfog", "lit_spot_shadow", "lit_spot_shadow_dfog", "lit_spot_shadow_cucoloris",
    "lit_spot_shadow_cucoloris_dfog", "lit_omni", "lit_omni_dfog", "lit_omni_shadow", "lit_omni_shadow_dfog"];

/// MaterialTechniqueType (material.py `TECHNIQUES`)
pub fn techniques() -> Vec<String> {
    let mut t: Vec<String> = ["depth_prepass", "build_float_z", "build_shadowmap_depth", "build_shadowmap_color",
        "unlit", "emissive", "emissive_dfog", "emissive_shadow", "emissive_shadow_dfog"]
        .iter().map(|s| s.to_string()).collect();
    t.extend(LIT.iter().map(|s| s.to_string()));
    t.extend(LIT.iter().map(|s| s.replacen("lit", "lit_instanced", 1)));
    t.extend(["light_spot", "light_omni", "light_spot_shadow", "light_spot_shadow_cucoloris", "fakelight_normal",
        "fakelight_view", "sunlight_preview", "case_texture", "wireframe_solid", "wireframe_shaded", "thermal",
        "debug_bumpmap", "debug_bumpmap_instanced"].iter().map(|s| s.to_string()));
    t
}

pub const ARG_TYPES: [&str; 9] = ["material_vertex_const", "literal_vertex_const", "material_vertex_sampler",
    "material_pixel_sampler", "code_vertex_const", "code_pixel_sampler", "code_pixel_const", "material_pixel_const",
    "literal_pixel_const"];

fn semantic(s: i128) -> Value {
    let name = match s {
        0 => "2d", 1 => "function", 2 => "color_map", 3 => "detail_map", 4 => "unused_2", 5 => "normal_map",
        6 => "unused_3", 7 => "unused_4", 8 => "specular_map", 9 => "unused_5", 10 => "unused_6", 11 => "water_map",
        _ => return Value::Int(s),
    };
    Value::Str(name.into())
}

const BLEND: [&str; 16] = ["disabled", "zero", "one", "src_color", "inv_src_color", "src_alpha", "inv_src_alpha",
    "dest_alpha", "inv_dest_alpha", "dest_color", "inv_dest_color", "disabled", "disabled", "zero", "one", "src_color"];
const BLEND_OP: [&str; 8] = ["disabled", "add", "subtract", "rev_subtract", "min", "max", "d3d_8", "subtract"];
const CULL: [Option<&str>; 4] = [None, Some("none"), Some("back"), Some("front")];
const DEPTH_TEST: [&str; 4] = ["always", "less", "equal", "less_equal"];
const STENCIL_OP: [&str; 8] = ["keep", "zero", "replace", "incr_sat", "decr_sat", "invert", "incr", "decr"];
const STENCIL_FUNC: [&str; 8] = ["never", "less", "equal", "less_equal", "greater", "not_equal", "greater_equal",
    "always"];

fn s(x: &str) -> Value {
    Value::Str(x.into())
}

/// GfxStateBits.loadBits decoded (material.py `state_bits`).
pub fn state_bits(b0: u32, b1: u32) -> Value {
    let mut out = vec![
        ("color_write_rgb", Value::Bool(b0 & 0x8000000 != 0)),
        ("color_write_alpha", Value::Bool(b0 & 0x10000000 != 0)),
        ("cull", CULL[((b0 >> 14) & 3) as usize].map(s).unwrap_or(Value::Null)),
        ("wireframe", Value::Bool(b0 & 0x80000000 != 0)),
        ("srgb_write", Value::Bool(b0 & 0x40000000 != 0)),
    ];
    let alpha = match b0 & 0x3000 {
        _ if b0 & 0x800 != 0 => Value::Null,
        0x1000 => Value::List(vec![s("greater"), Value::Int(0)]),
        0x2000 => Value::List(vec![s("less"), Value::Int(128)]),
        0x3000 => Value::List(vec![s("greater_equal"), Value::Int(128)]),
        _ => Value::Null,
    };
    out.push(("alpha_test", alpha));
    let blend = if b0 & 0x700 != 0 {
        Value::map(vec![
            ("op", s(BLEND_OP[((b0 >> 8) & 7) as usize])),
            ("src", s(BLEND[(b0 & 0xF) as usize])),
            ("dst", s(BLEND[((b0 >> 4) & 0xF) as usize])),
            ("op_alpha", s(BLEND_OP[((b0 >> 24) & 7) as usize])),
            ("src_alpha", s(BLEND[((b0 >> 16) & 0xF) as usize])),
            ("dst_alpha", s(BLEND[((b0 >> 20) & 0xF) as usize])),
        ])
    } else {
        Value::Null
    };
    out.push(("blend", blend));
    out.push(("depth_write", Value::Bool(b1 & 1 != 0)));
    out.push(("depth_test", if b1 & 2 != 0 { Value::Null } else { s(DEPTH_TEST[((b1 >> 2) & 3) as usize]) }));
    out.push(("polygon_offset", Value::Int(((b1 >> 4) & 3) as i128)));
    let stencil = if b1 & 0x40 != 0 {
        let two = b1 & 0x80 != 0;
        let front = ((b1 >> 8) & 0x1FF, (b1 >> 17) & 7);
        let back = if two { ((b1 >> 20) & 0x1FF, b1 >> 29) } else { front };
        let side = |(ops, func): (u32, u32)| {
            Value::map(vec![
                ("pass", s(STENCIL_OP[(ops & 7) as usize])),
                ("fail", s(STENCIL_OP[((ops >> 3) & 7) as usize])),
                ("zfail", s(STENCIL_OP[((ops >> 6) & 7) as usize])),
                ("func", s(STENCIL_FUNC[func as usize])),
            ])
        };
        Value::map(vec![("front", side(front)), ("back", side(back)), ("two_sided", Value::Bool(two))])
    } else {
        Value::Null
    };
    out.push(("stencil", stencil));
    Value::map(out)
}

/// The sampler state (material.py `sampler`).
pub fn sampler(st: i128) -> Value {
    let f = st & 7;
    let filter = match f {
        1 => "nearest".to_string(), 2 => "linear".into(), 3 => "aniso2x".into(), 4 => "aniso4x".into(),
        _ => format!("filter_{f}"),
    };
    let mip = match (st >> 3) & 3 { 1 => "nearest", 2 => "linear", _ => "none" };
    Value::map(vec![
        ("filter", Value::Str(filter)),
        ("mip", s(mip)),
        ("clamp_u", Value::Bool(st & 0x20 != 0)),
        ("clamp_v", Value::Bool(st & 0x40 != 0)),
        ("clamp_w", Value::Bool(st & 0x80 != 0)),
    ])
}

fn name_of(x: Option<&Value>) -> Option<String> {
    x.and_then(|v| v.get("name")).and_then(Value::as_str).map(str::to_string)
}

/// Technique sets by name over the zones (material.py `Techsets`): (zone, header).
pub fn techsets_by_name(views: &mut [View]) -> HashMap<String, (usize, u64)> {
    let mut out = HashMap::new();
    for (i, v) in views.iter_mut().enumerate() {
        for (n, h) in v.linked("techset") {
            if let Some(n) = n.filter(|n| !n.starts_with(',')) {
                out.entry(n).or_insert((i, h));
            }
        }
    }
    out
}

/// The material at `h` of zone `zi` (material.py `read`): its technique set from this zone, or for a stub from
/// any zone.
pub fn read(views: &mut [View], zi: usize, h: u64, techsets: &HashMap<String, (usize, u64)>,
            local: &HashMap<String, u64>) -> Value {
    let m = views[zi].asset("material", h, 4);
    let info = m.get("info").cloned().unwrap_or(Value::Null);
    let name = info.get("name").and_then(Value::as_str).unwrap_or("").to_string();
    if name.starts_with(',') {
        return Value::map(vec![("name", Value::Str(name)), ("stub", Value::Bool(true))]);
    }
    let mut out = vec![
        ("name", Value::Str(name)),
        ("sortKey", Value::Int(info.int("sortKey"))),
        ("gameFlags", Value::Int(info.int("gameFlags"))),
        ("surfaceTypeBits", Value::Int(info.int("surfaceTypeBits"))),
        ("stateFlags", Value::Int(m.int("stateFlags"))),
        ("cameraRegion", Value::Int(m.int("cameraRegion"))),
        ("textureAtlas", Value::List(vec![Value::Int(info.int("textureAtlasRowCount")),
                                          Value::Int(info.int("textureAtlasColumnCount"))])),
    ];
    let r = name_of(m.get("techniqueSet"));
    out.push(("techset", opt_str(r.clone().map(|n| n.trim_start_matches(',').to_string()))));
    let mut ts = Value::Null;
    if let Some(r) = &r {
        let found = if let Some(stub) = r.strip_prefix(',') {
            techsets.get(stub).copied()
        } else {
            local.get(r.as_str()).map(|&th| (zi, th))
        };
        match found {
            Some((z, th)) => ts = views[z].asset("techset", th, 3),
            None => out.push(("techset_missing", Value::Bool(true))),
        }
    }
    let mut textures = Vec::new();
    let mut tex_names: Vec<(i128, Option<String>)> = Vec::new();
    for t in m.get("textureTable").map(Value::as_list).unwrap_or_default() {
        let hash = t.int("nameHash");
        let tname = TEXTURE_NAMES.iter().find(|n| name_hash(n) as i128 == hash).map(|n| n.to_string());
        tex_names.push((hash, tname.clone()));
        let ch = |k: &str| Value::Str(char::from((t.int(k) & 0xFF) as u8).to_string());
        let mut e = vec![
            ("name", opt_str(tname)),
            ("nameHash", Value::Int(hash)),
            ("nameStart", ch("nameStart")),
            ("nameEnd", ch("nameEnd")),
            ("semantic", semantic(t.int("semantic"))),
            ("sampler", sampler(t.int("samplerState"))),
        ];
        let u = t.get("u").cloned().unwrap_or(Value::Null);
        if t.int("semantic") == 11 {
            let water = match &u {
                Value::Map(pairs) if u.get("image").is_some() => Value::Map(
                    pairs.iter().map(|(k, v)| (k.clone(), if k == "image" { opt_str(name_of(Some(v))) } else { v.clone() })).collect()),
                other => other.clone(),
            };
            e.push(("water", water));
            e.push(("image", opt_str(name_of(u.get("image")))));
        } else {
            e.push(("image", opt_str(name_of(Some(&u)))));
        }
        textures.push(Value::map(e));
    }
    out.push(("textures", Value::List(textures)));
    let mut consts = Vec::new();
    let mut const_names: Vec<(i128, Value)> = Vec::new();
    for c in m.get("constantTable").map(Value::as_list).unwrap_or_default() {
        let n = c.get("name").cloned().unwrap_or(Value::Null);
        const_names.push((c.int("nameHash"), n.clone()));
        consts.push(Value::map(vec![
            ("name", n),
            ("nameHash", Value::Int(c.int("nameHash"))),
            ("value", c.get("literal").cloned().unwrap_or(Value::Null)),
        ]));
    }
    out.push(("constants", Value::List(consts)));
    let states: Vec<Value> = m.get("stateBitsTable").map(Value::as_list).unwrap_or_default().into_iter().cloned().collect();
    let entries = m.get("stateBitsEntry").map(Value::as_list).unwrap_or_default();
    let tq_list: Vec<Value> = ts.get("techniques").map(Value::as_list).unwrap_or_default().into_iter().cloned().collect();
    let mut techs = Vec::new();
    for (i, kind) in techniques().into_iter().enumerate() {
        let sb = entries.get(i).and_then(|v| v.as_int()).unwrap_or(0xFF);
        if sb == 0xFF {
            continue;
        }
        let bits = states[sb as usize].get("loadBits").map(Value::as_list).unwrap_or_default();
        let b = |k: usize| bits.get(k).and_then(|v| v.as_int()).unwrap_or(0) as u32;
        let mut e = vec![("state", state_bits(b(0), b(1)))];
        if let Some(tq) = tq_list.get(i).filter(|t| t.get("passArray").is_some()) {
            e.push(("name", tq.get("name").cloned().unwrap_or(Value::Null)));
            e.push(("flags", Value::Int(tq.int("flags"))));
            let passes = tq.get("passArray").map(Value::as_list).unwrap_or_default()
                .into_iter().map(|p| pass(p, &tex_names, &const_names)).collect();
            e.push(("passes", Value::List(passes)));
        }
        techs.push((kind, Value::map(e)));
    }
    out.push(("techniques", Value::Map(techs)));
    Value::map(out)
}

fn hex8(h: i128) -> String {
    format!("{:08X}", h as u32)
}

fn pass(p: &Value, tex: &[(i128, Option<String>)], consts: &[(i128, Value)]) -> Value {
    let mut args = Vec::new();
    for a in p.get("args").map(Value::as_list).unwrap_or_default() {
        let t = a.int("type");
        let tname = ARG_TYPES.get(t as usize).map(|s| s.to_string());
        let mut e = vec![("type", tname.map(Value::Str).unwrap_or(Value::Int(t))), ("dest", Value::Int(a.int("dest")))];
        let u = a.get("u").cloned().unwrap_or(Value::Null);
        let val = u.int("value");
        match t {
            1 | 8 => e.push(("value", u.get("literalConst").cloned().unwrap_or(Value::Null))),
            2 | 3 => {
                let n = tex.iter().find(|(h, _)| *h == val).map(|(_, n)| n.clone().unwrap_or_else(|| hex8(val)))
                    .unwrap_or_else(|| hex8(val));
                e.push(("texture", Value::Str(n)));
            }
            0 | 7 => {
                let n = consts.iter().find(|(h, _)| *h == val).map(|(_, n)| n.clone()).unwrap_or(Value::Str(hex8(val)));
                e.push(("constant", n));
            }
            4 | 6 => e.push(("code_const", Value::map(vec![
                ("index", Value::Int(val & 0xFFFF)),
                ("firstRow", Value::Int((val >> 16) & 0xFF)),
                ("rowCount", Value::Int(val >> 24)),
            ]))),
            _ => e.push(("code_sampler", Value::Int(val))),
        }
        args.push(Value::map(e));
    }
    let nm = |k: &str| opt_str(name_of(p.get(k)));
    Value::map(vec![
        ("vertexShader", nm("vertexShader")),
        ("pixelShader", nm("pixelShader")),
        ("vertexDecl", nm("vertexDecl")),
        ("perPrimArgCount", Value::Int(p.int("perPrimArgCount"))),
        ("perObjArgCount", Value::Int(p.int("perObjArgCount"))),
        ("stableArgCount", Value::Int(p.int("stableArgCount"))),
        ("args", Value::List(args)),
    ])
}
