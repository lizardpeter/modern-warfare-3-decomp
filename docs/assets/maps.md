# Maps

Reader: `tools/assets/mapdata.py` (`Map(view).read()`), names for entity keys from `tools/assets/tokens.py`. Checked
by `tests/assets/test_maps.py` (mp_seatown).

## World (gfx_map)

GfxWorld (0x3C8, Load_GfxWorld 1400F89A0; layout in store_types.h). `draw` holds the vertices (GfxWorldVertex, 0x2C:
position and binormal sign, D3DCOLOR colour, uv and lightmap uv as four floats, normal and tangent packed as the
model vertex's; the world vertex shaders read them so, e.g. lm_sun_fog_tc0_sm3) and the u16 indices. `dpvs.surfaces`
(GfxSurface, 0x20): firstVertex, vertexCount, triCount, baseIndex, the material, and the lightmap, reflection probe
and primary light indices. Surface i's triangles are indices[baseIndex...] each plus firstVertex.

The lightmaps (GfxLightmapArray: primary and secondary images), the reflection probes and the outdoor image carry
their pixels in the zone (image.py, "loaded"); the runtime texture arrays next to them are filled by the renderer.

Static models (`dpvs.smodelDrawInsts`, 0x58 each): origin, three axes, scale (0x34 bytes), then the model.

mp_seatown: 420,259 vertices, 12,552 surfaces, 334,861 triangles, 4,099 static models, 2 lightmaps, 10 probes.
Rendered from above, with the static models placed by their axes and scale, it is the town.

## Lights, entities, collision

- com_map: ComPrimaryLight (0x58): type, colour, direction, origin, radius, cone angles, the light def's name.
- map_ents: the entity string as G_ParseSpawnVars (14015D880) reads it: `{`, lines of `key "value"`, `}`. A key is a
  script token number (the text form is hashed into a token by 1402916B0, numbered from 0x826A). The game's code
  compares tokens, not names, and no list of token names is in the exe; tokens.py names those the script field
  tables pair with scr_const names, finding the tables and the scr_const initialiser in each build's own pseudocode:
  69 in multiplayer (classname 1668, origin 1669, model 1670, spawnflags 1671, target 1672, targetname 1673, count,
  health, dmg, angles 1677, ...), 227 in single player, whose tokens are numbered differently
  (analysis/<build>/assets/tokens.json). Other keys are given as `#<token>`.
- col_map_mp (clipMap_t, 0x200): the terrain triangles (verts, triIndices), the collision materials, the brushes
  (bounds, as midpoint and half size, contents, sides as planes with a material; `brush_polygons` clips the six
  bounding planes and the sides into faces), the static models' collision (origin, inverse scaled axes) and the
  submodels. 83% of the collision vertices are world vertices.

Rust: `mapdata.rs` in the `iw5zone` crate, checked against mapdata.py by `tests/assets/readers_check.py`.
