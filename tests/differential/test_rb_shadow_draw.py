"""Shadow map submission and the Store's R_DrawCall, plus the query handles used by the sun.

Run the draw loops through their callbacks' boundary. Each fake callback logs the actual partition or
spot, draw list, viewport, render target dimensions and the command state, then changes that state so
the copy back to gfxCmdBufState is also compared. Stack locals are compared by value.
"""
import struct
import zlib

from unicorn import x86_const as X

import fake_d3d9 as D
import test_rb_query as Q

CASES = []
STATE = 0x144191090
FRAME = 0x144440C00
VIEW = D.OBJECTS + 0x8000
SOURCE = D.OBJECTS + 0xA000
USER = D.OBJECTS + 0xC000
CMD = USER + 0x100
RECT = USER + 0x200
SUN_CALLBACK, SPOT_CALLBACK = 0x1401D6120, 0x1401B8C70


def case(name, inputs, fakes=None, ret="void"):
    CASES.append(dict(name=name, builds=["iw5mp_ship"], inputs=list(inputs), fakes=fakes or {}, ret=ret))


def query(args, handles=()):
    def setup(w):
        Q.world(taken=range(16), views=len(handles))(w)
        for i, handle in enumerate(handles):
            w.write(Q.SUN + 0x1C * i, struct.pack("<H", handle))
        for i in range(16):
            w.write(Q.SLOTS + 0x38 * i + 20, struct.pack("<f", (i - 2) * 0.09375))
    return dict(args=args, setup=setup)


case("RB_FreeOcclusionQuery", (query([i]) for i in range(16)), Q.FAKES)
case("RB_GetOcclusionQueryVisibility", (query([i]) for i in range(16)), ret="float")
case("RB_SetOcclusionQueryPosition", (query([i, Q.POSITION]) for i in range(16)))
case("RB_FreeSunSpriteQueries", (query([], handles) for handles in ((), (0,), (8, 15), (5, 1, 3, 4))), Q.FAKES)


def submit(args, spots=(), size=512, target=9, device=D.DEVICE, rect=(33, 74, 640, 360)):
    def setup(w):
        D.make_device(w)
        w.write(0x1444326C0, struct.pack("<Q", device))
        w.write(0x144760E00, b"".join(struct.pack("<24xII", 512 + 2 * i, 1024 - 3 * i) for i in range(16)))
        w.write(STATE, bytes((i * 7 + 5) & 255 for i in range(0xBE0)))
        w.write(SOURCE, b"\x3D" * 0x1820)
        w.write(VIEW + 0x9C0, struct.pack("<Q", FRAME))
        w.write(VIEW + 0x9E4, struct.pack("<ii", size, target))
        w.write(FRAME + 0x42200, struct.pack("<I", len(spots)))
        for i, spot_target in enumerate(spots):
            spot = FRAME + 0x42210 + i * 0x1F0
            w.write(spot + 0x60, struct.pack("<4i", 17 - i, i * 240, 360 + i, 240))
            w.write(spot + 0x1D0, struct.pack("<i", spot_target))
        w.write(RECT, struct.pack("<4i", *rect))
        w.write(USER, struct.pack("<4Q", 3, 0x44420000, 0x55530000, 0x66640000))
        w.write(CMD, b"\xAB" * 8)
    return dict(args=args, setup=setup)


def init_source(mu):
    source = mu.reg_read(X.UC_X86_REG_RCX)
    D.STATE["machine"].program_write(source, b"\x23" * 0x1820)


def begin_view(mu):
    source = mu.reg_read(X.UC_X86_REG_RCX)
    D.log_line(mu, f"scene {mu.reg_read(X.UC_X86_REG_RDX):#x}, parms {mu.reg_read(X.UC_X86_REG_R8):#x}")
    D.log_line(mu, "mode " + bytes(mu.mem_read(source + 0x17C0, 4)).hex())
    D.log_line(mu, "viewport " + bytes(mu.mem_read(source + 0x17F8, 0x25)).hex())
    # Observe whether R_DrawCall copies the state before or after beginning the view.
    D.STATE["machine"].program_write(STATE + 0x140, b"VIEW")


def draw(sun):
    def fake(mu):
        data = mu.reg_read(X.UC_X86_REG_RCX)
        context = mu.reg_read(X.UC_X86_REG_RDX)
        source, state = struct.unpack("<QQ", mu.mem_read(context, 16))
        if sun:
            args = struct.unpack("<i4xQQii", mu.mem_read(data, 32))
        else:
            args = struct.unpack("<QQ", mu.mem_read(data, 16))
        D.log_line(mu, f"draw {args} viewport {bytes(mu.mem_read(source + 0x17F8, 16)).hex()}")
        D.log_line(mu, f"state {zlib.crc32(mu.mem_read(state, 0xBE0)):#x}, private {state != STATE}")
        D.STATE["machine"].program_write(state + 0x190, b"VERT")
        D.STATE["machine"].program_write(state + 0xBD8, struct.pack("<I", 5 if sun else 7))
    return fake


FAKES = {"R_InitCmdBufSourceState": D.logged("source", "xqi", init_source), "R_BeginView": begin_view,
         "R_DrawSunShadowMapCallback": draw(True), "R_DrawSpotShadowMapCallback": draw(False)}
RECTANGLES = ((0, 0, 0, 0), (1, 2, 800, 600), (-20, -17, 1024, 2048), (3, 4, -1, -2))
case("R_SetViewportValues", (submit([SOURCE, *rect]) for rect in RECTANGLES))
case("R_SetViewportStruct", (submit([SOURCE, RECT], rect=rect) for rect in RECTANGLES))
case("R_InitContext", (submit([data, CMD], device=device) for data in (0, FRAME) for device in (0, D.DEVICE)))
case("R_DrawCall", (submit([cb, USER, SOURCE, VIEW + 0x180, VIEW, cmd]) for cb in (SUN_CALLBACK, SPOT_CALLBACK)
                    for cmd in (0, CMD)), FAKES)
case("R_DrawSunShadowMap", (submit([VIEW, VIEW + 0xD48 + i * 0x110, i, CMD], size=s, target=t)
                            for i in (0, 1) for s in (0, 512, 1024) for t in (8, 9)), FAKES)
case("RB_SunShadowMaps", (submit([FRAME, VIEW], size=s, target=t) for s in (256, 1024) for t in (7, 9)), FAKES)
case("R_DrawSpotShadowMap", (submit([VIEW, VIEW + 0x1078 + i * 0x110, i, CMD], spots=(11, 10, 8, 11))
                             for i in range(4)), FAKES)
case("RB_SpotShadowMaps", (submit([FRAME, VIEW], spots=spots) for spots in
                           ((), (8,), (10,), (11,), (10, 11), (11, 10), (10, 8, 11), (11, 11, 11, 11),
                            (10, 11, 10, 11), (10, 10, 10, 10), (1, 2, 3, 4))), FAKES)
