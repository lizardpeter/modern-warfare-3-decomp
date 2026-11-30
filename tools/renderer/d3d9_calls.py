#!/usr/bin/env python3
"""Every Direct3D 9 device call in a build's disassembly: the boundary a native renderer replaces (docs/vulkan.md).

    python3 tools/renderer/d3d9_calls.py [--build iw5mp_ship]

Writes analysis/<build>/renderer/d3d9_calls.tsv (generated: re-run, never edit). A call site is an indirect call
through a vtable slot only IDirect3DDevice9 has (0xA8-0x3B0: no other D3D9 interface is that long); its object is the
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


def this_source(lines, vreg):
    """Where the call's object came from: the operand its this-register was loaded from, '(REG)' when that load is
    outside the window (an argument or an earlier value), or None when the vtable wasn't loaded from an object."""
    for prev in reversed(lines[-12:-1]):
        m = re.match(rf"MOV {vreg},qword ptr \[(R[A-Z0-9]+)\]$", prev)
        if m:
            this = m.group(1)
            for p2 in reversed(lines[-14:-1]):
                m2 = re.match(rf"MOV {this},qword ptr \[(.+)\]$", p2)
                if m2:
                    return m2.group(1)
            return f"({this})"
    return None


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
            m = CALL.match(ins)
            if not m:
                continue
            offset = int(m.group(2), 16)
            if offset % 8 or not 0xA8 <= offset <= 0x3B0:
                continue
            src = this_source(lines, m.group(1))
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
    print(f"{out.relative_to(ROOT)}: {len(sites)} call sites in {len({s[0] for s in sites})} functions")


if __name__ == "__main__":
    main()
