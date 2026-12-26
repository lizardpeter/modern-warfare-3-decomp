"""Client demo state against the Store multiplayer executable.

A playback spans over six MiB. Point the executable at a sparse fixture in its writable image so
the harness sees field writes, and set only the fields needed for each family of cases.
"""
from itertools import product
import struct

PLAYBACK = 0x1408294B8
BASE = 0x142000000
DEMO_STATE, IS_CLIP, MOVIE = 0x1411038F0, 0x141103900, 0x1411078B8
PLAYING_FLAG, CANCEL = 0x140E1A5B8, 0x140E1A5BC
PAUSE, FPS = 0x14080E2A8, 0x14080E2A0
KILLCAM, SCREENSHOT, DELTA = 0x140636EC8, 0x1405C040C, 0x140E22094
CASES = []


def case(name, inputs, ret="void", **kwargs):
    CASES.append(dict(name="CL_Demo_" + name, inputs=list(inputs), ret=ret, builds=["iw5mp_ship"], **kwargs))


def fixture(*args, present=True, bytes_=(), ints=(), pause=0, fps=30, scale=1.0):
    def setup(w):
        w.ptr(PLAYBACK, BASE if present else 0)
        w.ptr(PAUSE, w.alloc(bytes(16) + bytes([pause])))
        w.ptr(FPS, w.alloc(bytes(16) + struct.pack("<i", fps)))
        w.f32(BASE + 0x1C, scale)
        for address, value in bytes_:
            w.u8(address, value)
        for address, value in ints:
            w.u32(address, value)
    return {"args": list(args), "setup": setup}


case("GetExeModeType", [[]], "int")
case("SetDemoState", [[0, x] for x in [-1, 0, 1, 2, 3, 0x70000000]])
for name in ("IsIdle", "IsRecording", "IsPlaying"):
    case(name, [fixture(0, ints=[(DEMO_STATE, x)]) for x in [-1, 0, 1, 2, 3, 256, 257, 258]], "bool")
case("GetMaxFps", [fixture(fps=x) for x in (-1, 0, 12, 30, 60, 300)], "int")
case("SetPlayingFlag", [[x] for x in (0, 1, 2)])
case("GetPlayingFlag", [fixture(ints=[(PLAYING_FLAG, x)]) for x in (0, 1, 2)], "int")
case("CancelRendering", [[0], [1]])
case("IsRenderingCancelled", [fixture(bytes_=[(CANCEL, x)]) for x in (0, 1)], "bool")
case("IsCapturingScreenshot", [fixture(ints=[(SCREENSHOT, x)]) for x in (-1, 0, 1, 2, 0x100)], "int")

for name, ret in (("IsPlaybackMemoryAllocated", "bool"), ("GetPlaybackData", "uint64"),
                  ("GetPersistentDataBufferForDemo", "uint64"), ("DeallocatePlaybackMemory", "void")):
    case(name, [fixture(present=p) for p in (False, True)], ret)

for name, offset in (("IsCompleted", 8), ("IsShutdownInProgress", 9), ("GetJumpTimeFlag", 12),
                     ("CameraModeChanged", 0x5F10F0)):
    case(name, [fixture(present=p, bytes_=[(BASE + offset, b)])
                for p, b in product(range(2), repeat=2)], "bool")
for name, offset in (("SetCompleted", 8), ("SetJumpTimeFlag", 12), ("SetClipModified", 0x31E274)):
    case(name, [fixture(b, present=p, bytes_=[(BASE + offset, 1 - b)])
                for p, b in product(range(2), repeat=2)])
case("ClearCameraModeChanged", [fixture(present=p, bytes_=[(BASE + 0x5F10F0, 1)]) for p in range(2)])
case("CancelPreview", [fixture(present=p, bytes_=[(BASE + 0x5BF07C, 0)]) for p in range(2)])
case("GetTimeScale", [fixture(present=p, scale=s) for p, s in product(range(2), [0, -0.0, -1, 0.33, 2.0])], "float")

for name in ("IsFollowCamera", "IsFreeCamera", "IsThirdPersonCamera"):
    case(name, [fixture(0, present=p, ints=[(DEMO_STATE, state), (KILLCAM, kill), (BASE + 0x5F10EC, mode)])
                for p, state, kill, mode in product(range(2), (1, 2), (0, 256), (0, 1, 2, 3))], "bool")
case("IsRenderingMovie", [fixture(0, ints=[(DEMO_STATE, state)], bytes_=[(MOVIE, movie)])
                          for state, movie in product((0, 1, 2), range(2))], "int")
case("IsDemoHudHidden", [fixture(present=p, ints=[(DEMO_STATE, state), (BASE + 0x31E270, clip)],
                                  bytes_=[(MOVIE, movie), (BASE + 0x20, hide)])
                         for p, state, clip, movie, hide in product(range(2), (1, 2), (1, 3), range(2), range(2))], "bool")
case("ShouldReadMultipleNonDeltaSnapshots",
     [fixture(0, present=p, ints=[(DELTA, delta)], bytes_=[(BASE + 0x51E979, flag)])
      for p, flag, delta in product(range(2), range(2), [-1, 0, 1, -2**31])], "bool")
case("ActivateTransitionScreen", [fixture(t, present=p) for t, p in product([-1, 0, 1, 256], range(2))],
     fakes={"Sys_Milliseconds": lambda mu: 0xFEDCBA98}, observe={"Sys_Milliseconds": ""})
case("GetKeyFrameTime", [fixture(i, present=p, ints=[(BASE + 0x203050 + 48 * i, 174 * i + 99)])
                         for i, p in product([0, 1, 249], range(2))], "int")


def clock_cases(args=()):
    for p, clip, is_clip, paused, override, completed, clip_pause in product(
            range(2), (0, 1, 3), range(2), range(2), range(2), range(2), range(2)):
        yield fixture(*args, present=p, pause=paused,
                      bytes_=[(IS_CLIP, is_clip), (BASE + 8, completed), (BASE + 10, override),
                              (BASE + 0x51E9B8, clip_pause)],
                      ints=[(BASE + 0x31E270, clip), (BASE + 0x51E544, 0x7FFFFFFA)])


case("IsTimeStopped", clock_cases(), "bool")
case("UpdateClipTime", list(clock_cases([13])) + [fixture(-23, bytes_=[(IS_CLIP, 1)])])
case("IsPaused", [fixture(present=p, pause=pause, bytes_=[(BASE + 10, override)])
                  for p, pause, override in product(range(2), repeat=3)], "bool")
case("GetClipTime", [fixture(present=p, ints=[(BASE + 0x51E544, t)])
                      for p, t in product(range(2), [-20, 0, 56789])], "int")
for name in ("IsClipRecording", "IsClipPreviewRunning", "IsClipPlaying", "GetClipPausedState"):
    case(name, [fixture(present=p, ints=[(BASE + 0x31E270, clip)],
                        bytes_=[(IS_CLIP, is_clip), (BASE + 0x51E9B8, paused)])
                for p, clip, is_clip, paused in product(range(2), range(5), range(2), range(2))], "bool")

for name, ret in (("GetSegmentCount", "int"), ("IsClipModified", "bool")):
    case(name, [fixture(present=p, bytes_=[(BASE + 0x31E274, modified)], ints=[(BASE + 0x5BF070, count)])
                for p, modified, count in product(range(2), range(2), (-1, 0, 1, 10))], ret)
case("GetAdjustedTimeForConfigString",
     [fixture(index, time, present=p, bytes_=[(IS_CLIP, is_clip)],
              ints=[(BASE + 0x51E554, original), (BASE + 0x51E558, start)])
      for p, is_clip, index, time, (original, start) in product(
          range(2), range(2), (14, 15, 16), (-1, 0, 1, 33, 34, 35, 0x7FFFFFFF), [(50, 16), (7, 27)])], "int")


def tagged(count):
    return struct.pack("<31i", count, *range(100, 130))


case("TagPlayer", [[tagged(count), index] for count, index in product((0, 1, 29), (-1, 0, 100, 120))])
case("IsPlayerTagged", [[0, tagged(count), index]
                        for count, index in product((0, 1, 30), (-1, 100, 101, 115, 129, 130))], "bool")
case("WriteToClipRecordMemory",
     [fixture(bytes(range(size)), size, 7, ints=[(BASE + 0x51E27C, offset)])
      for size, offset in [(1, 0), (11, 19), (35, 0x200000 - 35)]])
case("WriteTransitionClipCommandBlockToBuffer",
     [[transition, b"\xA5" * 16, size] for transition, size in product((-1, 0, 0x12345678), (-1, 0, 7, 8, 16))], "int")
