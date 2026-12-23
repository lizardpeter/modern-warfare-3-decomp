"""gfx_d3d/r_init.cpp: R_SyncGpu (Store 1401E0220) against the reconstruction.

Everything R_SyncGpu calls is a fake driven by a script in the OBJECTS region: the millisecond clock returns the
script's next value at each call (a second past its last value once it runs out), R_CheckLostDevice and Sys_IsRendererReady2 return the input's answers,
sub_1401E04D0 may advance g_gpuSwapFrame, and a work callback (R_FinishGpuSync's address, faked) answers from its own
list. Every call is observed in order, with the deadline the callback receives; the globals (g_maxFpsWaitTime,
g_waitRendererTime, scene.updateSound) are compared.
"""
import random
import struct

from harness import OBJECTS

rng = random.Random(3498)
G = {"g_frontEndSwapFrame": 0x144435C88, "g_gpuSwapFrame": 0x14442F404, "g_maxFpsWaitTime": 0x14442F400,
     "g_beginSmpFrameTime": 0x144435C8C, "g_beginSmpFrameTimeValid": 0x144435C94,
     "g_prevBeginSmpFrameTime": 0x144435C90, "g_renderCompleteTime": 0x144435C98, "g_sceneUpdateSound": 0x1447FF4D8,
     "msecPerRawTimerTick": 0x148A37E30}
CALLBACK = 0x1401DEFA0  # R_FinishGpuSync's entry, used as the work callback (it is faked)

SCRIPT = OBJECTS + 0x100       # u32 clock index, u32 callback index, u32 query advances left
CLOCK = SCRIPT + 0x10          # u32[16] millisecond clock values
ANSWERS = SCRIPT + 0x60        # u8 lost-device answer, u8 renderer-ready answer
CALLBACKS = SCRIPT + 0x70      # u8[16] callback results


def u32(mu, va):
    return struct.unpack("<I", bytes(mu.mem_read(va, 4)))[0]


def clock(mu):
    i = u32(mu, SCRIPT)
    mu.mem_write(SCRIPT, struct.pack("<I", i + 1))
    if i < 16:
        return u32(mu, CLOCK + 4 * i)
    return (u32(mu, CLOCK + 60) + 1000) & 0xFFFFFFFF  # past the script: far beyond every deadline


def callback(mu):
    i = u32(mu, SCRIPT + 4)
    mu.mem_write(SCRIPT + 4, struct.pack("<I", i + 1))
    return mu.mem_read(CALLBACKS + min(i, 15), 1)[0]


def advance_gpu(mu):
    """sub_1401E04D0: the GPU finishes one frame on each of the first `advances` calls."""
    left = u32(mu, SCRIPT + 8)
    if left:
        mu.mem_write(SCRIPT + 8, struct.pack("<I", left - 1))
        gpu = u32(mu, G["g_gpuSwapFrame"])
        mu.mem_write(G["g_gpuSwapFrame"], struct.pack("<I", gpu + 1))
    return 0


def case(callback_on, lost=1, ready=1, front=10, behind=1, advances=0, max_fps_wait=0, update_sound=0,
         smp_valid=0, begin=0, prev_begin=0, complete=0, clocks=None, callbacks=None, tick=0.0003):
    clocks = clocks or [1000 + 2 * i for i in range(16)]
    callbacks = callbacks or [1, 1, 0] + [0] * 13

    def setup(w):
        w.write(SCRIPT, struct.pack("<III", 0, 0, advances))
        w.write(CLOCK, struct.pack("<16I", *[c & 0xFFFFFFFF for c in clocks]))
        w.write(ANSWERS, bytes([lost, ready]))
        w.write(CALLBACKS, bytes(callbacks))
        w.write(G["g_frontEndSwapFrame"], struct.pack("<i", front))
        w.write(G["g_gpuSwapFrame"], struct.pack("<i", front - behind))
        w.write(G["g_maxFpsWaitTime"], struct.pack("<i", max_fps_wait))
        w.write(G["g_sceneUpdateSound"], struct.pack("<i", update_sound))
        w.write(G["g_beginSmpFrameTimeValid"], struct.pack("<i", smp_valid))
        w.write(G["g_beginSmpFrameTime"], struct.pack("<i", begin))
        w.write(G["g_prevBeginSmpFrameTime"], struct.pack("<i", prev_begin))
        w.write(G["g_renderCompleteTime"], struct.pack("<i", complete))
        w.write(G["msecPerRawTimerTick"], struct.pack("<d", tick))
    return {"args": [CALLBACK if callback_on else 0], "setup": setup}


def inputs():
    out = [case(False, lost=0),                                          # the device is lost: nothing else
           case(False), case(True),
           case(False, max_fps_wait=8), case(False, max_fps_wait=-3),
           case(False, update_sound=1, ready=0), case(False, update_sound=1, behind=3),
           case(False, update_sound=1, behind=0, max_fps_wait=5),
           case(False, behind=0), case(True, behind=0, max_fps_wait=6, callbacks=[1] * 16),
           case(True, behind=2, advances=1, callbacks=[1, 1, 1, 0] + [1] * 12)]
    for since in (11, 12, 13, 20):  # the pacing's 12 ms cap: clock 1000, 1002, ...; render completed at the wait
        for valid in (0, 1):
            out.append(case(False, behind=1, smp_valid=valid, begin=1000 - since if valid else 0,
                            prev_begin=0 if valid else 1000 - since, complete=1002))
    for _ in range(30):
        start = rng.randrange(0, 1 << 31)
        clocks = []
        t = start
        for _ in range(16):
            t += rng.choice([0, 0, 1, 2, 5])
            clocks.append(t)
        out.append(case(rng.random() < 0.4, ready=rng.randrange(2), front=rng.randrange(1, 1 << 30),
                        behind=rng.randrange(0, 4), advances=rng.randrange(0, 3),
                        max_fps_wait=rng.randrange(-5, 20), update_sound=rng.randrange(2),
                        smp_valid=rng.randrange(2), begin=start - rng.randrange(0, 30),
                        prev_begin=start - rng.randrange(0, 30), complete=start - rng.randrange(-5, 20),
                        clocks=clocks, callbacks=[rng.randrange(2) for _ in range(16)],
                        tick=rng.choice([0.0003, 1e-6, 0.00041])))
    return out


CASES = [
    {"name": "R_SyncGpu", "ret": "void", "builds": ["iw5mp_ship"],
     "fakes": {"R_CheckLostDevice": lambda mu: mu.mem_read(ANSWERS, 1)[0], "Sys_Milliseconds": clock,
               "sub_1401E04D0": advance_gpu, "Sys_IsRendererReady2": lambda mu: mu.mem_read(ANSWERS + 1, 1)[0],
               "CL_UpdateSound": lambda mu: 0, "R_ProcessWorkerCmdsWithTimeout": lambda mu: 0,
               "R_FinishGpuSync": callback},
     "observe": {"R_CheckLostDevice": "", "Sys_Milliseconds": "", "sub_1401E04D0": "", "Sys_IsRendererReady2": "",
                 "CL_UpdateSound": "", "R_ProcessWorkerCmdsWithTimeout": "qi", "R_FinishGpuSync": "q"},
     "imports": {"kernel32.dll!Sleep": (lambda m, mu: None, 0)},
     "inputs": inputs()},
]


# R_RenderBegin (1401DF8A0) and R_RenderCompleted (1401DF8D0): the pacing globals R_SyncGpu reads.
def pacing_world(now, valid):
    def run(w):
        w.write(CLOCK, struct.pack("<16I", *[now & 0xFFFFFFFF] * 16))
        w.write(G["g_beginSmpFrameTime"], struct.pack("<4i", 101, 102, valid, 104))
    return run


CASES += [{"name": name, "ret": "void", "builds": ["iw5mp_ship"], "fakes": {"Sys_Milliseconds": clock},
           "observe": {"Sys_Milliseconds": ""},
           "inputs": [{"args": [], "setup": pacing_world(now, valid)} for now in (0, 5000, -3) for valid in (0, 1)]}
          for name in ("R_RenderBegin", "R_RenderCompleted")]
