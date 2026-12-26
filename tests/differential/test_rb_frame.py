"""Store back-end waits, command lists and display passes.

Use the same device, Sleep and command handlers as the frame driver tests.
Observe the temporarily enlarged viewport inside post effects, the cut boxes
and the viewport passed to the display commands after restoring the view.
"""
import struct

from unicorn import x86_const as X

import fake_d3d9 as D
import test_rb_backend as B
import test_rb_draw3d as T

STRIDE = 0x14C0
COMMANDS = {"RB_EndTessSurface": B.end_tess, **{va: B.command(i) for i, va in B.HANDLERS.items()}}
CASES = []


def case(name, inputs, fakes=None, ret="void"):
    CASES.append(dict(name=name, builds=["iw5mp_ship"], ret=ret, inputs=list(inputs),
                      imports=B.FRAME_IMPORTS, fakes=fakes or {}))


def world(args=(), ready=(0, 0), targets=(2, 2), displays=3, size=(640, 360), pip_client=0, **kwargs):
    def run(w):
        B.frame_world(**kwargs)(w)
        w.write(B.DATA + 0x41A3C, struct.pack("<i", pip_client))
        w.write(B.DATA + 0x41A74, struct.pack("<ii", *ready))
        for i, target in enumerate(targets):
            view = B.VIEWS + i * STRIDE
            w.write(view + 0x150, struct.pack("<4i", 7, 8, 720 - i * 400, 480 - i * 240))
            w.write(view + 0x160, struct.pack("<4i", 11 + i, 12 + i, *size))
            w.write(view + 0x330, struct.pack("<Q", B.CMDS if displays & (1 << i) else 0))
            w.write(view + 0x9C0, struct.pack("<Q8xi", 0x35353535, target))
    return dict(args=list(args), setup=run)


case("RB_CheckSkipRemoteScreenUpdate", (world(nesting=n) for n in (0, 1, 2, 5)))
for function in ("RB_IsOpaqueReady", "RB_IsEmissiveReady"):
    case(function, (world(ready=(o, e), nesting=n) for o in (0, 1, -1) for e in (0, 1, 256)
                    for n in (0, 1, 4)), ret="int")
case("RB_ExecuteRenderCommandsLoop", (world([B.CMDS], cmds=cmds, tess=tess) for cmds in (B.EMPTY, B.ONE, B.SEVERAL)
                                      for tess in (0, 6)), COMMANDS)
case("RB_Draw3DInternal", (world([B.VIEWS + i * STRIDE]) for i in (0, 1)),
     {"RB_StandardDrawCommands": D.logged("draw", "q")})
case("RB_PIP_ClearViewportZ",
     (world([("f", depth), client], index=i, pip_client=p) for depth in (0.0, 0.25, 1.0)
      for client in (-1, 0, 1) for i in (0, 1) for p in (0, 1, -3)),
     {"sub_140208E80": T.clear_color, "R_SetRenderTarget": D.logged("target", "Pi"),
      "R_ClearScreen": D.logged("clear", "qbPfbq")})


def post_effects(mu):
    view = mu.reg_read(X.UC_X86_REG_RCX)
    D.log_line(mu, f"data {B.u64(mu, view + 0x9C0):#x}, display {bytes(mu.mem_read(view + 0x160, 16)).hex()}")


def cut_boxes(mu):
    post_effects(mu)
    view = mu.reg_read(X.UC_X86_REG_RCX)
    boxes = mu.reg_read(X.UC_X86_REG_RDX)
    count = mu.reg_read(X.UC_X86_REG_R8D)
    D.log_line(mu, f"boxes {list(struct.unpack('<' + 'Q' * count, mu.mem_read(boxes, 8 * count)))}")
    # Exercise restoration of the entire rectangle before RB_ExecDisplayCmds.
    D.STATE["machine"].program_write(view + 0x160, struct.pack("<4i", 1, 2, 3, 4))


DISPLAY = {**COMMANDS, "RB_DoResampleAndPostEffects": D.logged("post", "qb", post_effects),
           "RB_DoResampleAndPostEffectsWithCutBox": D.logged("post cut", "qxi", cut_boxes),
           "R_InitCmdBufSourceState": D.logged("init", "qqi"), "R_SetRenderTarget": D.logged("target", "Pi"),
           "R_BeginView": D.logged("view", "qqq"), "R_SetViewportStruct": D.logged("viewport", "qP"),
           "R_Set2D": D.logged("2D", "q")}
case("RB_ExecDisplayCmds", (world([B.VIEWS], displays=d, cmds=c, tess=t) for d in (0, 1)
                            for c in (B.EMPTY, B.ONE, B.SEVERAL) for t in (0, 6)), DISPLAY)
case("RB_StandardDrawCommandsCommon",
     (world(views=v, pips=p, targets=targets, displays=d, size=size, cmds=B.SEVERAL)
      for v, p in ((0, 0), (1, 0), (0, 1), (1, 1), (2, 0)) for targets in ((2, 2), (2, 1), (0, 2), (1, 1))
      for d in range(4) for size in ([(640, 360), (960, 360), (640, 540), (720, 480)] if v and p else [(960, 540)])),
     DISPLAY)
case("RB_Draw3DCommon", (world(views=v, pips=p, cmds=B.SEVERAL) for v in (0, 1) for p in (0, 1)), DISPLAY)
