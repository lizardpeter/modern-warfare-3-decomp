# The smallest install that plays a map

The full multiplayer install is about 9.1 GB, nearly all of it `main\*.iwd`: textures in `iw_00`-`iw_10` (7.1 GB),
streamed sounds in `iw_11`-`iw_19` (4.2 GB), English voice (mostly battle chatter) in
`localized_english_iw01`-`03` (1.3 GB). A map uses a small part of them. `tools/trim_install.py` builds an install
with only that part:

    python3 tools/trim_install.py --source <full install folder, or https://r2.houseofkublai.com/mw3/DUMP> \
        --out <folder> [--map mp_seatown --map mp_dome ...] [--max-archive-mb 400]

With `--max-archive-mb` the textures and sounds are split over `iw_00.iwd`, `iw_01.iwd` and so on, each at most that
size (every file is in one archive only, so their order doesn't matter).

It writes `zone\english\` (the nine startup fast files and each map's own, with its `_load` and `patch_` zones when
they exist) and two archives, `main\iw_00.iwd` and `main\localized_english_iw00.iwd`, holding every texture and
streamed sound those fast files name, copied byte for byte from the original archives (`trim_install.json` lists
them). From a URL it reads only those bytes. For Seatown that is about 0.9 GB: 260 MB of fast files and 630 MB of
archives (about 4,500 files from 15 of the 24 archives).

Add the exe, `XCurl.dll`, `bink2w64.dll`, `localization.txt`, `MicrosoftGame.Config`, the two enhanced build DLLs
(docs/enhanced-build.md) and `players2\profiles\active.txt` (`Local`) with
`players2\profiles\Local\config_mp.cfg` (`seta intro "0"`: the intro video isn't there). The CI smoke run
(`.github/workflows/startup-smoke.yml`) starts the game from exactly this and plays a private match on Seatown (reaching team selection with the map
drawn). Its first run stopped at "Couldn't load image 'xp'": a texture the game can't find is fatal, so the
name matching has to be complete.

## Why the game accepts it

`FS_AddIwdFilesForGameDirectory` (Store 140302670) lists `main\*.iwd`, keeps `iw_NN` with NN below 37 and
`localized_<language>_iwNN`, sorts them and puts each at the front of the search path (so a later archive's file wins,
which the tool reproduces when two archives hold the same path). It stops with "No IWD files found in /main" when
there are none, and the game needs `fileSysCheck.cfg` (in `iw_00.iwd`). "IWD modified." only compares an archive
with the checksum it had when it was first loaded in the same run. No list of archives, sizes or checksums is
checked.

## Limits

The textures and sounds kept are the ones whose names appear in the loaded fast files. A name the game builds at run
time, and never writes in a fast file, would be missed: it would show as a missing texture or a silent sound, not a
crash. Other maps need their own zones and textures (`--map`).
