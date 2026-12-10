# Models

Reader: `tools/assets/xmodel.py` (`Model(view, header, surfaces).read()`). Checked by `tests/assets/test_xmodels.py`
(every model of common_mp, code_post_gfx_mp, patch_mp and mp_seatown).

## Bones

XModel (0x1A0, Load_XModel 1401025F0): numBones and numRootBones; bone names (script strings), and for the
non-root bones the parent (as a count of bones back), a quaternion (four shorts / 32767: 140343180) and a
translation; baseMat holds the base pose in model space (quaternion and translation per bone). The base pose
rebuilt from the local values (parent times local) equals baseMat on every model but the view hands, whose
tag_view is stored 60 units up in baseMat with a zero local translation (the data's own; the test lists them).

## Surfaces

Each LOD (XModelLodInfo, four, numLods used) draws numsurfs surfaces from surfIndex: its XModelSurfs asset's
surfaces, copied into the LOD by 140110CE0. A stub surfaces asset (',name') is resolved from another zone
(`Surfaces`), as DB_LinkXAssetEntry resolves it.

The vertex (GfxPackedVertex, 0x20) as the vertex declaration feeds it (140202610, element table 1404996F0 row 1)
and the model vertex shaders decode it:

| offset | data | decode |
|---|---|---|
| 0 | position, binormal sign | 4 floats |
| 0x10 | colour | D3DCOLOR: bytes B, G, R, A |
| 0x14 | uv | two 16-bit values, v at 0x14, u at 0x16: (-1)^s (1 + m/1024) 2^(e-15) (no zero case) |
| 0x18 | normal | bytes x, y, z, w: (b - 127)/127 * (w + 192)/255 per axis (the CPU skinning 1401EB030 too) |
| 0x1C | tangent | as the normal; binormal = cross(normal, tangent) * sign |

Triangles are u16 triples. Skin weights: a surface with rigid vertex lists binds each list's vertices to its bone
(boneOffset / 0x40: byte offsets into the 64-byte bone matrices); otherwise vertsBlend holds vertCount[0..3]
vertices of 1, 2, 3 and 4 bones ([b0], [b0, b1, w1], ...; weights / 65536, the first bone taking the rest: 1401EB300,
1401EB700).

A textured render of mp_seatown's crates and the whole town with its 4,099 placed static models were used to look
at the result (docs/assets/maps.md).

Rust: `xmodel.rs` in the `iw5zone` crate, checked against xmodel.py by `tests/assets/readers_check.py`.
