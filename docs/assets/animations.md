# Animations

Reader: `tools/assets/xanim.py` (`Anim(view, header).read()`, `sample`, `sample_delta`). Checked by
`tests/assets/test_xanims.py`: every animation of common_mp (2,780) and mp_seatown uses each of its data streams
exactly, and at six times each, `sample` and `sample_delta` give what the Store's own code gives, run in Unicorn on
the same data: XAnimCalcParts (1403495F0 for numframes < 256, 14034A7F0 otherwise) for the bones, and
XAnim_CalcDeltaForTime (14034EA00) and XAnim_CalcDelta3DForTime (14034E8E0) for the root motion (15,968 samples, 418
animations with root motion).

## Parts

`boneCount[12]` (+0x15) sorts the parts: [0] no rotation, [1] a rotation about Z (two shorts: z, w) that changes,
[2] a full rotation (four shorts) that changes, [3] and [4] the same, constant; the parts' names (script strings)
are in that order. Then the translations, each naming its part with a dataByte: [5] animated with byte keys, [6]
with 16-bit keys, [7] constant (three floats from dataInt), [8] none. [9] is the number of names.

An animated part gives its key count less one in dataShort; its key frames are bytes in dataByte (numframes < 256),
else u16s inline in dataShort (fewer than 64 keys) or in `indices` (dataShort then holding a coarse table, one frame
per 256 keys, that only speeds the search). Rotation keys are in randomDataShort; translation keys in randomDataByte
or randomDataShort, scaled by the part's six floats in dataInt: mins + key * size.

## Sampling

At time t the frame is numframes * t (a float); the game finds the keys k, k+1 around its integer part, lerps
rotations and translations by (frame - key[k]) / (key[k+1] - key[k]) and normalises the summed rotation afterwards.
Translations are computed in floats, so a part with a large mins loses low bits the way the game does: read() and
sample() round each step to a float (`f32`) and match exactly.

## Root motion

XAnimDeltaPart: `trans` (size 0: one vec3; else mins, size, the keys as bytes or u16s and the key frames in place
after the struct: mins + key * size), and `quat2` (z, w shorts) or `quat` (four shorts), lerped as shorts. At t = 1
or for a one-frame animation, the last key.

## Not covered

Notetracks are read (name and time 0-1); blending, additive animations and the model-part mapping are runtime.

Rust: `xanim.rs` in the `iw5zone` crate (`read`, `sample`, `sample_delta`), checked against xanim.py, samples
included, by `tests/assets/readers_check.py`.
