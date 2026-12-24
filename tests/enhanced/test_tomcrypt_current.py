"""P0046 (B0042, B0053): libtomcrypt 1.18.2 and libtommath 1.3.0 behind the game's hashes and the signature check of its fast files.

The enhanced functions are put into the exe the way the loader does it, by a jump at each one's entry, and the game's own functions
are run on both: the original exe and the patched one. The hashes are checked against Python's hashlib and Tiger's published values as
well; the signature check runs on the game's real zones, downloaded when missing (tests/assets/test_zones.py) to IW5_ZONES or
/tmp/zones.
"""
import hashlib
import os
import random
import struct
import sys

from unicorn import UC_HOOK_CODE
from unicorn import x86_const as X

import symbols
from persistent import ROOT, Machine
from replay import RETURN, STACK, STACK_SIZE

sys.path += [str(ROOT / "tests" / "assets"), str(ROOT / "tests" / "library"), str(ROOT / "tools" / "assets")]
import fastfile  # noqa: E402
from test_tomcrypt import fixed_key  # noqa: E402
from test_zones import fetch  # noqa: E402

BUILDS = ["iw5mp_ship"]
PATCH = "P0046"

FF = 0xFFFFFFFF
LTC_MP, LTM_DESC, TABLE, ENTRY = 0x14A70BE80, 0x1404DBD80, 0x14A709150, 0x80
DESCRIPTORS = {"sha256": 0x1404DBD00, "tiger": 0x1404E0860, "sha1": 0x1404E07D0, "md5": 0x1404E5A60}
SIZES = {"sha256": 32, "tiger": 24, "sha1": 20, "md5": 16}
STATE = 0x70                                       # what the game keeps for a hash_state
KEY, KEY_SIZE = 0x140477690, 0x10E                 # the fast files' public key
PROCESS_CHUNK, VALIDATE_SIGNATURE = 0x1400F47A0, 0x1400F49D0
AUTH_LOAD, NAME, GROUP = 0x141200D00, 0x141200D04, 0x141204D00
ZONES = ("code_pre_gfx_mp", "ui_mp")
ALPHABET = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-"
TIGER = {  # the test vectors published with it
    b"": "3293ac630c13f0245f92bbb1766e16167a4e58492dde73f3",
    b"abc": "2aab1484e8c158f2bfb8c5ff41b57a525129131c957b5f93",
    b"Tiger": "dd00230799f5009fec6debc838bb6a27df2b9d6f110c7937",
    ALPHABET: "f71c8583902afb879edfe610f82c0d4786a3a534504486b5",
    ALPHABET * 2: "c54034e5b43eb8005848a7e0ae6aac76e4ff590ae715fd25",
}


class Game(Machine):
    """The game with or without the enhanced functions."""
    def __init__(self, ctx, enhanced):
        super().__init__(ctx)
        self.enhanced, self.no_random = enhanced, False
        self.functions = {}
        for r in symbols.read_tsv(ROOT / "records" / "library.tsv"):
            if r["build"] == ctx.build and r["library"] in ("libtomcrypt", "libtommath"):
                self.functions[int(r["va"], 16)] = r["name"]
        self.old = set()  # the old library's functions that ran
        if enhanced:
            for name, to in ctx.recon.exports.items():
                if name.startswith("lib_libtomcrypt_") or symbols.scoped_name(name) == "init@bdECCKey":
                    self.mu.mem_write(symbols.resolve(ctx.build, name)[0], b"\xFF\x25\0\0\0\0" + struct.pack("<Q", to))
            for va in self.functions:
                if self.functions[va] != "ecc_import":  # a jump to ecc_import_ex, too short to replace, which is replaced
                    self.mu.hook_add(UC_HOOK_CODE, self._inside, begin=va + 1, end=va + 13)
        self.write(LTC_MP, self.read(LTM_DESC, 0x1A0))  # as the game does before its first use

    def _inside(self, mu, address, size, user):
        self.old.add(max(va for va in self.functions if va <= address))

    def _model(self, name):
        if name == "BCryptGenRandom" and self.no_random:
            return 0xC0000001
        return super()._model(name)

    def run(self, name, *args):
        """A library function where the game calls it, in the exe."""
        return self.call(symbols.resolve(self.ctx.build, f"lib_libtomcrypt_{name}")[0], *args) & FF

    def register(self, *names):
        return [self.run("register_hash", DESCRIPTORS[n]) for n in names]

    def through_table(self, name, *args):
        """One of a hash's functions the way MemoryHashInfo calls it: through the game's table."""
        kind, step = name.rsplit("_", 1)
        at = {"init": 0x58, "process": 0x60, "done": 0x68}[step]
        return self.call(self.r64(TABLE + ENTRY * self.run("find_hash", self.string(kind.encode())) + at), *args) & FF


def games(ctx):
    if not hasattr(ctx, "tomcrypt_games"):
        ctx.tomcrypt_games = Game(ctx, False), Game(ctx, True)
        for g in ctx.tomcrypt_games:
            assert g.run("find_hash", g.string(b"sha256")) == FF
            assert g.run("hash_memory", 0, g.string(b"x"), 1, g.alloc(64), g.alloc(8, b"\x40" + bytes(7))) == 11
            g.register("sha256", "tiger", "sha1", "md5")
    return ctx.tomcrypt_games


def digest(name, data):
    return hashlib.new(name, data).digest() if name != "tiger" else None


def check_hashes(ctx):
    """In pieces of all awkward sizes: the digest, and the state after each piece, in the game's 0x70 bytes."""
    rnd = random.Random(46)
    data = rnd.randbytes(9000)
    runs = [[n] for n in (0, 1, 55, 56, 57, 63, 64, 65, 119, 120, 127, 128, 129, 8192)]
    runs += [[a, b] for a in (1, 55, 63, 64) for b in (1, 7, 63, 64, 65, 130)] + [[1] * 130, [0, 3, 0, 61, 0, 64, 0]]
    runs += [[rnd.choice((rnd.randrange(70), rnd.randrange(700))) for _ in range(rnd.randrange(1, 9))] for _ in range(25)]
    for name, size in SIZES.items():
        for pieces in runs:
            seen = []
            for g in games(ctx):
                state, out, source = g.alloc(STATE + 64, bytes(STATE) + b"\x5A" * 64), g.alloc(96, b"\x5A" * 96), g.string(data)
                assert g.through_table(f"{name}_init", state) == 0
                at, states = 0, []
                for n in pieces:
                    assert g.through_table(f"{name}_process", state, source + at, n) == 0
                    at += n
                    states.append(g.read(state, STATE))
                assert g.through_table(f"{name}_done", state, out) == 0
                assert g.read(state + STATE, 64) == b"\x5A" * 64 and g.read(out + size, 96 - size) == b"\x5A" * (96 - size)
                seen.append((g.read(out, size), states))
            assert seen[0] == seen[1], (name, pieces)
            assert seen[1][0] == (digest(name, data[:sum(pieces)]) or seen[1][0]), (name, pieces)
    for g in games(ctx):
        for text, expected in TIGER.items():
            length = g.alloc(8, struct.pack("<Q", 24))
            out = g.alloc(32)
            assert g.run("hash_memory", g.run("find_hash", g.string(b"tiger")), g.string(text), len(text), out, length) == 0
            assert g.read(out, 24).hex() == expected, text


def check_sha256_called_directly(ctx):
    """DBX_AuthLoad_ProcessChunk's way: the three functions by address; and a state with a length no hash has is refused."""
    data = random.Random(1).randbytes(0x2000)
    for g in games(ctx):
        state, out = g.alloc(STATE), g.alloc(32)
        for n in (0x2000, 0x1EA4):
            g.run("sha256_init", state)
            g.run("sha256_process", state, g.string(data), n)
            g.run("sha256_done", state, out)
            assert g.read(out, 32) == hashlib.sha256(data[:n]).digest()
        g.run("sha256_init", state)
        g.write(state + 0x28, struct.pack("<I", 65))  # curlen
        assert g.run("sha256_process", state, g.string(data), 1) == 16 and g.run("sha256_done", state, out) == 16


def check_demonware_hashes(ctx):
    """bdHashTiger192 and bdHashMD5, their constructors included."""
    data = random.Random(2).randbytes(700)
    answers = []
    for g in games(ctx):
        seen = []
        for constructor, function, size, name in ((0x1403E83C0, 0x1403E8510, 24, "tiger"), (0x140447550, 0x140447640, 16, "md5")):
            this = g.alloc(16)
            g.call(constructor, this)
            for n, room in ((0, size), (1, size), (64, size), (700, size), (700, size - 1), (700, 0)):
                out, length = g.alloc(64), g.alloc(8, struct.pack("<Q", room))
                good = g.call(function, this, g.string(data), n, out, length) & 0xFF
                assert good == (room == size), (name, n, room)
                if good:
                    assert g.read(out, size) == (digest(name, data[:n]) or g.read(out, size)) and g.r32(length) == size
                seen.append((good, g.read(out, 64)))
        answers.append(seen)
    assert answers[0] == answers[1]


def check_online_memory_hash(ctx):
    """MemoryHashInfo with SHA-1: a state kept in the game's memory between frames."""
    data, seed = random.Random(3).randbytes(10000), 0x1122334455667788
    for size in (1, 100, 0x1000, 10000):
        for g in games(ctx):
            info, out = g.alloc(0xA0), g.alloc(16)
            assert g.call(0x140222500, info, g.string(data), size, seed) & FF == 1
            for _ in range(20):
                if g.call(0x140222180, info) & 0xFF:
                    break
            g.call(0x1402220B0, info, out)
            assert g.read(out, 8) == hashlib.sha1(struct.pack("<Q", seed) + data[:size]).digest()[:8], (g.enhanced, size)


class Interleaved:
    """Two threads registering a hash each: the second runs whole after the first's nth instruction."""
    def __init__(self, g):
        self.g, self.at = g, symbols.resolve(g.ctx.build, "lib_libtomcrypt_register_hash")[0]
        self.ran, self.stop = 0, None
        g.mu.hook_add(UC_HOOK_CODE, self._step)  # before anything runs: code already translated wouldn't call it

    def _step(self, mu, address, size, user):
        if self.ran == self.stop:
            mu.emu_stop()
        self.ran += 1

    def go(self, thread, function, argument, stop=None):
        mu, sp = self.g.mu, STACK + STACK_SIZE - 0x10008 - 0x40000 * thread
        mu.mem_write(sp, struct.pack("<Q", RETURN))
        mu.reg_write(X.UC_X86_REG_RSP, sp)
        mu.reg_write(X.UC_X86_REG_RCX, argument)
        self.ran, self.stop = 0, stop
        mu.emu_start(function, RETURN)
        self.stop = None
        return mu.reg_read(X.UC_X86_REG_RAX) & FF

    def pair(self, first, second, n):
        """The places both got, and where the second finds the first's hash meanwhile."""
        g, mu = self.g, self.g.mu
        g.write(TABLE, bytes(0x1000))
        find = symbols.resolve(g.ctx.build, "lib_libtomcrypt_find_hash")[0]
        names = [g.string(x.encode()) for x in (first, second)]
        ours = self.go(0, self.at, DESCRIPTORS[first], n)
        saved, pc = mu.context_save(), mu.reg_read(X.UC_X86_REG_RIP)
        found = self.go(1, find, names[0])
        whole = found == FF or all(g.r64(TABLE + ENTRY * found + at) for at in (0x58, 0x60, 0x68))
        theirs = self.go(1, self.at, DESCRIPTORS[second])
        if pc != RETURN:
            mu.context_restore(saved)
            mu.emu_start(pc, RETURN)
            ours = mu.reg_read(X.UC_X86_REG_RAX) & FF
        after = [self.go(0, find, name) for name in names]
        return whole and ours != theirs and after == [ours, theirs]


def check_registering_from_two_threads(ctx):
    """B0053: at every instruction of one register_hash, another thread's whole one. The original loses a hash; here none is ever
    lost or found half written, and the places are the same in any order."""
    broken = []
    for enhanced in (False, True):
        g = Game(ctx, enhanced)
        two = Interleaved(g)
        g.write(TABLE, bytes(0x1000))
        two.go(0, two.at, DESCRIPTORS["sha256"])
        n = two.ran
        broken.append([(i, a, b) for a, b in (("sha256", "tiger"), ("tiger", "sha256")) for i in range(n + 1) if not two.pair(a, b, i)])
        if enhanced:
            for order in (("md5", "sha1", "tiger", "sha256"), ("sha256", "sha1", "md5", "tiger"), ("sha1", "sha1", "sha256")):
                g.write(TABLE, bytes(0x1000))
                assert g.register(*order) == [{"sha256": 0, "tiger": 1, "sha1": 2, "md5": 3}[x] for x in order]
            unknown = g.alloc(0x80, struct.pack("<QB", g.string(b"sha512"), 0))
            assert g.run("register_hash", unknown) == FF
    assert len(broken[0]) > 10, "the original is expected to lose one"
    assert not broken[1], broken[1][:5]


def load(g, pieces, name):
    """What the game says to each piece of a zone, stopping at the first it refuses, as it does."""
    g.write(AUTH_LOAD, bytes(0x6068))
    g.write(NAME, name.encode().ljust(0x20, b"\0"))
    said, is_header = [], g.alloc(8)
    for piece in pieces:
        said.append((g.call(PROCESS_CHUNK, g.alloc(0x2000, piece), is_header) & 0xFF, g.read(is_header, 1)))
        if not said[-1][0]:
            break
    return said


def zone(name):
    raw = fetch(name, os.environ.get("IW5_ZONES", "/tmp/zones")).read_bytes()
    body = raw[fastfile.HEADER_SIZE:]
    return [body[i:i + fastfile.PIECE] for i in range(0, len(body), fastfile.PIECE)]


def check_real_zones(ctx):
    """DBX_AuthLoad_ProcessChunk on the game's zones: every piece accepted; each kind of change refused at the piece that has it."""
    rnd = random.Random(5)
    for name in ZONES:
        pieces = zone(name)
        assert len(pieces) >= 3 and all(len(p) == fastfile.PIECE for p in pieces)
        said = [load(g, pieces, name) for g in games(ctx)]
        assert said[0] == said[1] and all(ok for ok, _ in said[1]) and len(said[1]) == len(pieces)
        fields = [(0, 0), (0x0C, 0), (0x2C, 0), (0x12B, 0), (0x12C, 0), (0x14B, 0), (0x150, 0), (0x1FCF, 0),
                  (0, 1), (0x1FFF, 1), (0, 2), (0x1FFF, 2)] + [(rnd.randrange(0x1FD0), 0) for _ in range(6)]
        for at, piece in fields:
            if piece == 0 and 8 <= at < 0x0C:
                continue  # not checked by anyone
            bad = [bytearray(p) for p in pieces]
            bad[piece][at] ^= 1 << rnd.randrange(8)
            said = [load(g, bad, name) for g in games(ctx)]
            assert said[0] == said[1] and len(said[1]) == piece + 1 and not said[1][-1][0], (name, at, piece)
        assert [load(g, pieces, "another_zone") for g in games(ctx)][1][-1][0] == 0
        # a header somebody changed and hashed again: only the signature is left to refuse it
        forged = bytearray(pieces[0])
        forged[0x160] ^= 1
        forged[0x0C:0x2C] = hashlib.sha256(forged[0x12C:0x1FD0]).digest()
        said = [load(g, [bytes(forged)], name) for g in games(ctx)]
        assert said[0] == said[1] and not said[1][0][0]


def check_signature_and_key(ctx):
    """DBX_AuthLoad_ValidateSignature: single bits of the signature, the hash and the key changed."""
    rnd = random.Random(6)
    header = zone(ZONES[0])[0]
    signed, signature = header[0x0C:0x2C], header[0x2C:0x12C]
    ours = games(ctx)

    def verdicts(h, s):
        return [g.call(VALIDATE_SIGNATURE, g.alloc(32, h), g.alloc(256, s)) & 0xFF for g in ours]

    def flip(data, bit):
        out = bytearray(data)
        out[bit // 8] ^= 1 << bit % 8
        return bytes(out)
    assert verdicts(signed, signature) == [1, 1]
    for bit in [0, 7, 2040, 2047] + [rnd.randrange(2048) for _ in range(12)]:
        assert verdicts(signed, flip(signature, bit)) == [0, 0], bit
    for bit in [0, 255] + [rnd.randrange(256) for _ in range(6)]:
        assert verdicts(flip(signed, bit), signature) == [0, 0], bit
    for s in (bytes(256), b"\xFF" * 256, b"\0" * 255 + b"\1", signature[::-1], signature[1:] + b"\0"):
        assert verdicts(signed, s) == [0, 0]
    # a number that is the same modulo the key, but isn't below it
    modulus = int.from_bytes(ours[0].read(KEY + 9, 256), "big")
    again = int.from_bytes(signature, "big") + modulus
    if again < 1 << 2048:
        assert verdicts(signed, again.to_bytes(256, "big")) == [0, 0]
    key = ours[0].read(KEY, KEY_SIZE)
    assert key[:9] == bytes.fromhex("3082010a0282010100") and key == ours[1].read(KEY, KEY_SIZE)
    try:
        # the exponent's, the lengths' and the types' bytes, and some of the modulus. Seven bits leave the key's numbers alone, and
        # upstream reads past them, then as now: a set for a sequence, and what stands above the two integers' type
        same_key = {0} | {at * 8 + bit for at in (4, KEY_SIZE - 5) for bit in (5, 6, 7)}
        bits = [at * 8 + bit for at in (*range(10), *range(KEY_SIZE - 6, KEY_SIZE)) for bit in range(8)]
        for bit in bits + [rnd.randrange(9 * 8, (KEY_SIZE - 5) * 8) for _ in range(12)]:
            for g in ours:
                g.write(KEY, flip(key, bit))
            assert verdicts(signed, signature) == [int(bit in same_key)] * 2, (bit // 8, bit % 8)
    finally:
        for g in ours:
            g.write(KEY, key)
    assert verdicts(signed, signature) == [1, 1]


class Verifier:
    def __init__(self, ctx, key):
        self.games, self.keys = games(ctx), []
        for g in self.games:
            self.keys.append(g.alloc(0x50))
            assert g.run("rsa_import", g.string(key), len(key), self.keys[-1]) == 0

    def __call__(self, signature, signed, size=None, hash_size=None, padding=3, salt=8, name=b"sha256"):
        out = []
        for g, key in zip(self.games, self.keys):
            valid = g.alloc(8, b"\x01")
            index = g.run("find_hash", g.string(name))
            error = g.run("rsa_verify_hash_ex", g.string(signature), len(signature) if size is None else size, g.string(signed),
                          len(signed) if hash_size is None else hash_size, padding, index, salt, valid, key)
            out.append(error == 0 and g.r32(valid) == 1)
        return out


def check_padding_and_lengths(ctx):
    """Signatures made with a key of our own, right and wrong in every part of the padding, and wrong lengths and arguments."""
    from cryptography.hazmat.primitives import serialization
    private = fixed_key(random.Random(7))
    numbers = private.private_numbers()
    n, d = numbers.public_numbers.n, numbers.d
    public = private.public_key().public_bytes(serialization.Encoding.DER, serialization.PublicFormat.PKCS1)
    verify = Verifier(ctx, public)
    signed = hashlib.sha256(b"a header").digest()

    def mask(seed, size):
        return b"".join(hashlib.sha256(seed + struct.pack(">I", i)).digest() for i in range(size // 32 + 1))[:size]

    def pss(salt=b"8 bytes!", zeros=0, one=1, trailer=0xBC, top=0, h=None):
        """An encoded message of RFC 8017, 9.1.1, with the parts to get wrong."""
        h = h or hashlib.sha256(bytes(8) + signed + salt).digest()
        db = bytearray(128 - 33 - len(salt) - 1) + bytes([one]) + salt
        db[5] ^= zeros
        db = bytearray(a ^ b for a, b in zip(db, mask(h, len(db))))
        db[0] = db[0] & 0x7F | top
        return bytes(db) + h + bytes([trailer])

    def sign(message):
        return pow(int.from_bytes(message, "big") % n, d, n).to_bytes(128, "big")
    good = sign(pss())
    assert verify(good, signed) == [True, True]
    wrong = {"padding zeros": pss(zeros=1), "no one": pss(one=0), "one is two": pss(one=2), "trailer": pss(trailer=0xCC),
             "hash": pss(h=bytes(32)), "no salt": pss(salt=b""), "salt of 20": pss(salt=b"s" * 20), "salt of 7": pss(salt=b"7 bytes"),
             "the hash alone": b"\0\1" + b"\xFF" * 93 + b"\0" + signed}
    top = pss(top=0x80)
    if int.from_bytes(top, "big") < n:
        wrong["top bit"] = top
    for what, message in wrong.items():
        assert verify(sign(message), signed) == [False, False], what
    assert verify(sign(wrong["the hash alone"]), signed, padding=4) == [False, False]
    for what, args in {"short": dict(size=127), "long": dict(size=129), "empty": dict(size=0), "short hash": dict(hash_size=31),
                       "long hash": dict(hash_size=33), "salt 0": dict(salt=0), "salt 9": dict(salt=9), "salt huge": dict(salt=FF),
                       "padding 0": dict(padding=0), "padding 2": dict(padding=2), "padding 1": dict(padding=1), "padding 4": dict(padding=4),
                       "another hash": dict(name=b"sha1"), "no hash": dict(name=b"sha512")}.items():
        assert verify(good, signed, **args) == [False, False], what
    # a key cut short or with other lengths inside
    for size in (0, 1, 2, 5, 60, len(public) - 1):
        assert all(g.run("rsa_import", g.string(public), size, g.alloc(0x50)) != 0 for g in verify.games), size
    for g, key in zip(verify.games, verify.keys):
        g.run("rsa_free", key)


def check_nothing_old_runs(ctx):
    """In everything above, the patched exe never ran an instruction of the old library past an entry's jump."""
    g = games(ctx)[1]
    assert not g.old, [g.functions[va] for va in g.old]
    g.call(0x14042EA10, g.alloc(STATE))  # the exe's own sha1_init, which nothing calls now: it would have been noticed
    assert [g.functions[va] for va in g.old] == ["sha1_init"]
    g.old.clear()
    assert not g.unmodelled, g.unmodelled


def check_key_setup(ctx):
    """bdECCKey::init makes a key both sides can use, once, and says when it can't."""
    g = games(ctx)[1]
    init = symbols.resolve(ctx.build, "?init@bdECCKey@@QEAA_NXZ")[0]
    keys = [g.alloc(0x30 + 16, bytes(0x30) + b"\x5A" * 16) for _ in range(2)]
    for key in keys:
        assert g.call(init, key) & 0xFF == 1 and g.r32(key) == 1 and g.read(key + 0x30, 16) == b"\x5A" * 16
    secrets = []
    for own, other in (keys, keys[::-1]):
        sent, size, out = g.alloc(100), g.alloc(8, b"\x64" + bytes(7)), g.alloc(64)
        assert g.run("ecc_export", sent, size, 0, other + 8) == 0
        theirs = g.alloc(0x28)
        assert g.run("ecc_import", sent, 100, theirs) == 0
        g.write(size, b"\x1C" + bytes(7))
        assert g.run("ecc_shared_secret", own + 8, theirs, out, size) == 0
        secrets.append(g.read(out, 28))
    assert secrets[0] == secrets[1] != bytes(28)
    for game in games(ctx):  # a second time: refused, and the key stays
        key = game.alloc(0x30, struct.pack("<I", 1) + bytes(range(0x2C)))
        before = game.read(key, 0x30)
        assert game.call(init, key) & 0xFF == 0 and game.read(key, 0x30) == before
    g.no_random = True
    key = g.alloc(0x30)
    assert g.call(init, key) & 0xFF == 0 and g.r32(key) == 0
    g.no_random = False
    for error, text in ((0, b"CRYPT_OK"), (6, b"Buffer overflow"), (11, b"Invalid hash specified."), (500, b"Invalid error code.")):
        said = [game.cstr(game.call(symbols.resolve(ctx.build, "lib_libtomcrypt_error_to_string")[0], error)) for game in games(ctx)]
        assert said[1].startswith(text[:12]) and said[0][:8] == said[1][:8], said


CHECKS = [check_hashes, check_sha256_called_directly, check_demonware_hashes, check_online_memory_hash,
          check_registering_from_two_threads, check_real_zones, check_signature_and_key, check_padding_and_lengths, check_key_setup,
          check_nothing_old_runs]
