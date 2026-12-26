"""Store SSAO setup, full-size and downsampled passes, and full-screen filters.

Run the two SSAO paths through the real source-size constants and full-screen
filter helper. Snapshot the sampler bindings, shader constants and target
dimensions at each draw, including the short-lived downsampled depth binding.
"""
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

VIEW = D.OBJECTS + 0x3000
SOURCE = 0x144191C70
TARGETS = 0x144760E00
CASES = []


def case(name, inputs, fakes=None, ret="void"):
    CASES.append(dict(name=name, builds=["iw5mp_ship"], inputs=list(inputs), fakes=fakes or {}, ret=ret))


def world(args=(VIEW,), mode=0, low=0, half=0, blur=1.0, enable=1, pip=0, support=1, tess=0,
          bounds=(0, 0, 1, 1), version=1, target=2, size=(1280, 720), image=0):
    def setup(w):
        D.make_device(w)
        w.write(VIEW + 0x150, struct.pack("<4i", 100, 90, 1200, 675))
        w.write(VIEW + 0x9D0, struct.pack("<i8xB", target, pip))
        w.write(VIEW + 0x9FC, struct.pack("<BBBxifff", enable, low, half, mode, 1.25, 2.75, blur))
        w.write(0x14442F439, bytes([support]))
        w.write(0x14418F0CC, struct.pack("<i", tess))
        w.write(0x144191220, b"\xA5" * 0xA00)
        w.write(SOURCE + 0xE00, b"\x70" * (0x54 * 16))
        w.write(SOURCE + 0x11E0, struct.pack("<4f", *bounds))
        w.write(SOURCE + 0x1340, struct.pack("<30Q", *(0x909000 + 64 * i for i in range(30))))
        w.write(SOURCE + 0x163C, struct.pack("<H", version) * 84)
        w.write(SOURCE + 0x1810, struct.pack("<ii", 1536, 960))
        w.write(0x1441909F0, struct.pack("<Q", image))
        w.write(0x144431AC8, struct.pack("<Q", 0x700123))
        w.write(0x144431B88, struct.pack("<Q", 0x706000))
        w.write(0x144431C38, struct.pack("<9Q", *(0x717003 + i * 256 for i in range(9))))
        for i in range(16):
            width, height = size if i == 2 else (1440 - 17 * i, 900 - 13 * i)
            w.write(TARGETS + 32 * i, struct.pack("<Q16xII", 0x414000 + i * 0x100, width, height))
    return dict(args=list(args), setup=setup)


def snapshot(mu):
    def read(offset, length):
        return bytes(mu.mem_read(SOURCE + offset, length)).hex()
    D.log_line(mu, "bindings " + " ".join(read(0x1340 + i * 8, 8) for i in (10, 16, 28, 29)))
    D.log_line(mu, "constants " + " ".join(read(0xE00 + i * 16, 16) for i in (12, 28, 62)))
    D.log_line(mu, "versions " + " ".join(read(0x163C + i * 2, 2) for i in (12, 28, 62)))
    D.log_line(mu, "size " + read(0x1810, 8))


def end_tess(mu):
    snapshot(mu)
    D.STATE["machine"].program_write(0x14418F0CC, bytes(4))


def register(mu):
    name = D.STATE["machine"].read_cstr(mu.reg_read(X.UC_X86_REG_RCX))
    dvars = (b"r_ssao", b"r_ssaoStrength", b"r_ssaoPower", b"r_ssaoBlurRadius", b"r_ssaoDownsample", b"r_ssaoDebug")
    return D.OBJECTS + 0x80 * (dvars.index(name) + 1)


FAKES = {"RB_DrawStretchPic": D.logged("stretch", "qffffffffii", snapshot),
         "RB_EndTessSurface": D.logged("flush", "", end_tess), "R_Set2D": D.logged("2D", "q", snapshot),
         "R_SetRenderTarget": D.logged("target", "Pi", snapshot), "R_InitCmdBufSourceState": D.logged("init", "qqi"),
         "R_BeginView": D.logged("view", "qqq"), "R_SetViewportStruct": D.logged("viewport", "qq"),
         "RB_GaussianFilterImage": D.logged("blur", "fiiq", snapshot), "sub_1401B0120": D.logged("resolve", "Pq", snapshot)}
case("sub_1401B9690", [world([])],
     {"Dvar_RegisterBool": D.logged("bool", "sbis", register), "Dvar_RegisterEnum": D.logged("enum", "sqiis", register),
      "Dvar_RegisterFloat": D.logged("float", "sfffis", register)})
case("sub_1401B97D0", (world([], image=i) for i in (0, 0x303030)), {"Image_Release": D.logged("release", "q")})
case("sub_1401B9800", (world(half=i) for i in (0, 1)), ret="bool")
case("sub_1401B9810", (world(enable=e, pip=p, support=s) for e in (0, 1) for p in (0, 1) for s in (0, 1)), ret="bool")

# Both signs, the binary32 extremes, and half's subnormal, normal and overflow thresholds.
HALF_BITS = (0, 1, 0x7FFFFF, 0x800000, 0x7F7FFFFF, 0x7F800000, 0x7FC03000)
HALF_BITS += tuple(boundary + delta for boundary in (0x33000000, 0x33800000, 0x387FE000, 0x38800000,
                                                      0x3F801000, 0x3FFFEFFF, 0x477FE000, 0x477FF000)
                   for delta in (-1, 0, 1))
HALF_BITS += tuple((e << 23) | 0x2A1000 for e in range(101, 144))
case("sub_1401B8DB0", (dict(args=[("f", struct.unpack("<f", struct.pack("<I", sign | bits))[0])])
                       for bits in HALF_BITS for sign in (0, 0x80000000)), ret="ushort")
case("R_SetRenderSourceSize",
     (world([SOURCE, TARGETS + 64], size=size, version=v) for v in (1, 65535)
      for size in ((1920, 1080), (33, 1), (0, 0), (0x80000001, 0xFFFFFFFF))))
case("RB_DrawFullScreenColoredQuad",
     (world([0x411150, ("f", s), ("f", t), ("f", s1), ("f", t1), color], tess=n)
      for s, t, s1, t1 in ((0.0, 0.0, 1.0, 1.0), (0.23, -1.0, 1.5, 0.1))
      for n in (0, 18) for color in (0, 0xFFFFFFFF, 0xA7123081)), FAKES)
case("RB_FullScreenFilter",
     (world([0x411150], tess=n, bounds=b, version=v) for n in (0, 9) for v in (1, 65535)
      for b in ((0, 0, 1, 1), (-0.0, 0, 1, 1), (0, 1, 1, 1), (0, 0, 1, 2), (1, 0, 1, 1), (0, 0, float("nan"), 1))),
     FAKES)
case("sub_1401B9290", (world([VIEW, b"pass\0"], target=t, version=v) for t in (1, 2, 7) for v in (0, 65535)), FAKES)
case("sub_1401B91B0", (world(half=h, tess=n) for h in (0, 1) for n in (0, 4)), FAKES)
case("sub_1401B90F0", (world(mode=m, low=l, blur=b) for l in (0, 1) for m in (0, 2)
                       for b in (-1.0, 0.0, 1.5, float("nan"))), FAKES)
case("sub_1401B8E80", (world(mode=m, half=h, blur=b) for m in (-1, 0, 1, 2, 3, 4, 5) for h in (0, 1)
                       for b in (-1.0, 0.0, 1.0, float("nan"))), FAKES)
for name, half in (("sub_1401B8F90", 1), ("sub_1401B9020", 0)):
    case(name, (world(mode=m, low=l, half=half, blur=b, tess=n, bounds=(0, 0, 0.5, 0.5), version=65535)
                for m in (-1, 0, 1, 2, 3, 4, 5) for l in (0, 1) for b in (0.0, 1.5) for n in (0, 20)), FAKES)
