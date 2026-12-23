#!/usr/bin/env python3
"""Every Direct3D 9 device call in a build's disassembly: the boundary a native renderer replaces (docs/vulkan.md).

    python3 tools/renderer/d3d9_calls.py [--build iw5mp_ship]
    python3 tools/renderer/d3d9_calls.py [--build iw5mp_ship] --progress   # how much of the boundary is rebuilt

Writes analysis/<build>/renderer/d3d9_calls.tsv (one row per call site) and d3d9_functions.tsv (one row per function:
its size, sites and methods) (generated: re-run, never edit). --progress reads them with records/functions.tsv and
prints how many of the functions, bytes and sites are rebuilt and verified (status matches or integrated), as the
Black Ops 3 repo's boundary tool does. A call site is an indirect call
(`CALL [vtable + slot]`, or `CALL reg` after the slot was read into the register) through a vtable slot only IDirect3DDevice9 has (0xA8-0x3B0: no other D3D9 interface is that long); its object is the
device when the this-pointer is loaded from the device global (1444326C0, also 1441911A0) or from a command buffer
state's device field (+0x110), or when the function lies in the renderer's code (1401A8000-14020C570) and the
vtable was loaded from an object (the device arrives as an argument or in a structure there). The rest (DemonWare, sound and CRT objects with long vtables) are left out.
"""
import csv
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
METHODS = """QueryInterface AddRef Release TestCooperativeLevel GetAvailableTextureMem EvictManagedResources GetDirect3D
GetDeviceCaps GetDisplayMode GetCreationParameters SetCursorProperties SetCursorPosition ShowCursor
CreateAdditionalSwapChain GetSwapChain GetNumberOfSwapChains Reset Present GetBackBuffer GetRasterStatus
SetDialogBoxMode SetGammaRamp GetGammaRamp CreateTexture CreateVolumeTexture CreateCubeTexture CreateVertexBuffer
CreateIndexBuffer CreateRenderTarget CreateDepthStencilSurface UpdateSurface UpdateTexture GetRenderTargetData
GetFrontBufferData StretchRect ColorFill CreateOffscreenPlainSurface SetRenderTarget GetRenderTarget
SetDepthStencilSurface GetDepthStencilSurface BeginScene EndScene Clear SetTransform GetTransform MultiplyTransform
SetViewport GetViewport SetMaterial GetMaterial SetLight GetLight LightEnable GetLightEnable SetClipPlane GetClipPlane
SetRenderState GetRenderState CreateStateBlock BeginStateBlock EndStateBlock SetClipStatus GetClipStatus GetTexture
SetTexture GetTextureStageState SetTextureStageState GetSamplerState SetSamplerState ValidateDevice SetPaletteEntries
GetPaletteEntries SetCurrentTexturePalette GetCurrentTexturePalette SetScissorRect GetScissorRect
SetSoftwareVertexProcessing GetSoftwareVertexProcessing SetNPatchMode GetNPatchMode DrawPrimitive DrawIndexedPrimitive
DrawPrimitiveUP DrawIndexedPrimitiveUP ProcessVertices CreateVertexDeclaration SetVertexDeclaration
GetVertexDeclaration SetFVF GetFVF CreateVertexShader SetVertexShader GetVertexShader SetVertexShaderConstantF
GetVertexShaderConstantF SetVertexShaderConstantI GetVertexShaderConstantI SetVertexShaderConstantB
GetVertexShaderConstantB SetStreamSource GetStreamSource SetStreamSourceFreq GetStreamSourceFreq SetIndices GetIndices
CreatePixelShader SetPixelShader GetPixelShader SetPixelShaderConstantF GetPixelShaderConstantF
SetPixelShaderConstantI GetPixelShaderConstantI SetPixelShaderConstantB GetPixelShaderConstantB DrawRectPatch
DrawTriPatch DeletePatch CreateQuery""".split()
DEVICE_GLOBALS = ("0x1444326c0", "0x1441911a0")
RENDERER = (0x1401A8000, 0x14020C570)
CALL = re.compile(r"^(?:CALL|JMP) qword ptr \[(R[A-Z0-9]+) \+ 0x([0-9a-f]+)\]$")
CALL_REGISTER = re.compile(r"^(?:CALL|JMP) (R[A-Z0-9]+)$")
SLOT_LOAD = re.compile(r"^MOV R[A-Z0-9]+,qword ptr \[(R[A-Z0-9]+) \+ 0x([0-9a-f]+)\]$")
VOLATILE = {"RAX", "RCX", "RDX", "R8", "R9", "R10", "R11"}  # the registers a call may change (Win64)
READ_ONLY = {"CMP", "TEST", "PUSH", "CALL", "JMP", "BT"}     # instructions whose first operand is only read

# The video memory probes (IW4 PC's R_AvailableTextureMemory and its helpers) call IDirectDraw7, not the device:
# its GetAvailableVidMem has CreateTexture's offset (0xB8). The object comes from DirectDrawCreateEx.
DIRECTDRAW = {"140208960", "140208AF0", "140208C30"}
# RB_PatchModelLighting's call on a volume texture: IDirect3DVolumeTexture9::AddDirtyBox has SetGammaRamp's offset (0xA8).
TEXTURE_SITES = {"1401E8F81"}


def whole(reg):
    """A register's 64-bit name (EAX, AL and R9D -> RAX and R9)."""
    if re.fullmatch(r"R\d+[BWD]?", reg):
        return reg.rstrip("BWD")
    if len(reg) == 2 and reg[1] in "LH":
        return f"R{reg[0]}X"
    return f"R{reg.lstrip('RE').removesuffix('L')}"


def definition(lines, index, reg):
    """The index of the nearest instruction before `index` that writes `reg`, or None. It reads the listing backwards
    and doesn't follow jumps; a call ends the life of a value in a register calls don't keep."""
    for i in range(index - 1, -1, -1):
        op, _, operands = lines[i].partition(" ")
        if op == "CALL" and reg in VOLATILE:
            return None
        target = operands.split(",")[0]
        if op not in READ_ONLY and re.fullmatch(r"[A-Z0-9]+", target) and whole(target) == reg:
            return i
    return None


def this_source(lines, index, vreg):
    """Where the call's object came from: the operand its this-register was loaded from, '(REG)' when nothing before
    shows (an argument or an earlier value), or None when the vtable wasn't loaded from an object. However far back
    either load is: the compiler puts it well before the call (R_ClearScreen's is 28 instructions earlier)."""
    at = definition(lines, index, vreg)
    m = re.match(r"MOV R[A-Z0-9]+,qword ptr \[(R[A-Z0-9]+)\]$", lines[at]) if at is not None else None
    if not m or m.group(1) == "RSP":
        return None
    this = m.group(1)
    at = definition(lines, at, this)
    m = re.match(r"MOV R[A-Z0-9]+,qword ptr \[(.+)\]$", lines[at]) if at is not None else None
    return m.group(1) if m else f"({this})"


def vtable_slot(lines, index):
    """(the vtable's register, the slot's offset, the index of the instruction that reads the slot) of an indirect
    call: `CALL [reg + offset]`, or `CALL reg` with the method loaded into the register before the arguments."""
    ins = lines[index]
    m = CALL.match(ins)
    if m:
        return m.group(1), int(m.group(2), 16), index
    m = CALL_REGISTER.match(ins)
    at = definition(lines, index, m.group(1)) if m else None
    m = SLOT_LOAD.match(lines[at]) if at is not None else None
    return (m.group(1), int(m.group(2), 16), at) if m else None


def main():
    build = sys.argv[sys.argv.index("--build") + 1] if "--build" in sys.argv else "iw5mp_ship"
    base = ROOT / "analysis" / build
    sites = []
    for path in sorted((base / "disasm").rglob("*.asm")):
        func, lines = None, []
        for line in path.read_text(errors="ignore").splitlines():
            if line.startswith("; "):
                func, lines = line.split()[1], []
                continue
            if len(line) < 35 or func is None:
                continue
            va, ins = line[2:12].strip(), line[34:].strip()
            lines.append(ins)
            slot = vtable_slot(lines, len(lines) - 1)
            if not slot:
                continue
            vtable, offset, at = slot
            if offset % 8 or not 0xA8 <= offset <= 0x3B0:
                continue
            if func in DIRECTDRAW or va in TEXTURE_SITES:
                continue
            src = this_source(lines, at, vtable)
            device = bool(src) and (src in DEVICE_GLOBALS or src.endswith("+ 0x110"))
            in_renderer = RENDERER[0] <= int(func, 16) < RENDERER[1]
            if device or (in_renderer and src):
                sites.append((func, va, METHODS[offset // 8], src, "device" if device else "renderer argument"))
    out = base / "renderer" / "d3d9_calls.tsv"
    out.parent.mkdir(exist_ok=True)
    with out.open("w", newline="") as f:
        w = csv.writer(f, delimiter="\t", lineterminator="\n")
        w.writerow(["function", "site", "method", "this_from", "evidence"])
        w.writerows(sites)
    size = {r["va"]: int(r["size"]) for r in csv.DictReader(open(base / "functions.tsv"), delimiter="\t")}
    per_fn = {}
    for func, _, method, _, _ in sites:
        per_fn.setdefault(func, []).append(method)
    with (base / "renderer" / "d3d9_functions.tsv").open("w", newline="") as f:
        w = csv.writer(f, delimiter="\t", lineterminator="\n")
        w.writerow(["function", "size", "sites", "methods"])
        for func in sorted(per_fn):
            counts = {}
            for m in per_fn[func]:
                counts[m] = counts.get(m, 0) + 1
            w.writerow([func, size.get(func, ""), len(per_fn[func]),
                        " ".join(f"{m}:{n}" for m, n in sorted(counts.items()))])
    print(f"{out.relative_to(ROOT)}: {len(sites)} call sites in {len({s[0] for s in sites})} functions")


def progress(build):
    base = ROOT / "analysis" / build
    rows = list(csv.DictReader(open(base / "renderer" / "d3d9_functions.tsv"), delimiter="\t"))
    done = {r["va"] for r in csv.DictReader(open(ROOT / "records" / "functions.tsv"), delimiter="\t")
            if r["build"] == build and r["status"] in ("matches", "integrated")}
    total = sum(int(r["size"] or 0) for r in rows)
    sites = sum(int(r["sites"]) for r in rows)
    rebuilt = [r for r in rows if r["function"] in done]
    got = sum(int(r["size"] or 0) for r in rebuilt)
    got_sites = sum(int(r["sites"]) for r in rebuilt)
    print(f"{build}: {len(rows)} functions on the Direct3D 9 device boundary, {total} bytes, {sites} call sites")
    print(f"rebuilt and verified: {len(rebuilt)} functions ({100.0 * len(rebuilt) / len(rows):.1f}%), {got} bytes "
          f"({100.0 * got / total:.1f}%), {got_sites} sites ({100.0 * got_sites / sites:.1f}%)")


if __name__ == "__main__":
    if "--progress" in sys.argv:
        progress(sys.argv[sys.argv.index("--build") + 1] if "--build" in sys.argv else "iw5mp_ship")
    else:
        main()
