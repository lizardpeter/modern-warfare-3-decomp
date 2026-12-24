"""P0043 (B0044 to B0046): voice chat is Opus at 48 kHz, with a decoder for each talker and less delay.

The whole path runs in the exe's own code (voice_machine.py), a machine for each player: the microphone's buffer, CL_VoiceFrame,
the message at DemonWare's socket, CL_VoicePacket at the other end, and the talkers' buffers with moving cursors. The original's
path (its own Speex at 8192 Hz) runs the same way beside it, so the faults and the delay the patch is about are measured, not
assumed. Real sound devices and a real network are not part of it.
"""
import functools
import math
import random
import struct

import numpy as np
from unicorn import UcError, x86_const as X
from voice_machine import STACK, STACK_SIZE, VOICE_INIT, VOICE_SHUTDOWN, Voice

BUILDS = ["iw5mp_ship"]
PATCH = "P0043"

RATE, FRAME = 48000, 16   # the test's sound; a game frame
START = 1000              # the clock at the first frame
MS = 960
HEADER = 8                # of a voice message, before the packets
SYS_SEND_PACKET = 0x14033CD30


# -- sound
@functools.lru_cache(None)
def speech(ms, seed=1, top=11000):
    """Speech-like sound: a gliding voice of harmonics up to `top` Hz, in syllables, with noise between."""
    rnd = np.random.default_rng(seed)
    t = np.arange(ms * 48) / RATE
    pitch = 120 + 40 * seed + 30 * np.sin(2 * np.pi * 2.3 * t + seed)
    phase = 2 * np.pi * np.cumsum(pitch) / RATE
    voice = sum(np.sin(k * phase + k * k) / k ** 0.9 for k in range(1, int(top / 220)))
    loud = np.clip(np.sin(2 * np.pi * 3.1 * t + seed) + 0.6, 0.05, 1)
    out = voice * loud + 0.02 * rnd.standard_normal(len(t))
    return (out / np.abs(out).max() * 14000).astype(np.int16)


def at_rate(sound, rate):
    """The sound as a microphone at `rate` hears it."""
    if rate == RATE:
        return sound
    spectrum = np.fft.rfft(sound)
    spectrum[np.fft.rfftfreq(len(sound), 1 / RATE) > rate * 0.47] = 0
    smooth = np.fft.irfft(spectrum, len(sound))
    n = len(sound) * rate // RATE
    return np.clip(np.interp(np.arange(n) * RATE / rate, np.arange(len(sound)), smooth), -32768, 32767).astype(np.int16)


def delay_and_match(sent, heard, top=5000):
    """(delay in ms of `heard` after `sent`, their correlation there) from 300 Hz, above the filter for rumble that shifts the
    lowest tones, to `top`; higher, a codec keeps how the sound is spread, not its waveform."""
    a, b = np.asarray(sent, float), np.asarray(heard, float)
    n = 1 << (len(a) + len(b)).bit_length()
    f = np.fft.rfftfreq(n, 1 / RATE)
    keep = (f > 300) & (f < top)
    fa, fb = np.fft.rfft(a, n) * keep, np.fft.rfft(b, n) * keep
    cross = np.fft.irfft(fb * np.conj(fa), n)[:RATE]
    a, b = np.fft.irfft(fa, n)[:len(a)], np.fft.irfft(fb, n)[:len(b)]
    lag = int(np.argmax(cross))
    a, b = a[:len(b) - lag], b[lag:lag + len(a)]
    return lag / 48, float(np.dot(a, b) / math.sqrt(np.dot(a, a) * np.dot(b, b) + 1e-9))


def spectral_match(sent, heard, lag_ms, top):
    """Correlation of the two sounds' spectra over time up to `top` Hz: how alike they sound, whatever the phase."""
    lag = int(lag_ms * 48)
    a, b = np.asarray(sent, float)[:len(heard) - lag], np.asarray(heard, float)[lag:lag + len(sent)]
    n = min(len(a), len(b)) // 960
    s = [np.log10(np.abs(np.fft.rfft(x[:n * 960].reshape(n, 960) * np.hanning(960)))[:, 4:top // 50] + 100).ravel()
         for x in (a, b)]
    return float(np.corrcoef(*s)[0, 1])


# -- one end, and the other
class Sent:
    """What a player's game sent while the microphone heard `sound`: .packets [(ms, bytes)] to one listener."""
    def __init__(self, ctx, enhanced, sound, frame=FRAME, client=1, players=2, hitch=None, talk=lambda ms: True, before=None,
                 **options):
        v = self.voice = Voice(ctx, enhanced, client=client, players=players, **options)
        if before:
            before(v)
        v.record_rate = None
        v.talk(talk(0))
        v.frame()  # starts the recording
        heard = at_rate(sound, v.capture.rate)
        v.sent.clear()
        ms, at, self.levels = 0, 0, []
        while ms < len(sound) // 48:
            ms += frame if hitch is None or not hitch[0] <= ms < hitch[0] + frame else hitch[1]
            v.now = START + ms
            upto = ms * v.capture.rate // 1000
            v.record(heard[at:upto])
            at = upto
            v.talk(talk(ms))
            v.frame()
            self.levels.append(v.level())
        listener = next(i for i in range(players) if i != client)
        self.sent = v.sent
        self.packets = [(when, data) for when, to, data in v.sent if to == listener]


def listen(ctx, enhanced, schedule, ms, talkers=(1,), frame=FRAME, players=None, step=None, **options):
    """The sound a player hears when `schedule` [(ms, bytes)] arrives: ({talker: samples}, the player's machine)."""
    v = Voice(ctx, enhanced, client=0, players=players or max(talkers) + 1, **options)
    v.talk(False)
    v.frame()
    out, queue = {t: [] for t in talkers}, sorted(schedule, key=lambda p: p[0])
    for now in range(START + frame, START + ms + 1, frame):
        for t, sound in v.listen(frame, talkers).items():
            out[t].append(sound)
        v.now = now
        while queue and queue[0][0] <= now:
            v.receive(queue.pop(0)[1])
        v.frame()
        if step:
            step(v, now)
    return {t: np.concatenate(s) for t, s in out.items()}, v


_cache = {}


def sending(ctx, enhanced, seed=1):
    if (enhanced, seed) not in _cache:
        _cache[enhanced, seed] = Sent(ctx, enhanced, speech(MS, seed), client=seed, players=3)
    return _cache[enhanced, seed]


def frames(packets):
    """The voice packets in messages [(ms, bytes)]: [(ms, packet)]."""
    out = []
    for when, data in packets:
        assert data[:4] == b"\xff" * 4 and data[4:6] == b"v\0" and checksum(data[:-2]) == data[-2:], data[:8]
        body, at = data[4:-2], HEADER
        for _ in range(body[7]):
            out.append((when, body[at + 1:at + 1 + body[at]]))
            at += 1 + body[at]
        assert at == len(body), "cut short"
    return out


def checksum(data):
    total = sum(a << 8 | b for a, b in zip(data[::2], data[1::2])) + (data[-1] if len(data) & 1 else 0)
    while total >> 16:
        total = (total & 0xFFFF) + (total >> 16)
    return struct.pack(">H", ~total & 0xFFFF)


def message(packets, talker=1, relay=0, count=None):
    body = b"v\0" + bytes([talker]) + struct.pack("<I", relay) + bytes([len(packets) if count is None else count])
    body = b"\xff" * 4 + body + b"".join(bytes([len(p) & 255]) + p for p in packets)
    return body + checksum(body)


# -- checks
def check_sent_at_once_at_64_kbit(ctx):
    run = sending(ctx, True)
    assert run.voice.capture.rate == RATE and all(b.rate == RATE for b in run.voice.play) and len(run.voice.play) == 18
    packets = frames(run.packets)
    assert len(packets) == MS // 20, len(packets)
    assert [p[0] for _, p in packets] == list(range(len(packets))), "sequence numbers"
    assert all(2 <= len(p) <= 254 for _, p in packets)
    rate = sum(len(p) - 1 for _, p in packets) * 8 / (MS / 1000)
    assert 50000 < rate < 72000, rate
    for i, (when, _) in enumerate(packets):  # sent in the game frame that recorded its last sample
        assert 0 <= when - START - 20 * (i + 1) < FRAME, (i, when)
    assert len(sending(ctx, False).packets) <= MS / 192  # the original waits 200 ms


def check_heard_clearly_and_sooner(ctx):
    sent = speech(MS)
    out, _ = listen(ctx, True, sending(ctx, True).packets, MS + 320)
    delay, match = delay_and_match(sent, out[1])
    assert match > 0.96, match
    assert delay < 95, delay
    assert spectral_match(sent, out[1], delay, 11000) > 0.9
    # the original, by the same measure
    first = sending(ctx, False)
    assert first.voice.capture.rate == 8192 == first.voice.play[0].rate
    old, _ = listen(ctx, False, first.packets, MS + 1200)
    old_delay, _ = delay_and_match(sent, old[1], 3000)
    assert spectral_match(sent, old[1], old_delay, 11000) < 0.8
    assert old_delay > delay + 250, (old_delay, delay)


def check_silence_after_the_last_word(ctx):
    """Longer than a talker's buffer, so the original's holds old sound where this one's ends."""
    packets = sending(ctx, True).packets
    again = packets + [(when + MS, message([bytes([p[0] + 48 & 255]) + p[1:]])) for when, p in frames(packets)[:-3]]
    end = max(when for when, _ in again) - START
    out, _ = listen(ctx, True, again, 2 * MS + 320)
    after = out[1][(end + 160) * 48:]
    assert len(after) > 4800 and not after.any(), np.abs(after).max()
    last = np.flatnonzero(out[1])[-1] / 48
    assert end + 40 < last, (last, end)
    # with a game frame of 60 ms, long enough to play past the end before the game looks
    out, _ = listen(ctx, True, again, 2 * MS + 360, frame=60)
    last = np.flatnonzero(out[1])[-1] / 48
    assert last < end + 200, (last, end)


def check_lost_packets_are_made_up_for(ctx):
    sent = speech(MS)
    packets = sending(ctx, True).packets
    kept = [p for i, p in enumerate(packets) if i % 9 != 5 and i not in (20, 21)]
    assert len(packets) - len(kept) >= 7
    out, _ = listen(ctx, True, kept, MS + 320)
    delay, match = delay_and_match(sent, out[1])
    assert delay < 115 and match > 0.85, (delay, match)
    whole, _ = listen(ctx, True, packets, MS + 320)
    assert abs(np.flatnonzero(out[1])[-1] - np.flatnonzero(whole[1])[-1]) < 48 * 25, "sound left out"
    # each packet twice, or after a later one: played once
    twice, _ = listen(ctx, True, [q for p in packets for q in (p, p)], MS + 320)
    assert np.array_equal(twice[1], whole[1])
    late, _ = listen(ctx, True, packets + [(when + 90, p) for when, p in packets[::5]], MS + 320)
    assert np.array_equal(late[1], whole[1])


def check_uneven_arrival(ctx):
    """Packets up to 30 ms late, in order or not: nothing runs dry once it plays."""
    rnd = random.Random(43)
    packets = [(when + rnd.uniform(0, 30), p) for when, p in sending(ctx, True).packets]
    waiting = []

    def step(v, now):
        if v.play[1].playing and now < START + MS:
            waiting.append(v.r32(v.r64(0x148A8D530 + 8) + 0x2C) / 96)
    out, _ = listen(ctx, True, packets, MS + 320, step=step)
    delay, match = delay_and_match(speech(MS), out[1])
    assert match > 0.85 and delay < 140, (delay, match)
    assert len(waiting) > 40 and min(waiting) > 20, min(waiting)


def check_players_talking_at_once(ctx):
    """B0044: the original's one decoder mixes them up."""
    for enhanced in (True, False):
        a, b = sending(ctx, enhanced, 1).packets, sending(ctx, enhanced, 2).packets
        room = MS + (320 if enhanced else 1200)
        alone, _ = listen(ctx, enhanced, a, room, players=3)
        together, _ = listen(ctx, enhanced, a + b, room, talkers=(1, 2))
        assert together[2].any()
        if enhanced:
            assert np.array_equal(together[1], alone[1])
            assert delay_and_match(speech(MS, 2), together[2])[1] > 0.9
        else:
            assert np.abs(alone[1]).max() > 3000
            _, match = delay_and_match(alone[1], together[1], 3000)
            assert match < 0.9, f"the original kept them apart ({match}): no test"


def check_every_talker_at_once(ctx):
    """17 others talking: every one is heard as alone."""
    packets = sending(ctx, True).packets[:16]
    alone, _ = listen(ctx, True, packets, 480, players=18)
    everyone = [(when, message([p for _, p in frames([(when, data)])], talker=t))
                for when, data in packets for t in range(1, 18)]
    out, _ = listen(ctx, True, everyone, 480, talkers=tuple(range(1, 18)))
    assert alone[1].any() and all(np.array_equal(out[t], alone[1]) for t in range(1, 18))


def check_messages_fit(ctx):
    """A 700 ms hitch at the highest quality hands over 35 frames at once: every message fits the datagram and
    CL_WriteVoicePacket's ten packets, and none of the frames is left out or cut."""
    run = Sent(ctx, True, speech(1920, 3), hitch=(320, 700), before=lambda v: v.set("sv_voiceQuality", 9))
    sizes = [len(p) - 6 for _, p in run.packets]
    assert max(sizes) <= 1200 and max(sizes) > 1000, max(sizes)
    counts = [p[4 + 7] for _, p in run.packets]
    packets = frames(run.packets)
    assert 3 < max(counts) <= 10 and len(packets) == 1920 // 20, (max(counts), len(packets))
    assert [p[0] for _, p in packets] == list(range(len(packets)))
    out, _ = listen(ctx, True, run.packets, 1920 + 480)
    # and what came in late doesn't leave the talker behind for good
    late = np.flatnonzero(out[1])[-1] / 48 - 1920
    assert 60 < late < 240, late
    for at in (1320, 1700):  # what comes after the hitch is heard whole, a little fast
        end = min(at + 200, 1920)
        assert max(spectral_match(speech(1920, 3)[at * 48:end * 48], out[1][at * 48:(end + 300) * 48], lag, 8000)
                   for lag in range(200, 260, 10)) > 0.7, at


def check_no_message_over_the_limit_is_dropped(ctx):
    """maxVoicePacketsPerSec counts each listener's messages: a client sends straight to 8 at most, the host to 2."""
    for client, listeners in ((1, 8), (0, 2)):
        players = listeners + (client < listeners + 1)
        run = Sent(ctx, True, speech(1600), client=client, players=players)
        per = [sum(to == i for _, to, _ in run.sent) for i in range(players) if i != client]
        assert len(per) == listeners and set(per) == {80}, (client, per)
        run = Sent(ctx, True, speech(1600), client=client, players=players, before=lambda v: (
            v.set("maxVoicePacketsPerSec", 100), v.set("maxVoicePacketsPerSecForServer", 20)))
        assert len(run.sent) < 80 * listeners * 0.8, "the original limits drop nothing: no test"


def check_talk_key_and_mute(ctx):
    """Nothing goes out without the key, with winvoice_mic_mute or without cl_voice; after a pause the words are clean and what
    was left of the last frame isn't heard before them."""
    sound = speech(MS)
    assert not Sent(ctx, True, sound[:320 * 48], talk=lambda ms: False).packets
    for name, value in (("winvoice_mic_mute", 1), ("cl_voice", 0)):
        assert not Sent(ctx, True, sound[:320 * 48], before=lambda v: v.set(name, value)).packets, name
    # held to 304 ms (15 frames and 4 ms), up for 400 ms, held again
    run = Sent(ctx, True, sound, talk=lambda ms: ms <= 304 or ms > 704)
    packets = frames(run.packets)
    assert [w <= START + 320 for w, _ in packets].count(True) == 15 and not any(START + 320 < w < START + 720 for w, _ in packets)
    assert packets[15][0] - (START + 704) >= 20, "the pause's first frame holds old sound"
    out, _ = listen(ctx, True, run.packets, MS + 320)
    delay, match = delay_and_match(sound[704 * 48:-60 * 48], out[1][704 * 48:])  # the last of it is played 1% slower
    assert match > 0.95 and delay < 95, (delay, match)


def check_hitch_at_the_listener(ctx):
    """The listener's game stands still for 400 ms while the talker goes on: what waited is behind by less than 240 ms after."""
    packets = sending(ctx, True).packets
    v = Voice(ctx, True, client=0)
    v.frame()
    out, queue = [], list(packets)
    for now in [t for t in range(START + FRAME, START + MS + 401, FRAME) if not 1300 < t < 1700]:
        out.append(v.listen(now - v.now, (1,))[1])
        v.now = now
        while queue and queue[0][0] <= now:
            v.receive(queue.pop(0)[1])
        v.frame()
    late = np.flatnonzero(np.concatenate(out))[-1] / 48 - MS
    assert 60 < late < 260, late


def check_muted_and_talking_players(ctx):
    """Another player I muted isn't heard; one who talks shows as talking, and no more 300 ms after the last packet."""
    packets = sending(ctx, True).packets
    seen = []
    listen(ctx, True, packets, MS + 480, step=lambda v, now: seen.append((now, v.talking(1), v.talking(2))), players=3)
    first, last = packets[0][0], packets[-1][0]
    for now, one, two in seen:
        assert one == (first <= now < last + 300), now
        assert not two
    v = Voice(ctx, True, client=0)
    v.muted.add(1)
    for _, p in packets[:12]:
        v.receive(p)
    v.frame()
    assert not v.play[1].playing and not v.talking(1)
    v.muted.clear()
    for _, p in packets[12:20]:
        v.receive(p)
    v.frame()
    assert v.play[1].playing and v.talking(1)


def check_microphone_level(ctx):
    """The options menu's meter reads the same as the original's (key up or down), and a gain clips instead of wrapping."""
    sound = speech(640)
    old = Sent(ctx, False, sound).levels
    for talk in (True, False):
        new = Sent(ctx, True, sound, talk=lambda ms: talk).levels
        assert max(old) > 0.05
        assert all(abs(a - b) < 0.01 + 0.05 * a for a, b in zip(old, new)), max(abs(a - b) for a, b in zip(old, new))
    tone = np.full(MS * 24, 30000, np.int16)
    loud = Sent(ctx, True, tone, before=lambda v: v.set("winvoice_mic_scaler", 1.5)).levels[-1]
    wrapped = Sent(ctx, False, tone, before=lambda v: v.set("winvoice_mic_scaler", 1.5)).levels[-1]
    assert loud > 0.99 and wrapped < 0.7, (loud, wrapped)


def check_damaged_packets_are_harmless(ctx):
    rnd = random.Random(90)
    packets = sending(ctx, True).packets
    good = [p for _, p in frames(packets)]
    bad = []
    for i in range(360):
        p = bytearray(good[rnd.randrange(len(good))])
        if i % 4 == 0:
            p = bytearray(rnd.randbytes(rnd.randrange(1, 255)))
        elif i % 4 == 1:
            p = p[:rnd.randrange(1, len(p))]
        elif i % 4 == 2:
            for _ in range(4):
                p[rnd.randrange(1, len(p))] = rnd.randrange(256)
        else:
            p[1] = rnd.randrange(256)  # another mode, length or number of frames
        bad.append((START + i * 3, message([bytes(p)], talker=2)))
    alone, _ = listen(ctx, True, packets, MS + 320, players=3)
    out, v = listen(ctx, True, packets + bad, MS + 320, talkers=(1, 2))
    assert np.array_equal(out[1], alone[1]), "another talker's bad packets are heard in this one's voice"
    v.now += 1000
    for p in (b"\xff" * 254, b"\0", b"\0\0", b"\0\xfb\x83" + b"\0" * 20):
        v.receive(message([p], talker=2))
        assert not v.talking(2), p


def relayed(ctx, enhanced, data):
    """What a player asked to pass `data` on to player 2 sends: [bytes]."""
    v = Voice(ctx, enhanced, client=0, players=3)
    v.receive(data)
    assert not v.blamed
    return [p for _, to, p in v.sent if to == 2]


def check_messages_cut_short_or_too_long(ctx):
    """B0046: a message another player made so that it is passed on longer than Sys_SendPacket's stack buffer takes over the
    original's return address. Here it is dropped whole; a good one is played and passed on as it came."""
    good = [p for _, p in frames(sending(ctx, True).packets)][:5]
    v = Voice(ctx, True, client=0, players=3)
    v.receive(message(good, relay=1 << 2 | 1))
    assert [(to, p) for _, to, p in v.sent] == [(2, message(good))] and v.talking(1)

    room = 1262 - 6 - HEADER
    long = [b"\xff" * 249] * 5  # 1250 bytes
    cut = message([b"\1" * 200] * 6 + [b"\1" * (room - 6 * 201 - 1)], relay=1 << 2)
    cut = cut[:-2 - (room - 6 * 201)] + bytes([254]) + cut[-2 - (room - 6 * 201) + 1:-2]
    cut += checksum(cut)
    assert len(cut) == 1262
    for data in (message(long, relay=1 << 2), message([b"A" * 254] * 7, relay=1 << 2), cut):
        assert not relayed(ctx, True, data), len(data)
    for data in (message([b"A" * 254] * 7, relay=1 << 2), cut):
        try:
            relayed(ctx, False, data)
        except (UcError, RuntimeError, AssertionError):
            continue
        raise AssertionError("the original came through: no test")
    for data in (message(good, count=0), message(good, count=6), message(good, count=41), message(good, count=255),
                 message(good)[:-3], message([b""]), message([b"\0" * 255]), message([]), message(good, talker=18),
                 message(good, talker=255), b"\xff" * 4 + b"v\0" + b"\0\0"):
        v = Voice(ctx, True, client=0, players=3)
        v.receive(data)
        assert not v.sent and not v.play[1].playing and not v.talking(1), data[:16]


def check_send_packet(ctx):
    """Sys_SendPacket is the original's for what fits: the bytes, the checksum, the socket and the result, for each address
    type. What doesn't fit is dropped."""
    rnd = random.Random(7)
    kinds = {}
    machines = [Voice(ctx, e) for e in (False, True)]
    for v in machines:
        v.log_sent = []
        v._stub(0x14026B980, lambda a, v=v: v.log_sent.append(("error", a[0] & 0xFFFFFFFF, v.cstr(a[1]), a[2] & 0xFFFFFFFF)))
        v.u64(0x148A8CB58, 11), v.u64(0x148A8CD50, 12)

        def model(name, v=v, base=v._model):
            if name in ("sendto", "#20"):
                a = [v.mu.reg_read(r) for r in (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)]
                sp = v.mu.reg_read(X.UC_X86_REG_RSP)
                v.log_sent.append((a[0], v.read(a[1], a[2] & 0xFFFFFFFF), a[3] & 0xFFFFFFFF, v.read(v.r64(sp + 0x28), 16),
                                   v.r32(sp + 0x30)))
                return v.answer
            return -1 & 0xFFFFFFFF if name == "#112" else 0x0B0B if name in ("htons", "#9") else base(name)
        v._model = model
    for i in range(240):
        kind, size = i % 7, rnd.choice((0, 1, 2, 3, 4, 171, 1212, 1259, 1260, rnd.randrange(1261)))
        data = rnd.randbytes(size)
        address = struct.pack("<i", kind) + rnd.randbytes(20)
        seen = []
        for v in machines:
            v.answer, v.now = rnd.choice((0,)) if i % 5 else 0xFFFFFFFF, 5000 + i
            v.log_sent.clear(), v.sent.clear()
            at = v.brk
            result = v.call(SYS_SEND_PACKET, size, v.alloc(size or 1, data), v.alloc(24, address))
            v.brk = at
            seen.append((result & 0xFF, list(v.log_sent), list(v.sent)))
        assert seen[0] == seen[1], (kind, size, seen)
        kinds[kind] = kinds.get(kind, 0) + bool(seen[0][1] or seen[0][2])
    assert all(kinds[k] for k in range(7)), kinds
    v = machines[1]
    for size in (1261, 1263, 2052, 60000, 0xFFFFFFFF):
        v.log_sent.clear(), v.sent.clear()
        assert v.call(SYS_SEND_PACKET, size, v.alloc(60000), v.alloc(24, struct.pack("<i", 4))) & 0xFF == 1
        assert not v.log_sent and not v.sent, size


def check_without_a_microphone(ctx):
    """B0045: the original switches voice chat off for a player with no recording device; here the others are heard. A sound
    device that makes no buffers is no crash (B0039)."""
    packets = sending(ctx, True).packets
    whole, _ = listen(ctx, True, packets, MS)
    out, v = listen(ctx, True, packets, MS, no_microphone=True)
    assert whole[1].any() and np.array_equal(out[1], whole[1]) and v.capture is None and v.level() == 0.0
    v.call(VOICE_SHUTDOWN)
    old = Voice(ctx, False, client=0, no_microphone=True)
    assert not old.play and old.result & 0xFF == 0
    v = Voice(ctx, True, client=0, failed_buffers=True)
    v.receive(packets[0][1])
    v.frame()
    assert not v.play and not v.talking(1)


def check_loopback_file_and_shutdown(ctx):
    """winvoice_loopback plays the own voice, winvoice_save_voice writes what is heard, and voice chat starts again after
    Voice_Shutdown."""
    run = Sent(ctx, True, speech(480), before=lambda v: (v.set("winvoice_loopback", 1), v.set("winvoice_save_voice", 1)))
    v = run.voice
    assert v.play[1].playing and v.talking(1)
    heard = np.frombuffer(v.files, "<i2")
    assert len(heard) == 24 * 960
    assert delay_and_match(speech(480), heard)[1] > 0.96
    v.call(VOICE_SHUTDOWN)
    v.play.clear()
    v.call(VOICE_INIT)
    assert len(v.play) == 18 and v.play[17].rate == RATE
    v.frame()
    v.record(speech(480)[:80 * 48])
    v.frame()
    assert frames([(0, v.sent[-1][2])])


def check_stack_use(ctx):
    """The codec keeps its work on the stack: far less than the main thread's 640 KB."""
    v = Voice(ctx, True, client=0)
    v.talk(True)
    v.frame()
    packets = [p for _, p in sending(ctx, True).packets]
    v.record(speech(100)[:100 * 48])
    fill = b"\x5A\xC3\x99\x17"
    size = 0x100000
    base = STACK + STACK_SIZE - 0x10008 - size
    v.mu.mem_write(base, fill * (size // 4))
    v.frame()
    for p in (packets[0], packets[1], packets[4]):  # with frames to make up for
        v.receive(p)
    left = v.read(base, size)
    used = size - next(i for i in range(0, size, 4) if left[i:i + 4] != fill)
    assert v.sent and 10000 < used < 160 * 1024, used


CHECKS = [check_sent_at_once_at_64_kbit, check_heard_clearly_and_sooner, check_silence_after_the_last_word,
          check_lost_packets_are_made_up_for, check_uneven_arrival, check_players_talking_at_once, check_every_talker_at_once,
          check_messages_fit, check_no_message_over_the_limit_is_dropped, check_talk_key_and_mute, check_hitch_at_the_listener,
          check_muted_and_talking_players, check_microphone_level, check_damaged_packets_are_harmless,
          check_messages_cut_short_or_too_long, check_send_packet, check_without_a_microphone,
          check_loopback_file_and_shutdown, check_stack_use]
