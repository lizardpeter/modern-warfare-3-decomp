# Roadmap

The enhanced build is the faithful code plus deliberate, documented changes (AGENTS.md). This page lists every
enhancement the sister decomps have built (`records/patches.tsv` in black-ops-2-decomp, ghosts-decomp and
black-ops-3-decomp) or planned (their `docs/roadmap.md`), with where MW3 stands on each. Patch ids are each repo's
own: BO2 P0002 is black-ops-2-decomp's, MW3 ids are this repo's. "Check" means the MW3 side hasn't been looked at
yet; each item names what must be decompiled first.

MW3's Store build still renders with **Direct3D 9**, where BO2, Ghosts and BO3 are D3D11. Their presentation
patches don't carry over as code: on D3D9 the equivalent needs `IDirect3D9Ex` (flip-ex swap effect,
`SetMaximumFrameLatency`), or comes with the Vulkan renderer.

## Tooling

- Differential harness: in place (docs/verification.md).
- Packaged-build audit that fails if any service guard is missing from the shipped DLL (Ghosts P0023, P0032): done,
  `tools/audit_guards.py`, run by `tools/build_runtime.py` on every build (each official-service path's replacement
  at its address, no HTTP client imports) and tested by `tools/test_audit_guards.py`.

## Done

| Enhancement | MW3 | From |
|---|---|---|
| Raw mouse input, no acceleration or smoothing | P0001 | BO2 P0002, Ghosts P0001 |
| Sensitivity in MW2019 units (`m_sens * 0.0066` degrees per count) | P0002 | BO2 P0003, Ghosts P0002, BO3 P0011 |
| No official servers: DemonWare, XCurl/WinHTTP and Xbox services cut | P0004, P0006, P0007 | BO2 P0010/P0016, Ghosts P0005-P0008, BO3 P0001, P0004-P0007, P0023 |
| Local GDK runtime (user, queues, networking, XGame/XSystem) | P0003, P0010, P0016 | BO2 P0010, P0014, BO3 P0002 |
| Local DemonWare service in the DLL (auth, lobby, storage, STUN) | P0008, P0015, P0018 | BO2 P0013-P0015 |
| PLAY to a private match on the local service | P0018 and the above | BO2 P0012 (`--custom-games`) |
| Saves and config in the game folder | P0017, P0020 | BO2 P0010 (`GdkSavePath`) |
| No build number in the menus | P0019 | BO2 P0017 |
| View angles in double precision, yaw kept within a turn | P0001 | BO3 P0012 |
| Voice chat leaves the Windows recording devices alone; mute in the game | P0021 | BO2 P0001 |
| `com_maxfps` up to 1000 (archived, default 333); the cap to the microsecond; no `Sleep(1)` a frame | P0022 | BO2 P0006, Ghosts P0013 |
| `cg_fov`/`cg_fovScale` without the cheat flag, archived; `r_vsync` off and `cg_fovScale` 1.6 by default | P0023 | BO2 P0018, P0020 |
| Key events on the game's clock, to the millisecond | P0024 | BO2 P0004 |
| An in-game console (the Store build has none) | P0025 | new |
| Enhanced defaults kept from the default configs; the server can't set the field of view | P0026 | new |
| `cg_drawFPS` draws again (with frame-time ranges) | P0027 | new |
| SOCKS5 credentials bounded (stack overflow) | P0028 | Ghosts P0039 |
| Key names from 0x80 up are no key (writes before the bindings) | P0029 | Ghosts P0041 |
| Wildcard matching without recursion (exponential time) | P0030 | BO3 P0026 |
| Every display mode offered (no 256 raw-mode cut; native size and top rates first); names bounded | P0031 | BO3 P0009, P0010, Ghosts P0040 |
| `unlockall`: everything that can be earned | P0052 | BO2 P0134 |
| The player's name is a setting | P0053 | BO2 P0025, P0035 |
| An options page for the enhanced settings, and LOOK's slider for `m_sens` | P0054 | BO2's menu work |
| Skinning, view tests and model lighting with AVX2 | P0055, P0056, P0057 | BO2 P0069-P0073 |
| Copies of a map model in one draw (Vulkan) | P0058 | BO2 P0071 |
| AVX2 shader constant updates, luminance expansion and video capture (Vulkan) | P0059 | new |
| Model lighting updates, texture transfers and shader binding indices (Vulkan) | P0060, P0061 | new |
| AVX2 microphone gain and level meter | P0043 | new |

## Input

- **Keys and buttons read after the frame wait** (Ghosts P0009, BO3 P0020): already so in MW3. The client frame
  (`1400CF880`) runs `R_SyncGpu` (the GPU sync and the frame cap) first, then `IN_Frame`; `Com_Frame` then runs
  `Com_EventLoop` (keys and buttons) and `CL_Frame`, which makes the command. Nothing to change.
- **Raw input and window threads wait instead of polling** (BO3 P0013, P0014): already so. P0001's raw input thread
  blocks in `GetMessageA`, and MW3 has no window thread (the main thread pumps messages in `Com_EventLoop`).

## View

- **FOV in MW2019's units** (BO3 P0015): done, P0034. `cg_fovMW2019` (60-120, the horizontal FOV at 16:9, default
  119.26 = the earlier 65 x 1.6) sets `cg_fovScale`; aiming down sights scales with it (MW2019's "Affected", the
  user's choice). MW3 is Hor+ already (`TanHalfAngles`: tan(fovY/2) = 0.75 tan(cg_fov/2), widened by the aspect
  ratio), so wide and ultrawide screens see the same vertical FOV and more to the sides.
- **Hip fire shows exactly the set FOV** (BO3 P0016): already so in MW3. `CG_CalcFov` (14006EFD0) passes the FOV
  straight to `TanHalfAngles`; there is no lens model (BO3's `CG_CalcFOVfromLens`) to offset it.
- **A separate weapon (view model) FOV** like MW2019's Narrow/Default/Wide: not started.

## Frame rate

- **A high-resolution game clock** (Ghosts P0026: `Sys_Milliseconds` from the performance counter, fractional render
  time): done, P0032 (B0027). Entities blend at the render time; the own view is carried forward by its velocity to
  it. The view still comes from one prediction a frame; interpolating between two fixed-tick predictions comes with
  the 5 ms commands below.
- **Frame-rate-independent simulation**: fixed 5 ms user commands: done, P0033 (B0028), always on (the user's
  choice: everyone moves as at 200 fps; the frame-rate jump heights go). A 5 ms cgame tick loop for the rest of the cgame's frame-time dependencies (Ghosts P0014-P0017, P0027, P0028):
  started. The viewmodel's movement is on the 5 ms grid (P0040, B0034). Next, each found and filed as it's mapped
  (docs/cgame-frame.md): the ADS position lerp (CG_UpdateWeaponPositionToADS 14003BF80, cg.frametime),
  CG_CalculateWeaponMovement_ClientSpecific (14007A390), the view's idle and bob angles
  (BG_CalculateViewMovement_Angles), the entities' and viewmodel's XAnim, the radar, and whatever else in
  CG_DrawActiveFrame integrates cg.frametime; then, as Ghosts found, the whole frame as ticks and one presentation
  pass once enough of CG_DrawActiveFrame is reconstructed.
- **Prediction window counted in commands** (B0026): done with P0033, 635 ms at any frame rate. (BO2's B0001, "Connection interrupted" counted in commands, doesn't apply: the Store build
  has no `CG_DrawDisconnect`; `net_disconnect` is registered and never drawn.)

## Latency and presentation

- **Flip-model presentation with tearing** (BO2 P0005, Ghosts P0003, BO3 P0017): decided to come with the Vulkan
  renderer. With `r_vsync 0` the D3D9 device already presents immediately (`D3DPRESENT_INTERVAL_IMMEDIATE`, set in
  1401DF920), and `r_displayMode fullscreen` (exclusive) already tears; borderless and windowed copy through DWM (blt
  model). On D3D9 either way to flip model needs a D3D9Ex device, which has no `D3DPOOL_MANAGED` (MW3 creates every
  static texture there, 14010xxxx CreateTexture callers); D3D9Ex's own FLIPEX has no tearing flag, and a DXGI
  ALLOW_TEARING swap chain fed from D3D9Ex would add a copy and cross-API synchronisation each frame.
- **Frame-latency wait before input is read** (BO2 P0007, Ghosts P0004, BO3 P0018): the D3D11 games wait on a
  waitable swap chain; MW3's `R_SyncGpu` already waits, before input is read, until the GPU is at most one frame
  behind (event queries). What's left is the driver's own present queue, which only the Vulkan renderer controls.
- **Render thread blocks instead of spinning, one frame on the CPU at a time, present from the thread that
  finished the frame** (BO2 P0008, P0009, BO3 P0019): mostly already so in MW3, nothing to change on D3D9:
  - The render thread (1401ACA80, spawned by `Sys_SpawnRenderThread` 140289590) blocks on its backend event
    (140289A00: a 10 ms timeout only re-checks the quit flag) and takes the frame (`Sys_RendererSleep`).
  - The main thread hands over in `R_IssueRenderCommandsBegin` (1401F4EC0, `R_WakeRenderer` inlined): it waits with
    `R_ProcessWorkerCmdsWithTimeout` (14020AD60), running queued worker jobs and then blocking on an event, until
    the render thread has taken the previous frame (`smpData` 144B91420 empty). Then `Sys_WakeRenderer` (140289CE0)
    passes it on. At most two frames are in flight (`g_renderWaitCount` 144B913F8).
  - Input is read late already: `CL_Input` makes the commands in `CG_DrawActiveFrame` just before prediction
    (docs/cgame-frame.md).
  - What remains is pipelining. When the render thread is slower than the main thread, the frame built from the
    newest input waits at the hand-off for up to one render-thread frame. Under a `com_maxfps` cap the game reaches,
    neither thread waits on the other and that time is zero. Starting the main thread's frame later by the measured
    hand-off wait (the CPU half of Reflex) would remove it when uncapped and render-bound. That needs the wait timed
    in `R_IssueRenderCommandsBegin` first: measure on a real PC before building it.
- **Late latch** of the view rotation on the render thread (BO3 P0021): not started.
- **NVIDIA Reflex, AMD Anti-Lag 2 and a built-in mode**: done for the Vulkan renderer (P0048, docs/vulkan.md "Low latency"), with every
  wait of the frame ahead of its input.
- (BO2 P0011, the D3D11 fallback without NVAPI, has no D3D9 counterpart.)

## Online and platform

- **DLC owned when it's in the game folder** (BO2 P0019): not started. Needs the Store product/package callbacks
  and MW3's DLC map checks (`party_search_for_dlc_content`).
- **Remaining local DemonWare gaps** (none block a private match): `mpdata`/`metplayerdata` files, storage task 5,
  services 0x1C and 0x32, `motd` and heatmap files (docs/online.md).
- **Play between machines.** BO2 serves its lobby from the local DemonWare; Ghosts and BO3 instead add a direct
  UDP transport with a local player identity (Ghosts P0012, P0019, P0020, P0029; BO3 P0022), keyed SipHash-2-4
  packets (Ghosts P0042, BO3 P0025), loopback-only binding without a key (Ghosts P0043, BO3 P0027) and a replay
  fix (Ghosts P0044, BO3 P0028). Open: which way MW3 goes. Today the local service only serves this machine.
- **Crash reporting and debug servers off** (BO3 P0003, P0008): nothing to turn off. The Store build writes no
  minidumps and sends no reports (no dbghelp, WER or upload code; its only exception filters are the CRT startup's),
  and it has no Havok Visual Debugger. Its one `https://www.xboxlive.com` is the Xbox token audience P0006 cuts.
- **Native Vulkan renderer** replacing D3D9, no translation layers: mapped in docs/vulkan.md (the D3D9 boundary,
  shaders, the stages).
- **WASAPI low-latency audio** (BO2 roadmap): the premise doesn't hold for the Store build. Its game audio runs on
  XAudio2 2.7 (the June 2010 DirectX SDK's, `XAudio2_7.DLL` created through COM; `IXAudio2VoiceCallback` and
  `XAudio2StreamingVoiceContext` in its RTTI), which already outputs through WASAPI in shared mode. DirectSound
  (`DirectSoundCreate8`, ordinal 11; 14020B6A0) carries only voice chat's mono 16-bit streams, and WINMM only the
  microphone mixer (P0021) and timers. What's left for latency: XAudio2 mixes in 10 ms quanta over Windows' shared
  engine. Going lower means either XAudio2 2.9 (in Windows) with a smaller processing quantum, or our own mixer on
  `IAudioClient3` low-latency shared mode (2.5-3 ms periods) in place of XAudio2's voices, submixes and reverb. A
  decision for the user before starting: a large change for a few milliseconds.

## Security

Findings and fixes: `docs/security.md`. Done: the SOCKS5 credential overflow (P0028, Ghosts P0039's), key names from 0x80 up (P0029, Ghosts P0041's), recursive wildcard matching (P0030, BO3 P0026's); BO3's
unbounded `I_strcat` doesn't exist in MW3. Candidates
from the sister repos, each to confirm in MW3:

- Server-pushed dvars (Ghosts S11): done, P0035 (B0029). The Store build already had an allow-list; archived dvars
  on it are now refused.
- The remote code execution and crash bugs community clients patch for IW5, confirmed against the reconstruction:
  the HUD text directive copy (Ghosts S7, `UI_ReplaceDirective`): done, P0036 (B0030, a server-to-client stack
  overflow). Server dvars at connect (codinfo): done, P0037 (B0031), which also keeps `fs_game` (S12) from being set by a
  server.
- The party join request (Ghosts S2, MW2's `PartyHost_HandleJoinPartyRequest`, CVE-2019-20893): MW2's function
  isn't in MW3. MW3 joins through the "PartyAtomic" protocol (client_mp/partyjoining.cpp, partyhost.cpp in the
  reference: `PartyAtomic_ReadAndVerifyJoinIdentifier`, `PartyAtomicHost_AddAnonymousMember`,
  `PartyHost_AddPartyMemberToLobby`), a challenge and response with members added from session data. Its message
  reads are the audit. Checked so far: `Party_ReadMemberInfo` bounds its strings; the party state's part index
  wasn't checked (B0032, fixed by P0038), nor the member index in its member list (B0033, fixed by P0039). Still to
  read: the match rules part of the party state (`PartyClient_ParseMatchRulesFromPacket`), the header data
  (1400DAC00) and the join and migration messages.

## Later

From the BO2 roadmap, not started anywhere: threading after profiling, raised engine limits (`limit` rows), mod support (GSC and maps from the
game folder), configurable server tick and snapshot rates, and a Rust rewrite from the verified C++.
