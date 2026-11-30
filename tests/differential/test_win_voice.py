"""win32/win_voice.cpp: Mixer_InitWaveInLineInfo (Store 14033DDB0), on a model set of Windows mixers.

The mixers live in the OBJECTS region (journaled and compared like the images' globals): per mixer, whether it has a
wave-in line, its id, volume and mute, and which calls fail. Every winmm call is also appended to a log there, so
both runs must make the same calls with the same arguments in the same order. The table the function fills
(s_waveInLineInfo, 148A8D620) is the exe's, compared directly; a model with more than eight lines shows the write
past it (B0007).
"""
import random
import struct

from unicorn import x86_const as X

from harness import OBJECTS

rng = random.Random(2011)

TABLE = 0x148A8D620
MODEL = OBJECTS + 0x8000            # u32 mixer count, u32 wave-in device count
MIXERS = MODEL + 0x100              # 0x20 bytes a mixer
LOG = OBJECTS + 0xA000              # u32 count, then (u32 call, u32 a, u32 b, u32 c) entries
# open_fail: a bitmask over this mixer's opens (bit i: the i-th mixerOpen fails; "opens" counts them);
# controls_fail and details_fail: bit 0 the volume control, bit 1 the mute control
FIELDS = ("has_line", "line", "volume", "mute", "caps_fail", "open_fail", "controls_fail", "details_fail", "opens")
VOLUME, MUTE = 0x50030001, 0x20010002
HANDLE = 0x4000
ARGS = (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)
CALLS = ("mixerGetNumDevs", "waveInGetNumDevs", "mixerGetDevCapsA", "mixerOpen", "mixerClose", "mixerGetLineInfoA",
         "mixerGetLineControlsA", "mixerGetControlDetailsA", "mixerSetControlDetails")


def u32(mu, va):
    return struct.unpack("<I", bytes(mu.mem_read(va, 4)))[0]


def u64(mu, va):
    return struct.unpack("<Q", bytes(mu.mem_read(va, 8)))[0]


def arg(mu, i):
    return mu.reg_read(ARGS[i])


def field(mixer, name):
    return MIXERS + 0x20 * mixer + 4 * FIELDS.index(name)


def log(m, mu, name, *values):
    n = u32(mu, LOG)
    entry = struct.pack("<4I", CALLS.index(name), *((list(values) + [0, 0, 0])[:3]))
    m.program_write(LOG + 4 + 16 * n, entry)
    m.program_write(LOG, struct.pack("<I", n + 1))


def result(mu, value):
    mu.reg_write(X.UC_X86_REG_RAX, value)


def mixerGetNumDevs(m, mu):
    log(m, mu, "mixerGetNumDevs")
    result(mu, u32(mu, MODEL))


def waveInGetNumDevs(m, mu):
    log(m, mu, "waveInGetNumDevs")
    result(mu, u32(mu, MODEL + 4))


def mixerGetDevCapsA(m, mu):
    mixer = arg(mu, 0) & 0xFFFFFFFF
    log(m, mu, "mixerGetDevCapsA", mixer, arg(mu, 2))
    result(mu, 1 if mixer >= u32(mu, MODEL) or u32(mu, field(mixer, "caps_fail")) else 0)


def mixerOpen(m, mu):
    mixer = arg(mu, 1) & 0xFFFFFFFF
    log(m, mu, "mixerOpen", mixer, arg(mu, 2), arg(mu, 3))
    if mixer >= u32(mu, MODEL):
        return result(mu, 2)  # MMSYSERR_BADDEVICEID
    opens = u32(mu, field(mixer, "opens"))
    m.program_write(field(mixer, "opens"), struct.pack("<I", opens + 1))
    if u32(mu, field(mixer, "open_fail")) >> min(opens, 31) & 1:
        return result(mu, 2)
    mu.mem_write(arg(mu, 0), struct.pack("<Q", HANDLE + mixer))
    result(mu, 0)


def mixerClose(m, mu):
    log(m, mu, "mixerClose", arg(mu, 0) - HANDLE)
    result(mu, 0)


def mixerGetLineInfoA(m, mu):
    mixer, line, flags = arg(mu, 0) - HANDLE, arg(mu, 1), arg(mu, 2) & 0xFFFFFFFF
    # MIXERLINEA (packed, 0xAC bytes): cbStruct +0, dwLineID +12, dwComponentType +28
    log(m, mu, "mixerGetLineInfoA", mixer, flags, u32(mu, line + (28 if flags == 3 else 12)))
    assert u32(mu, line) == 0xAC, "MIXERLINEA.cbStruct"
    if not u32(mu, field(mixer, "has_line")):
        return result(mu, 1025)  # MIXERR_INVALLINE
    if flags == 3:  # MIXER_GETLINEINFOF_COMPONENTTYPE: the wave-in destination
        if u32(mu, line + 28) != 7:
            return result(mu, 1025)
        mu.mem_write(line + 12, struct.pack("<I", u32(mu, field(mixer, "line"))))
        return result(mu, 0)
    result(mu, 0 if u32(mu, line + 12) == u32(mu, field(mixer, "line")) else 1025)


def mixerGetLineControlsA(m, mu):
    mixer, mxlc = arg(mu, 0) - HANDLE, arg(mu, 1)
    # MIXERLINECONTROLSA (packed, 0x1C bytes): dwLineID +4, dwControlType +8, cControls +12, cbmxctrl +16, pamxctrl +20
    control = u32(mu, mxlc + 8)
    log(m, mu, "mixerGetLineControlsA", mixer, u32(mu, mxlc + 4), control)
    assert (u32(mu, mxlc), u32(mu, mxlc + 12), u32(mu, mxlc + 16)) == (0x1C, 1, 0x94), "MIXERLINECONTROLSA"
    if control not in (VOLUME, MUTE) or u32(mu, field(mixer, "controls_fail")) & (1 if control == VOLUME else 2):
        return result(mu, 1026)  # MIXERR_INVALCONTROL
    mu.mem_write(u64(mu, mxlc + 20) + 4, struct.pack("<I", (mixer << 8) | (1 if control == VOLUME else 2)))
    result(mu, 0)


def control_field(cid):
    return field(cid >> 8, "volume" if cid & 0xFF == 1 else "mute")


def mixerGetControlDetailsA(m, mu):
    mixer, mxcd = arg(mu, 0) - HANDLE, arg(mu, 1)
    # MIXERCONTROLDETAILS (packed, 0x20 bytes): dwControlID +4, cChannels +8, cbDetails +20, paDetails +24
    cid = u32(mu, mxcd + 4)
    log(m, mu, "mixerGetControlDetailsA", mixer, cid, u32(mu, mxcd + 8) | u32(mu, mxcd + 20) << 8 | u32(mu, mxcd) << 16)
    if u32(mu, field(mixer, "details_fail")) & (1 if cid & 0xFF == 1 else 2):
        return result(mu, 1026)
    mu.mem_write(u64(mu, mxcd + 24), struct.pack("<I", u32(mu, control_field(cid))))
    result(mu, 0)


def mixerSetControlDetails(m, mu):
    mxcd = arg(mu, 1)
    cid = u32(mu, mxcd + 4)
    value = u32(mu, u64(mu, mxcd + 24))
    log(m, mu, "mixerSetControlDetails", arg(mu, 0) - HANDLE, cid, value)
    m.program_write(control_field(cid), struct.pack("<I", value))
    result(mu, 0)


IMPORTS = {f"winmm.dll!{f.__name__}": (f, n) for f, n in [
    (mixerGetNumDevs, 0), (waveInGetNumDevs, 0), (mixerGetDevCapsA, 3), (mixerOpen, 5), (mixerClose, 1),
    (mixerGetLineInfoA, 3), (mixerGetLineControlsA, 3), (mixerGetControlDetailsA, 3), (mixerSetControlDetails, 3)]}


def mixers(n, wavein=1, line_chance=0.8, fail_chance=0.1):
    out = []
    for _ in range(n):
        out.append({"has_line": int(rng.random() < line_chance), "line": rng.randrange(0x10000, 0x20000),
                    "volume": rng.choice([0, 0x1234, 0x8000, 0xFFFF]), "mute": rng.randrange(2),
                    "caps_fail": int(rng.random() < fail_chance),
                    "open_fail": sum(1 << i for i in range(3) if rng.random() < fail_chance),
                    "controls_fail": sum(1 << i for i in range(2) if rng.random() < fail_chance),
                    "details_fail": sum(1 << i for i in range(2) if rng.random() < fail_chance), "opens": 0})
    return n, wavein, out


def setup(model, stale=True):
    n, wavein, entries = model

    def run(w):
        w.write(MODEL, struct.pack("<II", n, wavein))
        for i, e in enumerate(entries):
            w.write(MIXERS + 0x20 * i, struct.pack("<9I", *(e[k] for k in FIELDS)))
        if stale:  # lines a previous start left: the function must clear them
            w.write(TABLE, struct.pack("<5I", 1, 7, 0x777, 0x1111, 1) * 3)
    return run


def inputs():
    out = [{"args": [], "setup": setup((0, 1, []))},             # no mixer
           {"args": [], "setup": setup(mixers(3, wavein=0))},    # no recording device
           {"args": [], "setup": setup(mixers(4, line_chance=1, fail_chance=0), stale=False)},
           {"args": [], "setup": setup(mixers(10, line_chance=1, fail_chance=0))}]  # B0007: ten lines
    for _ in range(40):
        out.append({"args": [], "setup": setup(mixers(rng.randrange(1, 9)))})
    for _ in range(20):  # mostly failures: each of the three opens, both controls, both reads
        out.append({"args": [], "setup": setup(mixers(rng.randrange(1, 6), fail_chance=0.4))})
    return out


CASES = [
    {"name": "Mixer_InitWaveInLineInfo", "ret": "void", "builds": ["iw5mp_ship"], "imports": IMPORTS,
     "inputs": inputs()},
]
