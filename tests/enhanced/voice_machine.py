"""A player's voice chat, from the microphone to the packets sent and from the packets received to the speakers, in the exe's own
code (with the enhanced build's replacements and call hooks in place, or without).

Stood in for: DirectSound (one recording and 18 playing buffers whose cursors the test moves), the clock, the session (who is
registered, muted and the host, and that everyone hears everyone straight), and DemonWare's socket, where the packets are
taken. Voice_Init runs once, then CL_VoiceFrame each frame, and CL_VoicePacket for each message that comes.
"""
import gc
import math
import struct

import numpy as np
from persistent import Machine
from runtime_link import CALL_HOOK_SIZE
from unicorn import x86_const as X

from replay import ARGS, RAX, RIP, RSP, STACK, STACK_SIZE, STUBS

EXE = 0x140000000
VOICE_INIT, VOICE_FRAME, VOICE_PACKET, VOICE_SHUTDOWN = 0x14033E7B0, 0x1400D67A0, 0x1400D68D0, 0x14033EA50
IS_TALKING, VOICE_LEVEL, SYS_MILLISECONDS = 0x14033E9B0, 0x14033E5C0, 0x14033CFE0
TALK_KEY = 0x140E1A8E4
CLIENTS = 18
SESSION_SIZE = 0x2400
XMM = (X.UC_X86_REG_XMM0, X.UC_X86_REG_XMM1)
MATH = {"exp": math.exp, "log": math.log, "sqrt": math.sqrt, "cos": math.cos, "sin": math.sin, "acos": math.acos,
        "atan": math.atan, "floor": math.floor, "ceil": math.ceil, "fabs": abs, "pow": math.pow, "atan2": math.atan2}
DVARS = {"cl_voice": (0x140E1A958, 1), "sv_voiceQuality": (0x1487DF4D0, 3), "maxVoicePacketsPerSec": (0x148A804E8, 100),
         "maxVoicePacketsPerSecForServer": (0x148A804F0, 20)}
REGISTER_BOOL, REGISTER_FLOAT, REGISTER_INT = 0x140313FB0, 0x140314390, 0x1403144C0
LIMIT_CALLS = (0x14033829D, 0x1403382CC)  # where the two maxVoicePacketsPerSec are registered


class Buffer:
    """A DirectSound buffer: `at` is its cursor, in samples, with what of a sample the frequency leaves over."""
    def __init__(self, voice, desc):
        size, _, self.bytes, _, form = struct.unpack("<IIIIQ", voice.read(desc, 24))
        _, channels, self.rate, _, _, bits = struct.unpack("<HHIIHH", voice.read(form, 16))
        assert size == 40 and (channels, bits) == (1, 16)
        self.memory = voice.alloc(self.bytes)
        self.voice, self.at, self.frequency, self.playing = voice, 0.0, self.rate, False
        self.object = voice.alloc(8)
        self.count = self.bytes // 2


class Voice(Machine):
    def __init__(self, ctx, enhanced, client=1, players=2, host=0, no_microphone=False, failed_buffers=False):
        gc.collect()  # the machine before this one holds the whole exe
        super().__init__(ctx)
        self.enhanced, self.client, self.players, self.host = enhanced, client, players, host
        self.now, self.sent, self.muted, self.microphone = 0, [], set(), not no_microphone
        self.files, self.failed_buffers = b"", failed_buffers
        self.capture, self.play, self.blamed = None, [], 0
        if enhanced:
            self._install()
        self.session, self.large = self.alloc(SESSION_SIZE), self.alloc(0x20000)
        self.lobby = self.alloc(SESSION_SIZE)
        self.dvars = {}
        for name, fn in self._game().items():
            self._stub(name, fn)
        for name, (va, value) in DVARS.items():
            if enhanced and name.startswith("maxVoice"):
                value = self._registered_limit(name, value)
            self.u64(va, self.dvar(name, value))
        self.call(SYS_MILLISECONDS)  # its first call is the clock's zero
        self.now = 1000
        self.recorder = self._interface("capture", {2: lambda a: 0, 3: self._make_capture})
        self.player = self._interface("play", {2: lambda a: 0, 3: self._make_play, 6: lambda a: 0})
        self.result = self.call(VOICE_INIT) & 0xFFFFFFFF

    # -- the enhanced build, as the loader installs it
    def _install(self):
        exports = self.ctx.recon.exports
        table = exports["iw5_redirects"]
        for i in range(self.r64(table)):
            rva, target, head = struct.unpack("<QQ16s", self.read(table + 8 + 32 * i, 32))
            assert self.read(EXE + rva, 16) == head
            self.mu.mem_write(EXE + rva, b"\xff\x25\0\0\0\0" + struct.pack("<Q", target))
        table = exports["iw5_call_hooks"]
        for i in range(self.r64(table)):
            rva, target, call = struct.unpack("<QQ5s3x", self.read(table + 8 + CALL_HOOK_SIZE * i, CALL_HOOK_SIZE))
            assert self.read(EXE + rva, 5) == call
            self.mu.mem_write(EXE + rva, b"\xe8" + struct.pack("<i", target - (EXE + rva + 5)))

    def _registered_limit(self, name, value):
        """The value the hooked registration gives a dvar whose default is `value`."""
        site = LIMIT_CALLS[name.endswith("ForServer")]
        target = site + 5 + struct.unpack("<i", self.read(site + 1, 4))[0]
        return struct.unpack("<i", self.read(self.call(target, self.string(name.encode()), value, 0, 0x7FFFFFFF, 0, 0) + 0x10,
                                             4))[0]

    # -- stand-ins
    def _stub(self, va, fn):
        stub = STUBS + 16 * len(self.imports)
        self.imports[stub] = fn
        self.mu.mem_write(va, b"\x48\xb8" + struct.pack("<Q", stub) + b"\xff\xe0")  # mov rax, stub; jmp rax

    def _interface(self, name, methods):
        """A COM object: {slot: fn(arguments)}."""
        vtable = self.alloc(8 * 24)
        for slot in range(24):
            stub = STUBS + 16 * len(self.imports)

            def missing(a, slot=slot):
                raise AssertionError(f"DirectSound {name} method {slot} called")
            self.imports[stub] = methods.get(slot, missing)
            self.u64(vtable + 8 * slot, stub)
        obj = self.alloc(8)
        self.u64(obj, vtable)
        return obj

    def dvar(self, name, value):
        self.dvars[name] = d = self.alloc(0x40)
        self.write(d + 0x10, struct.pack("<f" if isinstance(value, float) else "<i", value))
        return d

    def _game(self):
        def register(a):
            return self.dvar(self.cstr(a[0]).decode(), a[1] & 0xFF)

        def register_float(a):
            bits = self.mu.reg_read(X.UC_X86_REG_XMM1) & 0xFFFFFFFF
            return self.dvar(self.cstr(a[0]).decode(), struct.unpack("<f", struct.pack("<I", bits))[0])

        def register_int(a):
            return self.dvar(self.cstr(a[0]).decode(), struct.unpack("<i", struct.pack("<I", a[1] & 0xFFFFFFFF))[0])

        def address(a):  # Session_GetPlayerAddr(out, session, client)
            self.write(a[0], struct.pack("<i4BHHiq", 4, 10, 0, 0, a[2] & 0xFF, 3074, 0, 0, 0))
            return a[0]

        def routes(a):  # CL_BuildRouteList(session, local client, our client, routes): straight to everyone
            for i in range(self.players):
                if i != self.client:
                    self.u32(a[3] + 4 * i, 1 << i)

        def send(a):  # BdSendPacket(length, data, address)
            if a[0] & 0xFFFFFFFF > 1262:
                return -1  # as DemonWare's does
            self.sent.append((self.now, self.read(a[2] + 7, 1)[0], self.read(a[1], a[0] & 0xFFFFFFFF)))
            return a[0]

        def rebuild(a):
            self.blamed += 1  # CL_RebuildConnectionToClient, after a send that failed
            return 0
        yes, no = (lambda a: 1), (lambda a: 0)
        return {REGISTER_BOOL: register, REGISTER_FLOAT: register_float, REGISTER_INT: register_int,
                0x140313430: lambda a: 25000,         # Dvar_GetInt("rate")
                0x1400D75C0: yes, 0x1400D74F0: lambda a: self.lobby, 0x1400D7500: lambda a: self.session,  # the lobby's
                0x1400DDDD0: no, 0x1400B57C0: no, 0x140337F00: lambda a: self.session, 0x1402B3E80: lambda a: self.host,
                0x140054890: no, 0x1403386A0: yes,    # signed in
                0x140338070: lambda a: self.client,   # Live_GetOurClientNum
                0x1402B3F80: lambda a: a[1] & 0xFFFFFFFF == self.host, 0x1402B3B50: no, 0x1402B4230: no,
                0x1400D4CF0: routes, 0x1400F4210: no,
                0x14025CF70: lambda a: a[1] & 0xFFFFFFFF < self.players, 0x14025D770: no,
                0x14025C9F0: address, 0x140258C80: no, 0x1400D57B0: rebuild,
                0x1400D55A0: lambda a: a[1] & 0xFFFFFFFF in self.muted,  # CL_IsPlayerMuted
                0x1400D6010: no,                      # CL_SendVoiceTestPackets
                0x14021F460: lambda a: self.client == self.host,
                0x14030C380: lambda a: a[0], 0x14030C560: lambda a: self.large, 0x14030C470: no,  # LargeLocal
                0x140258850: send}

    def _make(self, a, methods):
        buffer = Buffer(self, a[1])
        slots = {2: lambda a: 0, 4: lambda a: self._position(buffer, a)}
        slots.update(methods(buffer))
        obj = self._interface("buffer", slots)
        self.u64(a[2], obj)
        return buffer

    def _position(self, buffer, a):
        for p in a[1:3]:
            if p:
                self.u32(p, int(buffer.at) % buffer.count * 2)
        return 0

    def _lock(self, buffer, a):
        at, size = a[1] & 0xFFFFFFFF, a[2] & 0xFFFFFFFF
        if at >= buffer.bytes or not 0 < size <= buffer.bytes:
            return 0x80070057
        sp = self.mu.reg_read(RSP)
        first = min(size, buffer.bytes - at)
        self.u64(a[3], buffer.memory + at), self.u32(self.r64(sp + 0x28), first)
        self.u64(self.r64(sp + 0x30), buffer.memory if size > first else 0), self.u32(self.r64(sp + 0x38), size - first)
        return 0

    def _make_capture(self, a):
        def start(a):
            self.capture.playing = True
            return 0

        def stop(a):
            self.capture.playing = False
            return 0
        self.capture = self._make(a, lambda b: {8: lambda a: self._lock(b, a), 9: start, 10: stop, 11: lambda a: 0})
        return 0

    def _make_play(self, a):
        if self.failed_buffers:
            return 0x88780064

        def methods(b):
            def set_(**values):
                for k, v in values.items():
                    setattr(b, k, v)
                return 0
            return {11: lambda a: self._lock(b, a), 12: lambda a: set_(playing=True),
                    13: lambda a: set_(at=float((a[1] & 0xFFFFFFFF) // 2)),
                    17: lambda a: set_(frequency=a[1] & 0xFFFFFFFF), 18: lambda a: set_(playing=False), 19: lambda a: 0}
        self.play.append(self._make(a, methods))
        return 0

    def _model(self, name):
        if callable(name):
            a = [self.mu.reg_read(r) for r in ARGS]
            v = name(a)
            return None if v is None else int(v)
        if name in MATH or name and name.endswith("f") and name[:-1] in MATH:
            single = name not in MATH
            form, bits = ("<f", "<I") if single else ("<d", "<Q")
            args = [struct.unpack(form, struct.pack(bits, self.mu.reg_read(r) & ((1 << 8 * struct.calcsize(bits)) - 1)))[0]
                    for r in XMM]
            fn = MATH[name[:-1] if single else name]
            v = fn(*args[:2 if fn in (math.pow, math.atan2) else 1])
            self.mu.reg_write(XMM[0], struct.unpack(bits, struct.pack(form, v))[0])
            return None
        a = [self.mu.reg_read(r) for r in ARGS]
        if name == "timeGetTime":
            return self.now
        if name == "QueryPerformanceFrequency":
            self.u64(a[0], 10_000_000)
            return 1
        if name == "QueryPerformanceCounter":
            self.u64(a[0], self.now * 10_000)
            return 1
        if name == "GetDesktopWindow":
            return 1
        if name in ("#6", "#11"):  # DirectSoundCaptureCreate, DirectSoundCreate8
            if name == "#6" and not self.microphone:
                return 0x88780078  # DSERR_NODRIVER
            self.u64(a[1], self.recorder if name == "#6" else self.player)
            return 0
        if name in ("mixerGetNumDevs", "waveInGetNumDevs"):
            return 0
        if name == "fopen":
            assert self.cstr(a[0]) == b"voice.wav"
            return 1
        if name == "fwrite":
            self.files += self.read(a[0], a[1] * a[2])
            return a[2]
        if name == "fclose":
            return 0
        v = super()._model(name)
        assert not self.unmodelled, self.unmodelled
        return v

    # -- running
    def set(self, name, value):
        self.write(self.dvars[name] + 0x10, struct.pack("<f" if isinstance(value, float) else "<i", value))

    def talk(self, held):
        self.write(TALK_KEY, bytes([held]))

    def record(self, samples):
        """What the microphone hears, at its own rate."""
        c = self.capture
        if c is None or not c.playing:
            return
        data = np.asarray(samples, "<i2").tobytes()
        at = int(c.at) * 2
        first = data[:c.bytes - at]
        self.mu.mem_write(c.memory + at, first)
        if len(first) < len(data):
            self.mu.mem_write(c.memory, data[len(first):])
        c.at = float((int(c.at) + len(samples)) % c.count)

    def listen(self, ms, clients):
        """The next `ms` of the speakers at 48 kHz: {client: samples}."""
        out = {}
        for i in clients:
            b, n = self.play[i], int(ms * 48)
            if not b.playing:
                out[i] = np.zeros(n)
                continue
            data = np.frombuffer(self.read(b.memory, b.bytes), "<i2")
            step = b.frequency / 48000
            at = b.at + step * np.arange(n)
            whole = at.astype(np.int64)
            part = at - whole
            out[i] = data[whole % b.count] * (1 - part) + data[(whole + 1) % b.count] * part
            b.at = (b.at + step * n) % b.count
        return out

    def frame(self):
        self.call(VOICE_FRAME, 0)

    def receive(self, packet):
        """One packet from the network, as it was sent: the mark, the message, the checksum."""
        assert packet[:4] == b"\xff" * 4
        self.message(packet[4:-2])

    def message(self, data):
        text = data.split(b"\0")[0]
        assert text == b"v", text
        at = self.brk
        body = self.alloc(len(data), data)
        msg = self.alloc(0x38, struct.pack("<iiQQiiiiiii", 0, 0, body, 0, 0x20000, len(data), 0, len(text) + 1, 0, 0, 0) + b"\0" * 4)
        self.call(VOICE_PACKET, 0, msg)
        self.brk = at

    def talking(self, client):
        return bool(self.call(IS_TALKING, client) & 0xFF)

    def level(self):
        self.call(VOICE_LEVEL)
        return struct.unpack("<f", struct.pack("<I", self.mu.reg_read(XMM[0]) & 0xFFFFFFFF))[0]
