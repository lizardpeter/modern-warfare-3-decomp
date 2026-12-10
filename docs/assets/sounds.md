# Sounds, string tables, raw files

## Sounds

Reader: `tools/assets/sound.py`. An alias list (snd_alias_list_t) holds aliases (snd_alias_t, 0x98): names, volume,
pitch, distances, flags, falloff curve, speaker map, and a SoundFile (Load_SoundFile 1400FCD40): type 1 a loaded
sound, else a streamed one, `dir` and `name`, the file `sound/<dir>/<name>` in the archives (iw_11-iw_19 and the
localized ones; .wav or .mp3 as they are).

A loaded sound (LoadedSound, Load_LoadedSound 1400FA5B0): a WAVEFORMATEX's first 0x10 bytes from +8 (PCM on every
sound measured), dataLen bytes of samples at +0x38, which 1403597E0 copies into the sound system's buffer: the
samples alone, no RIFF header (`to_wav` adds one). Stubs (',name') have zero fields here.

## String tables

Reader: `tools/assets/stringtable.py`: StringTable (name, columns, rows, cells of {string, hash}) as rows and CSV. A
table a later zone loads replaces the earlier one of the same name.

## Raw files, scripts, localized strings

Reader: `tools/assets/rawdata.py`. RawFile and ScriptFile buffers with compressedLen > 0 are zlib streams inflating
to len (every one in patch_mp and common_mp does); ScriptFile's bytecode follows as it is. LocalizeEntry: key and
text.

Rust: `misc.rs` in the `iw5zone` crate, checked against these readers by `tests/assets/readers_check.py`.
