"""gfx_d3d/rb_draw3d.cpp: RB_StandardDrawCommands (Store 1401B05D0).

Every step it takes is a logging fake, so the order of a view's passes and their arguments is what is compared, with the
static model cache's vertices going through fake_d3d9's buffer, the constant state it clears, the end fence and the
view's resolve target. The dvars and the view's flags take every combination that changes the path; the context passed by
address is logged by its contents.
"""
import random
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

DATA = 0x144440C00  # s_backEndData[0]: larger than OBJECTS, in the image (compared)
VIEW, DVARS = D.OBJECTS + 0x1000, D.OBJECTS + 0x4000
STATE, QUERIES, ENTRIES = 0x144191090, 0x144435AF8, 0x1447FF7F0
VERTS = random.Random(1606).randbytes(0x20 * 160)
ROOMS = (16, 21, 28, 32, 36, 42, 51, 56)


def logged(name, spec="", result=None):
    return D.logged(name, spec, result)


def flag(index):
    """A bool the world sets, with rubbish above its byte."""
    return lambda mu: 0xCC00 | mu.mem_read(DVARS + 0x200 + index, 1)[0]


def clear_color(mu):
    D.log_line(mu, f"clear color {mu.reg_read(X.UC_X86_REG_RDX) & 0xFFFFFFFF:#x}")
    D.STATE["machine"].program_write(mu.reg_read(X.UC_X86_REG_RCX), struct.pack("<4f", 0.25, 0.5, 0.75, 1.0))


FAKES = {"sub_1401B2630": logged("sub_1401B2630", "q"), "R_AnySunHasShadowMap": logged("R_AnySunHasShadowMap", "q", flag(0)),
         "RB_SunShadowMaps": logged("RB_SunShadowMaps", "qq"), "RB_SpotShadowMaps": logged("RB_SpotShadowMaps", "qq"),
         "R_ProcessWorkerCmdsWithTimeout": logged("wait", "xi"),
         "RB_PatchModelLighting": logged("RB_PatchModelLighting", "qi"),
         "R_SetRenderTargetSize": logged("R_SetRenderTargetSize", "qi"), "R_SetRenderTarget": logged("R_SetRenderTarget", "Pi"),
         "sub_1401B01D0": logged("sub_1401B01D0", "iqQb"), "sub_140208E80": clear_color,
         "RB_PIP_ClearViewportZ": logged("RB_PIP_ClearViewportZ", "fi"), "sub_1401D3D80": logged("sub_1401D3D80", "qqQ"),
         "sub_1401D3F40": logged("sub_1401D3F40", "qqQi"), "sub_1401D3FE0": logged("sub_1401D3FE0", "qqQ"),
         "sub_1401B9810": logged("sub_1401B9810", "q", flag(1)), "sub_1401B9800": logged("sub_1401B9800", "q", flag(2)),
         "sub_1401B8F90": logged("sub_1401B8F90", "q"), "sub_1401B9020": logged("sub_1401B9020", "q"),
         "RB_StandardDrawCommands_PreDrawOcclusionQueriesAndSun": logged("before the queries and sun", "q"),
         "RB_DrawOcclusionQueries": logged("RB_DrawOcclusionQueries", "i"), "RB_DrawSun": logged("RB_DrawSun", "i"),
         "sub_1401B0120": logged("sub_1401B0120", "Pq"), "R_DrawEmissive": logged("R_DrawEmissive", "qqQ"),
         "RB_DrawSunPostEffects": logged("RB_DrawSunPostEffects", "i"),
         "R_InitCmdBufSourceState": logged("R_InitCmdBufSourceState", "qqi"), "R_BeginView": logged("R_BeginView", "qqq"),
         "R_SetViewportStruct": logged("R_SetViewportStruct", "qq"), "R_Set3D": logged("R_Set3D", "q")}


def world(cache=(), shadow=1, sun=1, spots=1, float_z=0, pip=0, pip_client=0, prepass=1, samples=0, ssao=0, half=0,
          distortion=0, finish=1, developer=0, fence=3):
    def run(w):
        D.make_device(w)
        D.make_buffers(w, 1)
        objects = D.make_objects(w, 32)
        w.m.on_import("IDirect3DObject9#6", D._logger(w.m, "Issue", 1, None))
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(0x144435C08, struct.pack("<i", samples))
        w.write(0x14418F0F8, struct.pack("<Q", DATA))
        w.write(0x14419D0F0, struct.pack("<Q", D.BUFFERS))
        w.write(QUERIES, struct.pack("<32Q", *objects))
        w.write(0x144435BF8, struct.pack("<i", fence))
        w.write(0x144760E60, struct.pack("<Q", 0x4444))
        w.write(STATE + 0x110, struct.pack("<Q", D.DEVICE))
        w.write(STATE + 0x190, b"\x5E" * 0xA00)
        w.write(DVARS + 0x200, bytes([sun, ssao, half]))
        for i, (va, value) in enumerate(((0x14442EE50, prepass), (0x14442F0A0, developer))):
            w.write(DVARS + 0x40 * i, bytes(0x10) + struct.pack("<i", value) + bytes(0x20))
            w.write(va, struct.pack("<Q", DVARS + 0x40 * i))
        base = 3
        for index, level in cache:
            w.write(ENTRIES + 8 * (index - 1), struct.pack("<3xBi", level, base))
            base += ROOMS[level] + 1
        w.write(DATA + 0x1730, VERTS)
        w.write(DATA + 0x41730, struct.pack(f"<{len(cache)}H", *(i for i, _ in cache)))
        w.write(DATA + 0x41930, struct.pack("<IIII", len(cache), 0, 7, 8))
        w.write(DATA + 0x419C8, struct.pack("<Q", 0xF0F0))
        w.write(DATA + 0x41A30, struct.pack("<IIIi", 2, 3, 0, pip_client))
        w.write(DATA + 0x41A7C, struct.pack("<i", finish))
        w.write(DATA + 0x42200, struct.pack("<I", spots))
        w.write(VIEW + 0x1B0, struct.pack("<iBB", shadow, float_z, distortion))
        w.write(VIEW + 0x9D0, struct.pack("<i", 2))
        w.write(VIEW + 0x9DC, struct.pack("<Bxxxi", pip, 1))
        w.write(VIEW + 0xA10, struct.pack("<i", 9))
    return run


WORLDS = [world(cache) for cache in (((5, 0),), ((1, 7), (300, 2), (299, 3)))]
WORLDS += [world(shadow=s, sun=n, spots=p) for s in (0, 1, 2) for n in (0, 1) for p in (0, 2)]
WORLDS += [world(float_z=z, pip=p, pip_client=c, prepass=d, samples=m) for z in (0, 1) for p in (0, 1) for c in (0, 1)
           for d in (0, 1, 2) for m in (0, 4)]
WORLDS += [world(ssao=a, half=h, distortion=d) for a in (0, 1) for h in (0, 1) for d in (0, 1)]
WORLDS += [world(finish=f, developer=v, fence=n) for f in (0, 1) for v in (0, 1) for n in (0, 31)]

CASES = [{"name": "RB_StandardDrawCommands", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
          "observe": {"R_ProcessWorkerCmdsWithTimeout": "qi"},
          "inputs": [{"args": [VIEW], "setup": s} for s in WORLDS]}]
