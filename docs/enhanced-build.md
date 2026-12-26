# The enhanced build in the game

The enhanced build (`enhanced/`, `records/patches.tsv`) loads into the original Store multiplayer executable
`iw5mp_ship.exe` (package 2.0.3.0, linked 2024-10-31). Single player is not supported yet: it runs unchanged.
Ported from black-ops-2-decomp's loader; MW3's Store exe imports no XInput, so the loader is an `X3DAudio1_7.dll`
instead of BO2's `XINPUT1_4.dll`.

## Install

Enhanced multiplayer requires AVX2 and OS support for saving XMM and YMM registers. Update both DLLs together.
The loader checks once before loading the enhanced DLL and logs a startup error in `iw5_enhanced.log` on unsupported systems.

1. Build, or download from a CI run of `Checks` (artifact `iw5mp_ship-enhanced`):

       python3 tools/build_runtime.py     # -> build/iw5mp_ship/runtime/X3DAudio1_7.dll, iw5_enhanced.dll

2. Copy both DLLs into the folder that holds `iw5mp_ship.exe`. The game has to run from a folder you can add files
   to (your own unpacked copy): the Store's install folder is protected.
3. Start multiplayer. `iw5_enhanced.log` next to the DLLs says what was installed.

To go back to the original game, delete the two DLLs. Nothing else on disk or in the system is changed.

## How it loads

`iw5mp_ship.exe` imports `X3DAudioInitialize` and `X3DAudioCalculate` from `X3DAudio1_7.dll`. The Store package
doesn't ship that DLL (it comes from the DirectX runtime in the system folder) and it isn't one of Windows'
KnownDLLs, so Windows looks in the game's folder first. The loader there (`runtime/loader/x3daudio_proxy.c`):

- forwards both functions to the system's `X3DAudio1_7.dll`, so audio is as before (if the system copy is missing,
  the game couldn't run without the loader either; the loader says so instead of crashing later);
- checks the executable by its PE timestamp and image size: only `iw5mp_ship.exe` 2.0.3.0 gets the enhanced build;
  any other executable (single player) only gets the forwarding;
- loads `iw5_enhanced.dll`, checks that its redirect table was built for this executable and that every function it
  replaces still starts with the bytes the build saw, and only then writes a 14-byte jump at each replaced function's
  entry to its replacement in the DLL. If anything doesn't match, the game stops with a message in the log rather
  than running half-patched.

In the game the DLL runs only its replacements: every other reconstructed function it holds is a jump into the
exe's own copy (exe first, `tools/runtime_link.py`). The build checks that no code reachable from a replacement can
reach anything not identified in the exe yet.

## Multiplayer enhancements

**P0001, raw mouse input:**
- **Raw input.** The view turns by the mouse's own counts, read on a thread of its own from Windows' raw input. The
  original turned by how far the Windows cursor moved, so Windows' pointer speed and "Enhance pointer precision"
  acceleration applied, and a fast flick could be cut short at the screen's edge (B0001).
- **No acceleration, no smoothing.** `cl_mouseAccel` and `m_filter` do nothing (B0002), the remote-control views
  included.
- **High DPI and polling rates.** Counts are added up in 64-bit counters, never rounded, and each report is handled
  on the input thread, not the game's, so an 8 kHz mouse costs the game nothing. Nothing is lost between frames.
- **No fallback.** If Windows refuses raw input, the game stops with an error naming the Windows error code; it never
  quietly goes back to the cursor.
- Menus keep the cursor as before.

**P0002, MW2019 sensitivity:**
- **`m_sens`, in MW2019's units.** One count turns the view by `m_sens` x 0.0066 degrees: the same number gives the
  same cm/360 as in Modern Warfare (2019). The default is 1.5 (about 29 cm per 360 degrees at 3200 DPI); the range is
  0.01 to 100, and it's saved in the config like any archived setting (`seta m_sens 1.5`, or `/m_sens 1.5` in the
  console).
- **The same at any field of view.** Hip fire and aiming down sights turn alike; the FOV scale doesn't apply (B0004).
  The menu's mouse sensitivity no longer turns the view; set `m_sens` instead.
- **Inverted look** follows the menu's option (`m_pitch`'s sign), as before.
- **Exact over many frames.** The view angles are kept in double precision between frames, so a movement split over
  more frames (higher polling and frame rates) ends at the same angle, and the yaw is kept within +-180 degrees, so
  small movements stay exact however long you play (B0003).

**P0003, local startup** (docs/online.md). The DLL is the game's GDK runtime: the local profile (signed in
locally, under the name P0048 sets), task queues, networking, the title's constants and saves (P0017: in the game folder's
`players\`) are answered inside it; Store and package queries return unavailable. (P0005, which skipped the Xbox Live
SDK's initialization, is withdrawn: the original startup runs.)

**P0004, P0006 and P0007, vendor services** (docs/online.md). The Xbox HTTP provider reports no network.
DemonWare DNS, UDP, TCP, and vendor WinHTTP requests fail at their respective entry points, except where they reach
the local DemonWare. The engine's own UDP networking remains available.

**P0008, P0015 and P0016, the local DemonWare** (docs/online.md). Auth, the lobby and bdNet's address and NAT type
discovery are served on loopback inside the DLL; the local networking interface reports the network present. That is
what the native PLAY button waits for (docs/online.md, "What PLAY waits for").

**P0041, P0042 and P0046, current libraries** (docs/external-libraries.md). Decompression and compression run on zlib 1.4 instead of
1.1.4 from 2002. The key exchange between players, the signature check of fast files and every hash run on LibTomCrypt 1.18.2 instead
of 1.17, with stricter checks of a key another player sends. The signature check accepts and refuses the same as before, and is a
little faster. Files, network messages and keys keep their form, so players with and without the enhanced build still meet.

**P0045, the archive reader** (docs/external-libraries.md). `.iwd` files are read by minizip from zlib 1.4 instead of the 1998 version. A
damaged or hostile archive gives an error or an empty file instead of a hang or a read outside the game's buffers, and listing the archives
at startup is faster.

**P0044, JPEG pictures** (docs/external-libraries.md). The pictures the menus download — other players' screenshots and their
thumbnails, and the message of the day — go through libjpeg-turbo 3.2.2 instead of the game's stb_image 1.29. Progressive and
gray JPEGs now show, and three ways a hostile or broken download could crash or hang the game are closed (B0047, B0048, B0049).
The screenshot and video writer is unchanged.

The physics engine, ODE 0.5, stays the game's own copy on purpose: it has structures and
joints of its own that a newer one lacks, and a newer one moves things a little differently
(docs/external-libraries.md, "ODE, the physics engine's solver").

**P0019, a clean menu.** The build number ("2.0.3") is no longer drawn in the corner of the menus;
`/ui_drawBuildNumber 1` (archived) brings it back, as in black-ops-2-decomp.

**P0020, everything in the game's folder.** The game's own files (`players2\`: config, profiles, stats) are next
to `iw5mp_ship.exe` however the game is started (the original used the working directory). Together with the DLL's
(`players\` saves, `players2\demonware\`, `iw5_enhanced.log`), nothing is written to AppData or anywhere else
outside the game's folder.

**P0021, the microphone left alone.** The original sets every Windows recording device to 100% (and mutes or
unmutes it with `winvoice_mic_mute`) when voice chat starts, and only puts them back on a clean exit, so a crash left
the system microphone at 100% for every other program. The enhanced build never touches the devices.
`winvoice_mic_mute 1` mutes the game's own microphone instead: nothing is sent to the other players, even with the
talk key held. `winvoice_mic_reclevel` no longer does anything; the game's own gain is `winvoice_mic_scaler`. As
black-ops-2-decomp's P0001.

**P0022, the frame rate.** `com_maxfps` goes up to 1000 (0 is uncapped) and is kept in `players2\config_mp.cfg`
(`seta com_maxfps 240`); the default is 333 instead of 85 (a value already in the config is kept). Frames start exactly 1 / `com_maxfps` apart on the performance
counter: 144 is 144 (the original's whole-millisecond cap ran 144 at 166 and 240 at 250), and the wait ends within
microseconds of its deadline on a high-resolution timer. The original's `Sleep(1)` at the start of every frame, a
millisecond or more of latency and a cap of a few hundred frames per second, is gone.

**P0023, field of view and defaults.** `cg_fov` and `cg_fovScale` are no longer cheat-protected and are saved in
`players2\config_mp.cfg` (`seta cg_fovScale 1.6`); the original put a config file's value back to the default.
`r_vsync` defaults to off and `cg_fovScale` to 1.6. A value already set is kept.

**P0024, key timing.** Key presses and releases are timed on the game's own clock to the millisecond, from the raw
input thread, instead of the Windows message's time (another clock, in 15.6 ms steps). A movement key's first and
last frames now count the part of the frame it was held, as BO2's P0004.

**P0025, a console.** The Store build was linked without one (no `toggleconsole`, no input line, no drawing; most
of what printed to it is gone too). The enhanced build adds its own:
- **Open and close** with the key below Escape (`` ` `` / `~` on a US keyboard; the same key on any layout).
  Escape also closes it.
- **Enter runs the line.** A setting's name alone shows its value and its default (`com_maxfps` →
  `com_maxfps is "165"  (default "333")`); a name and a value sets it (`com_maxfps 240`, sent as `set ...`) and shows
  the result; anything else goes to the game's command buffer as typed (`map mp_seatown`, `disconnect`), with a note
  when the name isn't one of the game's commands. A leading `/` is fine.
- **Tab** completes a command or setting name, or lists what matches. `cmdlist` lists the commands and
  `dvarlist [prefix]` the settings with their values; `clear` (or Ctrl+L) clears the output.
- **Up/Down** recall the last 32 lines, **Page Up/Down** and the mouse wheel scroll the output, **Ctrl+V** pastes.
- While it's open, typing, clicks and mouse look don't reach the game; releasing a key you were holding still does,
  so you don't keep walking. Alt+Enter and Alt+Tab work as usual.

It's drawn over everything on the top half of the screen with the game's console font, right after the full-screen
menus, where the reference draws `Con_DrawConsole`. The loader reaches that spot by pointing one call in
`SCR_UpdateFrame` (to `UI_RefreshFullscreen`) at the DLL, the same mechanism as P0014's `Com_Init` hook: the loader
checks both calls' bytes before changing anything.

**P0026, defaults that stay.** Two things in the game put the old values back. `default_mp.cfg` sets
`cg_fovscale 1` (the original default, written out) every time your profile loads, before your own config; the
enhanced defaults are now set again right after it, so your config still wins and a fresh install starts at 1.6. And
the end of every match sent each player `cg_fovScale` from the server, which the client accepted; the client now keeps
`cg_fov` and `cg_fovScale` to itself. Values already saved in `config_mp.cfg` stay as they are.

**P0034, field of view in MW2019's numbers.** `cg_fovMW2019` is the one FOV setting now, in MW2019's units: the
horizontal field of view on a 16:9 screen, 60 to 120. The default, 119.26, is the same view as before (`cg_fov 65` x
`cg_fovScale 1.6`). The game works out `cg_fovScale` from it every frame, so `cg_fovScale` no longer needs setting
(anything that sets it, `default_mp.cfg` included, is replaced on the next frame), and hip fire is exactly the number
you set whatever the menu's FOV slider says. Scopes and iron sights zoom relative to it, as MW2019's "Affected": a
wider FOV widens the sights too. Ultrawide screens keep the same vertical view and see more to the sides.
`seta cg_fovMW2019 110` in the console sets and saves it.

**P0027, `cg_drawFPS`.** The setting existed but its drawing code was left out. `cg_drawFPS 1` shows the frame rate
over the last half second in the top right corner; `2` adds the lowest and highest frame rate of the last second; `3`
adds the average and longest frame in milliseconds (where a hitch shows). `cg_drawFPSLabels 0` drops the labels. It
isn't saved in the config; `seta cg_drawFPS 1` saves it.

**P0028-P0030, security fixes** (docs/security.md): SOCKS5 credentials bounded, key names from 0x80 up, wildcard
matching without recursion.

**P0031, every display mode.** The game kept only the first 256 modes the graphics driver lists, counting
duplicates and sizes it never offers, so on a monitor with many sizes and rates the largest sizes and highest refresh
rates (often the monitor's own) were missing from the resolution and refresh-rate options. Now duplicates and sizes
below 640x480 take no room, and if more than 256 are left the monitor's own size is kept first, then the highest
rates. There's no cap at 240 Hz: any rate the driver lists is offered.

**P0047, no stutter from new materials (Vulkan).** With `+set r_vulkan 1`, the renderer prepares everything a map's
materials can be drawn with while the map loads, on threads that give way to the game's, instead of the moment you first
see them. It also remembers what you were shown in earlier matches (`players2\vulkan\`) and prepares that first, and keeps
the graphics driver's own cache there. If the preparation isn't done when the match could start, the loading screen stays
for it, at most `r_vkPipelineWait` milliseconds (5000; 0 never waits; `seta` saves it). `r_vkPipelineThreads` (0: half of
your processor's threads, at most 8) takes effect the next time the game starts. The folder can be deleted at any time.

**P0032, a microsecond clock and fractional render time.** The game counted time in whole milliseconds, so at 333
fps a frame lasts 3 ms one time and 2 or 4 the next while the screen shows it for 3.003 ms: other players and the
world moved in uneven steps, the judder that grows with the frame rate. `Sys_Milliseconds` now reads the performance
counter (whole milliseconds as before, from one base, so nothing that counts in them changes), and each frame the
client also keeps the time in microseconds. Other players, vehicles and moving objects are drawn at that exact time
between snapshots, so each frame moves them by the frame's real length. When the server nudges the client's clock by
a millisecond or two, the difference is spread over the next snapshot interval instead of showing as a hop; larger
resets still jump. Your own view is drawn at the same time: it's carried forward from where prediction left you by
how far you move in that fraction, so you no longer step in whole milliseconds against a smooth world. Spectating,
demos, turrets and vehicles keep the original view.

**P0033, movement at a fixed 5 ms tick.** The game made one movement command per frame, so how you move (jump
height included) depended on your frame rate, and so did how far back prediction could correct (381 ms at 333 fps).
Now commands are made every 5 ms of game time whatever the frame rate, as if everyone played at 200 fps: the same
jumps at any fps (the 125/250/333 fps differences are gone), and prediction covers 635 ms. The view still follows
your mouse every frame, aim is interpolated between frames for the commands in between, and a button tapped between
two commands is never lost. Below 200 fps a frame makes several commands, above it most frames make none; your view
is drawn from the newest command carried forward to the frame's exact time.

**P0050, full screen** (with the Vulkan renderer, `+set r_vulkan 1`). The Store version ignored "Fullscreen" in the menu and ran
borderless. Now it is full screen: the monitor changes to the resolution and refresh rate you chose, and where the graphics
driver allows it, belongs to the game alone, which skips Windows' desktop composition. If the driver doesn't, a window covers the
monitor instead. Alt+Tab gives the desktop its own mode back and minimises the game; coming back takes it again. The refresh rate
defaults to the highest your monitor has. V-Sync, display mode, resolution, refresh rate and anti-aliasing
all work from the game's own menu. The game opens on the monitor it was last on.
- With V-Sync off frames are shown at once and may tear, in every mode.
- "Windowed (no border)" remains the default. On Windows 10 and 11 it can reach the same latency when nothing is on top of the
  game. On NVIDIA, set "Vulkan/OpenGL present method" to "Prefer layered on DXGI Swapchain" in the control panel.

**P0051, HDR** (with the Vulkan renderer). `r_hdr 1` in the console, with HDR on for the monitor in Windows' display settings.
Everything up to white looks as it does without HDR, with finer steps; what the game had to cut off at white (sunlit
surfaces, reflections, muzzle flashes, glow) now shows as bright as it computed it, up to what your monitor can do. The sky's
picture stops at white in the game's files, so it doesn't get brighter.
- It is off by default: it costs the graphics card extra work every frame, and its brightness is a matter of taste. Off, nothing changes.
- `r_hdrPaperWhite` (200): the scene's white in nits. `r_hdrInterfaceWhite` (200): the HUD's and menus'. Raise both in a bright room.
- `r_hdrPeak` (0): the brightest highlights in nits; 0 takes what the monitor reports. Set it yourself if that is wrong.
- All of them are saved and apply at once. Screenshots and recorded video are the ordinary SDR picture.
**P0048, low latency modes** (with `r_vulkan 1`; docs/vulkan.md "Low latency"). When the graphics card is the limit, frames
built as fast as the game can wait in line for it, and what you see is as old as the line is long. A low latency mode holds
each frame back at its start, before it reads your mouse and keys, just long enough that it doesn't wait. `r_lowLatency`
(saved in the config; changes at once):

| `r_lowLatency` | Mode | Needs |
| --- | --- | --- |
| -1 (default) | Automatic: Reflex or Anti-Lag 2 where the graphics card has it, else built-in | |
| 0 | Off: the game's own limit, one frame waiting | |
| 1 | Built-in | any graphics card |
| 2, 3 | NVIDIA Reflex; Reflex + Boost, which also keeps the card's clocks up when the processor is the limit | an NVIDIA driver with `VK_NV_low_latency2` |
| 4 | AMD Radeon Anti-Lag 2 | an AMD driver with `VK_AMD_anti_lag` |

- A mode your card doesn't have counts as automatic. The debug output (DebugView) says once which there are and which is used.
- `com_maxfps` works with all of them. Reflex and Anti-Lag 2 are told it and do the capping themselves.
- In every mode, off too, keys and mouse buttons are now read after the frame's wait like the mouse. The original read them before
  it, so at 144 fps a shot could be up to 7 ms older than the aim it was fired with (B0058).
- **See it:** `cg_drawFPS 3` has a second line with the time from reading the mouse to the end of the graphics card's work, and
  the mode: `input to GPU done 6.42 ms  NVIDIA Reflex, says 6.31 ms` ("says" is Reflex's own measure). It doesn't include
  the mouse's and the monitor's own delays. `r_lowLatencyLog 1` writes that and where the time goes to the debug output every second.

**P0049, late latch** (with Vulkan, `+set r_vulkan 1`; docs/vulkan.md). The frame on its way to the screen is turned by the mouse
movement that came after the frame had read the mouse, so what you see of your aim is a few milliseconds newer.
- `r_lateLatch 2` (the default): the graphics card reads the mouse itself when it gets to the scene. `1`: the camera is turned as the
  frame is handed over. `0`: off. It can be changed while playing and is saved.
- Only the picture is newer: your shots go where they always went, which is where the next frame looks.
- The weapon, its muzzle flash and the HUD stay where they are on the screen; names over heads and objective markers are where they are without it.
- It does nothing while something else decides where you look: menus, killcams, spectating, prone, ladders, turrets, vehicles, being frozen in place.
- With Vulkan the view also follows the mouse on every frame. Since P0033 it moved at the 200 Hz of the commands (B0062).

**P0054, ENHANCED OPTIONS.** OPTIONS > VIDEO has a new last line, ENHANCED OPTIONS, in the main menu and in a match: your
name, field of view, mouse sensitivity, max FPS, the FPS counter and the microphone's mute. All of it is saved. The page is made in
memory from the game's own menus, so no game file changes. LOOK's sensitivity slider now sets `m_sens` too (0.1 to 10; the page's
field takes anything from 0.01 to 100). `cg_drawFPS` is saved in the config from now on.

**P0053, your name.** `name` sets what other players see, up to 15 characters (`name lizardpeter`, or the options page). It is
"Unknown Soldier" until you do. Your stats and saves belong to the local account, not to the name, so changing it keeps them.

**P0052, `unlockall`.** Typed in the console in the menus, after PLAY has loaded your stats, it unlocks everything that can be earned:
prestige 20, level 80, every weapon with its attachments and camouflages, perks and their Pro versions, killstreaks, deathstreaks,
challenges, titles, emblems and 15 custom classes. It only raises values and can't be undone, so copy `players2\` first if
you want your progress back. Still locked is what playing never gave: Call of Duty Elite's items (two camouflages, 7 titles and 19 emblems)
and items the online service handed out.

**P0055-P0057, faster drawing work.** The parts of the renderer that prepare a frame on the processor, measured against the exe's own
code on the same data (`python3 tests/speedups/run.py --bench`, on a server processor, one thread):

| Work | Original | Enhanced |
| --- | --- | --- |
| Moving a vertex with its bones (about half of the exe's own time in a match) | 99 to 113 ns | 13 to 15 ns |
| The same with the result in ordinary memory, not the graphics card's | about 800 ns | 13 to 15 ns |
| Mixing the light on a model | 426 ns | 47 ns |
| Writing it to the texture | 28 ns | 12 ns |
| Finding what of the map a view sees | 4 to 9 us | 3 to 8 us |

These timings predate the AVX2 requirement. Skinning, visibility and lighting now call the AVX2 routines directly.
Lighting processes eight directions per iteration and packs 32 channels per store with an eight-channel tail.
In-game frame rates have not been measured.

Skinning packs all eight normal and tangent components in AVX2, including scaled bones whose components fall outside
the byte range. A rigid run using cached normals moves two vertices at once. The four interior light-grid rows use
byte shuffles to repeat boundary colours.

**P0059, Vulkan CPU work.** Register updates compare groups of four float4 values bit for bit. A 256-bit mask
tracks the registers that need uploading. L8 and A8L8 texture staging expands eight texels at once. Video capture
splits two rows of 16 pixels at a time into Y, U and V planes, preserving the shader's chroma scaling.

**P0060, lighting and texture transfers.** Vulkan writes the lighting patches in their original order. While
the texture is locked, each patch marks one bit in a 64-cell row. On unlock the renderer submits one dirty box
per contiguous run. For example, 64 adjacent lights in the same row need one box. Overlapping writes keep the last
value, and gaps never overwrite unrelated texels. Small transfers respect row and slice padding on both sides.
The visibility code shared by the renderers now transposes up to eight clipping planes at a time.

**P0061, Vulkan bindings.** Each shader records its dynamic uniform slots and image indices at creation. A change
of dynamic offset can rebind the current set without scanning unrelated descriptors. Image transitions and HDR
reads walk the recorded image indices. The order of the descriptor writes stays the same.

**P0062, Vulkan pipeline lookup.** When draw state changes or a worker queues a pipeline, the renderer uses
four unaligned AVX2 loads to read the 116-byte key. The last load ends at the last byte of the key. Three words
overlap and count only once when choosing a bucket. Collisions still require an exact comparison of the whole key.
The new bucket order can change the order of saved warm-up records. Their format and the driver cache format
stay the same.

**CPU tests.** Run `python3 tests/speedups/run.py --standalone` on AVX2 Linux with clang++ and the repository's
headers. The tests use a recording Vulkan dispatch table and local substitutes for the texture lock and voice codec.
They need no GPU or game files. The default speedup test run also includes these checks. Add `--bench` to
`--standalone` for median CPU timings of PCM gain, lighting fills, pitched copies and pipeline lookups against
reference loops. The pipeline benchmark shuffles 256 and 32,768 active keys in a half-full table.
These timings exclude driver work, encoding and GPU execution.
The skinning benchmark reports unit directions and random packed directions separately, using the same bone weights
in each. Random bytes exercise out-of-range packing far more often than a unit vector does.

**P0058, repeated models at once (Vulkan only).** With `+set r_vulkan 1`, copies of a map model that are seen together are drawn in
one call. In two views of Seatown that made 1151 draws 985, and 1899 draws 1835. `r_vkModelInstancing 0` turns it off.

**P0018, publisher files** (docs/online.md). The social configuration and the playlists (Team Deathmatch and
Free-for-all on the launch maps) the online menu needs, unless `publisher\` next to the game has its own.

Under Wine in CI, PLAY → Private Match → Start Game reaches a running match on Seatown through the native menus. A
Windows run remains to be confirmed. Online matchmaking (Find Game) has no other players to find.

## Voice chat (P0043)

Microphone gain processes 16 PCM16 samples together. The level meter sums absolute magnitudes exactly while
they fit in the 24-bit precision of a float. For louder or longer blocks it adds the clipped magnitudes in their
original order wherever rounding could change the result. The Opus frame size and packet timing stay the same.

Voice chat is Opus 1.6.1 at 48 kHz and 64 kbit/s, where the original records 8192 samples a second for Speex at about 9 kbit/s.
**Everyone in the match needs this build to hear each other.**

- **Every talker has a decoder.** The original shares one, so two players talking at once garble each other (B0044).
- **Less delay.** From the microphone's buffer to the speaker's, 86 ms in the tests instead of 426, without the network and the sound
  devices' own share. Packets go out in the game frame that recorded them (the original waits for 200 ms of them), and a
  talker starts to play with 80 ms waiting instead of 366.
- **20 ms frames.** In the tests 10 ms ones gave the same delay: what counts is how much sound waits to be played, and that has
  to cover a game frame at each end, uneven arrival and the sound card's own lead. They would allow about 10 ms less of it, for
  twice the packets.
- **Lost packets are made up for.** Packets are numbered. The last lost one is rebuilt from the rough copy Opus puts in the next
  packet, up to two before it are concealed, and late or repeated ones are left out. After the newest sound there is silence;
  the original repeats what its buffer held seconds before.
- **What it costs.** About 81 kbit/s with the packets' headers, for each player it is sent straight to: up to eight for a client
  (650 kbit/s) and two for the host, as before; the others get it passed on by a player it was sent to. `sv_voiceQuality`, the host's
  setting, is 40 to 88 kbit/s over 0 to 9. The game drops voice messages past a number a second (`maxVoicePacketsPerSec`, 100, and
  `maxVoicePacketsPerSecForServer`, 20): the defaults are now 1000 and 200, for ten times the messages.
- **No microphone, no problem.** The original switches voice chat off for a player with no recording device, so they hear nobody
  (B0045). Now they hear everyone.
- **Bad messages are harmless.** A voice message is checked whole before any of it is played or passed on. In the original one
  made for it overruns the stack of a player asked to pass it on (B0046); besides the check, the function that sends packets now
  drops what doesn't fit its buffer, whatever it came from.
- `winvoice_mic_mute` (P0021), muting other players, the talking icons, the microphone meter, `winvoice_mic_scaler` (which no longer
  distorts above 1), `winvoice_loopback` and `winvoice_save_voice` (now 48 kHz) work as before.

Not tested: real microphones and speakers, and two machines over a network. The tests run the game's own code from one buffer to
the other in an emulator.

## Testing

`tests/differential/run.py --enhanced` shows every function the enhanced build doesn't replace still matches the
original; `tests/enhanced/run.py` checks each replacement against its patch's promises (`records/patches.tsv`),
including the loader's jumps applied to the emulated exe. Both run in CI.
