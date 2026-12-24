"""The enhanced Store DLL as it runs inside the game (tools/build_recon.py --build iw5mp_ship --enhanced).

In the game, only the enhanced build's replacements run from the DLL: the loader (runtime/loader) points each
replaced exe function at its replacement. Everything else stays the exe's own code. So inside the DLL:
- exe first: a function src/ defines that the build identifies in the exe (records/names.tsv, anchored matches) is a
  thunk into the exe's copy, ahead of src/'s definition. What the DLL still runs of its own is the replacements and
  what the Store inlined (verified through the Store functions that inline it);
- the redirect table (`iw5_redirects`, exported) lists each replacement: the exe function's RVA, the replacement, and
  the first 16 bytes the exe function must start with, which the loader checks before patching anything;
- checks, before anything is written: each replaced exe function is long enough for the 14-byte jump and nothing
  else jumps into those bytes; and no trap (a function or exe data this build doesn't identify yet) is reachable
  from a replacement, which in the game would crash instead of failing a test.
"""
import re
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PATCH_SIZE = 14  # jmp qword ptr [rip+0]; dq target
PROLOGUE = 16    # bytes the loader checks


class CallHook:
    """A call in the exe the loader points at a function of the DLL instead (the five-byte call kept, its target
    changed): `site` is the call's RVA, `callee` the exe function it calls (RVA and hybrid symbol, which the hook calls
    on), `hook` the DLL function's exported name and `source` the file that defines it (built with unwind tables, so
    a Com_Error longjmp can unwind through it)."""

    def __init__(self, site, callee, callee_symbol, hook, source):
        self.site, self.callee, self.callee_symbol, self.hook, self.source = site, callee, callee_symbol, hook, source


CALL_HOOKS = [
    # P0014: WinMain's only call to Com_Init, before readStats and the frame loop
    CallHook(0x33BD9E, 0x26CC20, "?Com_Init@@YAXPEAD@Z", "Enhanced_ComInit", "enhanced/qcommon/com_init_hook.cpp"),
    # P0025: SCR_UpdateFrame's call to UI_RefreshFullscreen in its inlined CL_DrawScreen, where the reference draws
    # Con_DrawConsole next
    CallHook(0xD489A, 0x2FC8A0, "?UI_RefreshFullscreen@@YAXH@Z", "Enhanced_UI_RefreshFullscreen",
             "enhanced/client_mp/cl_scrn_hook.cpp"),
    # P0026: Com_ExecStartupConfigs' "exec default_mp.cfg", followed by the enhanced defaults
    CallHook(0x26C11D, 0x25E800, "?Cbuf_AddText@@YAXHPEBD@Z", "Enhanced_ExecDefaultConfigs",
             "enhanced/universal/dvar_hooks.cpp"),
    # P0026: the server command's Dvar_SetFromStringByName (CG_SetClientDvarFromServer inlined), the field of view kept
    CallHook(0xA6639, 0x3158D0, "?Dvar_SetFromStringByName@@YAXPEBD0@Z", "Enhanced_SetClientDvarFromServer",
             "enhanced/universal/dvar_hooks.cpp"),
    # P0032: CG_DrawActiveFrame's call to CalcViewValues, the finished view moved on to the render time
    CallHook(0x70054, 0x74E60, "?CalcViewValues@@YAXH@Z", "Enhanced_CalcViewValues", "enhanced/cgame_mp/cg_view_hook.cpp"),
    # P0039: the party state member list's read of a member index, kept to the 18 member slots
    CallHook(0xDA5B7, 0x281170, "?MSG_ReadByte@@YAHPEAUmsg_t@@@Z", "Enhanced_ReadPartyMemberIndex",
             "enhanced/client_mp/partyclient.cpp"),
    # P0040: CG_AddViewWeapon's weapon movement, stepped on a fixed 5 ms grid
    CallHook(0x78F75, 0x50340, "?BG_CalculateWeaponMovement@@YAXPEAUweaponState_t@@PEAM1@Z",
             "Enhanced_CalculateWeaponMovement", "enhanced/cgame_mp/cg_weapon_grid.cpp"),
    # P0047: the materials' technique sets remapped after zones loaded (DB_PostLoadXZone's call, R_BeginFrame's): then the
    # Vulkan renderer knows the pipelines they can be drawn with
    CallHook(0x10DCFA, 0x1E7D60, "?Material_OverrideTechniqueSets@@YAXXZ", "Enhanced_OverrideTechniqueSets",
             "enhanced/gfx_vk/engine/load_hooks.cpp"),
    CallHook(0x1F4805, 0x1E7D60, "?Material_OverrideTechniqueSets@@YAXXZ", "Enhanced_OverrideTechniqueSets",
             "enhanced/gfx_vk/engine/load_hooks.cpp"),
    # P0047: CL_SetCGameTime's first snapshot, which ends the loading screen
    CallHook(0xC71AB, 0xC61F0, "?CL_FirstSnapshot@@YAXH@Z", "Enhanced_FirstSnapshot", "enhanced/gfx_vk/engine/load_hooks.cpp"),
    # P0048: Com_Frame's call to the frame itself, which with Vulkan waits first and reads its input after
    CallHook(0x26C252, 0x26C2D0, "?Com_Frame_Try_Block_Function@@YAXXZ", "Enhanced_ComFrame",
             "enhanced/qcommon/com_frame_hook.cpp"),
    # P0049: R_RenderScene's call to R_GenerateSortedDrawSurfs, with a view to cull with that is wide enough to turn later
    CallHook(0x1F9460, 0x1F86E0, "?R_GenerateSortedDrawSurfs@@YAXHHPEAXPEBUGfxViewParms@@1@Z",
             "Enhanced_GenerateSortedDrawSurfs", "enhanced/client_mp/cl_latch.cpp"),
    # P0049: FX_Update2's call to FX_SetupCamera, the effects' culling as wide
    CallHook(0x148D0E, 0x14E3E0, "?FX_SetupCamera@@YAXPEBXPEBURefdefView@@MHPEAUFxCamera@@@Z", "Enhanced_FX_SetupCamera",
             "enhanced/client_mp/cl_latch.cpp"),
    # P0049: FXIR_DrawSpriteElems' call to FXIR_DrawElement, the player's own weapon's sprites kept apart
    CallHook(0x1250A9, 0x126B80, "?FXIR_DrawElement@@YAXPEBUFxCamera@@PEBUFxElemDef@@PEBXGPEAUFxDrawState@@@Z",
             "Enhanced_DrawSpriteElement", "enhanced/client_mp/cl_latch.cpp"),
    # P0043: CL_VoicePacket's read of the packet count, the whole message checked first
    CallHook(0xD6A25, 0x281170, "?MSG_ReadByte@@YAHPEAUmsg_t@@@Z", "Enhanced_ReadVoicePacketCount",
             "enhanced/client_mp/cl_voice.cpp"),
    # P0043: the registrations of maxVoicePacketsPerSec and maxVoicePacketsPerSecForServer, for a message each frame
    CallHook(0x33829D, 0x3144C0, "?Dvar_RegisterInt@@YAPEBUdvar_t@@PEBDHHHI0@Z", "Enhanced_RegisterVoicePacketLimit",
             "enhanced/client_mp/cl_voice.cpp"),
    CallHook(0x3382CC, 0x3144C0, "?Dvar_RegisterInt@@YAPEBUdvar_t@@PEBDHHHI0@Z", "Enhanced_RegisterVoicePacketLimit",
             "enhanced/client_mp/cl_voice.cpp"),
    # P0054: cg_drawFPS's registration, archived: it is a setting in the options now
    CallHook(0x9446D, 0x314290, "?Dvar_RegisterEnum@@YAPEBUdvar_t@@PEBDPEAPEBDHI0@Z", "Enhanced_RegisterDrawFps",
             "enhanced/universal/dvar_hooks.cpp"),
    # P0054: every call of Menus_Open, the options' menus prepared first
    *(CallHook(site, 0x2EF550, "?Menus_Open@@YAXPEAUUiContext@@PEAUmenuDef_t@@H@Z", "Enhanced_Menus_Open",
               "enhanced/ui/options_menu.cpp") for site in (0x2E1528, 0x2E1B5C, 0x2EF9A3, 0x2EF9DF, 0x2F6253)),
]
CALL_HOOK_SIZE = 24  # RVA, target, the original five bytes, three bytes of padding


def vulkan_redirects():
    """records/vulkan.tsv: every exe function that holds or calls Direct3D objects, with the function that takes its
    place when the game draws with Vulkan (its exported C name). `-` needs none, for the reason in the note; an empty one
    is still to be written. Returns ((VA, replacement) of each, how many are still to be written)."""
    rows = [l.split("\t") for l in (ROOT / "records" / "vulkan.tsv").read_text().splitlines()[1:]]
    for r in rows:
        if len(r) != 4 or (r[2] == "-" and not r[3]):
            sys.exit(f"records/vulkan.tsv: {r[0]}: four columns, and a note where no replacement is needed")
    out = sorted((int(r[0], 16), r[2]) for r in rows if r[2] not in ("", "-"))
    for column, what in ((0, "address"), (1, "replacement")):
        listed = [o[column] for o in out]
        twice = {x for x in listed if listed.count(x) > 1}
        if twice:
            sys.exit(f"records/vulkan.tsv: the same {what} twice: {sorted(twice)}")
    return out, sum(not r[2] for r in rows)


def vulkan_asm(pe, redirects, missing):
    """The Vulkan renderer's replacements (`iw5_vulkan_redirects`, entries as iw5_redirects has; the DLL applies them
    itself, only when Vulkan is asked for: enhanced/gfx_vk/engine/install.cpp) and how many are still to be written
    (`iw5_vulkan_missing`: the game can't run on Vulkan until it is 0)."""
    base = pe.OPTIONAL_HEADER.ImageBase
    asm = ["\t.p2align 3", "\t.globl iw5_vulkan_missing", "iw5_vulkan_missing:", f"\t.quad {missing}",
           "\t.globl iw5_vulkan_redirects", "iw5_vulkan_redirects:", f"\t.quad {len(redirects)}"]
    for va, sym in redirects:
        head = pe.get_data(va - base, PROLOGUE)
        asm += [f"\t.quad {va - base:#x}", f"\t.quad {sym}", "\t.byte " + ", ".join(f"{b:#x}" for b in head)]
    return asm


def redirect_asm(pe, redirects):
    """The exported table: count, then per replacement RVA, address and the exe function's first bytes."""
    base = pe.OPTIONAL_HEADER.ImageBase
    asm = ["\t.data", "\t.p2align 3", "\t.globl iw5_redirects", "iw5_redirects:", f"\t.quad {len(redirects)}"]
    for va, sym in redirects:
        head = pe.get_data(va - base, PROLOGUE)
        asm += [f"\t.quad {va - base:#x}", f'\t.quad "{sym}"', "\t.byte " + ", ".join(f"{b:#x}" for b in head)]
    asm += ["\t.globl iw5_redirects_identity", "iw5_redirects_identity:",
            f"\t.long {pe.FILE_HEADER.TimeDateStamp:#x}, {pe.OPTIONAL_HEADER.SizeOfImage:#x}"]
    return asm


def call_hooks_asm(pe):
    """The exported call hook table (`iw5_call_hooks`): count, then per hook the call's RVA, the hook and the call's
    original five bytes, which must be a direct call to the verified callee."""
    asm = ["\t.p2align 3", "\t.globl iw5_call_hooks", "iw5_call_hooks:", f"\t.quad {len(CALL_HOOKS)}"]
    for h in CALL_HOOKS:
        original = pe.get_data(h.site, 5)
        if original != struct.pack("<Bi", 0xE8, h.callee - (h.site + 5)):
            sys.exit(f"the call at RVA {h.site:#x} does not target the verified {h.callee_symbol}")
        asm += [f"\t.quad {h.site:#x}", f"\t.quad {h.hook}",
                "\t.byte " + ", ".join(f"{b:#x}" for b in original), "\t.zero 3"]
    return asm


def check_targets(build, exe_path, pe, redirects):
    """Each replaced exe function has room for PATCH_SIZE bytes and no branch in the exe lands in its first PATCH_SIZE
    bytes past the entry. Its room is its code (its .pdata entry; a leaf function has none, and Ghidra's size counts) and
    the int3 bytes the linker filled up to the next function with, which nothing runs."""
    import pefile
    pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_EXCEPTION"]])
    base = pe.OPTIONAL_HEADER.ImageBase
    sizes = {base + e.struct.BeginAddress: e.struct.EndAddress - e.struct.BeginAddress
             for e in getattr(pe, "DIRECTORY_ENTRY_EXCEPTION", [])}
    # A function whose prologue was split off (shrink-wrapping) has a short first .pdata entry followed directly by the
    # entries chained to it: the function's code runs on through them (analysis/<build>/pdata.tsv's part_of column).
    part_of = {}
    pdata = ROOT / "analysis" / build / "pdata.tsv"
    if pdata.exists():
        for line in pdata.read_text().splitlines()[1:]:
            va_, size_, parent = (line.split("\t") + ["", ""])[:3]
            if parent:
                part_of[int(va_, 16)] = int(parent, 16)

    def root(a):
        while a in part_of:
            a = part_of[a]
        return a

    leaves = {}
    functions = ROOT / "analysis" / build / "functions.tsv"
    if functions.exists():
        for line in functions.read_text().splitlines()[1:]:
            va_, size_ = line.split("\t")[:2]
            leaves[int(va_, 16)] = int(size_)

    def extent(va):
        end = va + sizes.get(va, 0)
        while end in sizes and root(end) == va:
            end += sizes[end]
        if end == va:
            end += leaves.get(va, 0)
        while va < end < va + PATCH_SIZE and end not in sizes and end not in leaves and pe.get_data(end - base, 1) == b"\xCC":
            end += 1
        return end - va
    disasm = ROOT / "analysis" / build / "disasm"
    problems = []
    interiors = set()
    for va, sym in redirects:
        if extent(va) < PATCH_SIZE:
            problems.append(f"{sym} {va:X}: not a function entry with room for {PATCH_SIZE} bytes")
        interiors.update(range(va + 1, va + PATCH_SIZE))
    hits = []
    if interiors and disasm.is_dir():
        inside = "|".join(f"0x{a:x}" for a in interiors)
        scan = subprocess.run(["grep", "-rhiE", rf"(J[A-Z]*|CALL)\s+({inside})\b", str(disasm)],
                              capture_output=True, text=True)
        if scan.returncode not in (0, 1):
            sys.exit(scan.stderr)
        hits = scan.stdout.splitlines()
    elif interiors:
        branch = re.compile(r"\b(?:j\w+|callq?)\s+0x([0-9a-f]+)\b", re.IGNORECASE)
        with subprocess.Popen(["llvm-objdump", "-d", "--no-show-raw-insn", "--section=.text", str(exe_path)],
                              stdout=subprocess.PIPE, text=True) as scan:
            for line in scan.stdout:
                match = branch.search(line)
                if match and int(match[1], 16) in interiors:
                    hits.append(line.strip())
            if scan.wait():
                sys.exit(f"could not disassemble {exe_path} to check redirect targets")
    # A replaced function's own loops back to its start are gone with it: every entry is a jump before any of them runs.
    def own(line):
        source, target = re.match(r"\s*(?:\S+:)?\s*([0-9A-Fa-f]{9})\b", line), re.search(r"0x([0-9a-fA-F]+)\s*$", line.split("<")[0])
        if not source or not target:
            return False
        a, b = int(source[1], 16), int(target[1], 16)
        return any(va < b < va + PATCH_SIZE and va <= a < va + extent(va) for va, _ in redirects)
    hits = [line for line in hits if not own(line)]
    if hits:
        problems.append(f"the exe branches into the first {PATCH_SIZE} bytes of a redirect target:\n    "
                        + "\n    ".join(hits[:10]))
    if problems:
        sys.exit("enhanced replacements can't be patched in:\n  " + "\n  ".join(problems))


_MAP_LINE = re.compile(r"^\s*\w+:\w+\s+(\S+)\s+([0-9a-fA-F]{16})\s")


def check_reachable(dll, recon_map, hybrid_rows, roots):
    """No trap is reachable from the replacements. Follows direct calls and jumps, and any reference to the start of a
    function (thread procedures, window procedures), through the linked DLL; a thunk into the exe ends a path."""
    at, addr = {}, {}
    for line in recon_map.read_text().splitlines():
        m = _MAP_LINE.match(line)
        if m:
            at[int(m.group(2), 16)] = m.group(1)
            addr.setdefault(m.group(1), int(m.group(2), 16))
    traps = {}
    for row in hybrid_rows:
        sym, kind = row.split("\t")[:2]
        if kind == "unresolved-function" and sym in addr:
            traps[addr[sym]] = sym
        elif kind == "unresolved-data" and f"iw5x@{sym}" in addr:
            traps[addr[f"iw5x@{sym}"]] = sym
    starts = sorted(at)
    text = subprocess.run(["llvm-objdump", "-d", "--no-show-raw-insn", str(dll)], capture_output=True,
                          text=True, check=True).stdout
    # instructions go to the function (in the link map) they fall in: the DLL has no symbol table, so the
    # disassembler only labels exports. The build compiles one section per function, so the duplicates
    # /force:multiple loses are dropped (/opt:ref) and every byte of code belongs to a named function.
    import bisect
    body = {a: [] for a in starts}
    for line in text.splitlines():
        m = re.match(r"^\s*([0-9a-f]+):\s", line)
        if not m:
            continue
        i = bisect.bisect_right(starts, int(m.group(1), 16)) - 1
        if i >= 0:
            body[starts[i]].append(line)
    # direct branches, rip-relative references (# 0x...) and, with -mcmodel=large, the movabsq $address a call
    # through a register loads
    refs = re.compile(r"(?:callq|jmpq?|j\w+)\s+(?:0x)?([0-9a-f]+)\b|#\s+0x([0-9a-f]+)|\$0x([0-9a-f]+)")
    seen, stack, path = set(), [addr[r] for r in roots], {addr[r]: [r] for r in roots}
    hit = []
    while stack:
        f = stack.pop()
        if f in seen:
            continue
        seen.add(f)
        if f in traps:
            hit.append(" -> ".join(path[f]) + f"  (trap: {traps[f]})")
            continue
        for line in body.get(f, []):
            for a, b, c in refs.findall(line):
                t = int(a or b or c, 16)
                if t in traps and t not in seen:
                    path[t] = path[f] + [traps[t]]
                    stack.append(t)
                elif t in body and t != f and t not in seen:
                    path.setdefault(t, path[f] + [at.get(t, hex(t))])
                    stack.append(t)
    if hit:
        sys.exit("enhanced replacements reach code the build doesn't identify (it would crash in the game):\n  "
                 + "\n  ".join(hit))
    return sum(1 for f in seen if body.get(f))  # code, not the data it reads
