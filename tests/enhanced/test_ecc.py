"""P0042: the key exchange between players on libtomcrypt 1.18.2 and libtommath 1.3.0.

Checked against another implementation of P-224 (the cryptography package) and against the exe's own code: the keys look the
same on the wire, both sides of every pairing reach the same secret, and keys that aren't a proper point of the curve, written the
one way the game writes them, are refused.
"""
from cryptography.hazmat.primitives.asymmetric import ec
from persistent import Machine

BUILDS = ["iw5mp_ship"]
PATCH = "P0042"

SIZE, SENT = 28, 100       # bytes of a coordinate; a key as the game sends it, zeros after it
OK = 0
P = 2 ** 224 - 2 ** 96 + 1
# libtomcrypt 1.17's ltc_mp in the exe, the descriptor the game sets it from, the generators' and hashes' descriptors
LTC_MP, LTM_DESC, YARROW = 0x14A70BE80, 0x1404DBD80, 0x1404E5AE0


def der(tag, body):
    return bytes([tag, len(body)]) + body


def number(v):
    return der(2, v.to_bytes(v.bit_length() // 8 + 1, "big", signed=True))


def packet(x, y, size=SIZE, flags=b"\x07\0", tail=b""):
    return (der(0x30, der(3, flags) + number(size) + number(x) + number(y)) + tail).ljust(SENT, b"\0")


class Side:
    """One player's game: the exe's functions or the enhanced ones."""
    def __init__(self, ctx, enhanced):
        m = self.m = Machine(ctx)
        self.enhanced, self.key, self.size, self.out = enhanced, m.alloc(0x28), m.alloc(16), m.alloc(256)
        self.prng, index = m.alloc(0x8000), 0
        if not enhanced:
            m.write(LTC_MP, m.read(LTM_DESC, 0x1A0))
            index = self.call("register_prng", YARROW)
            for name, *args in (("yarrow_start",), ("yarrow_add_entropy",), ("yarrow_ready",)):
                seed = (m.alloc(32, bytes(range(32))), 32) if name == "yarrow_add_entropy" else ()
                assert self.call(name, *seed, self.prng) == OK, name
        assert self.call("ecc_make_key", self.prng, index, SIZE, self.key) == OK

    def call(self, name, *args):
        return self.m.call(self.m.library(f"libtomcrypt_{name}", self.enhanced), *args) & 0xFFFFFFFF

    def export(self):
        self.m.u32(self.size, SENT)
        assert self.call("ecc_export", self.out, self.size, 0, self.key) == OK
        return self.m.read(self.out, self.m.r32(self.size)).ljust(SENT, b"\0")

    def secret(self, data):
        """The secret with the owner of a received key, or None if the key is refused."""
        m = self.m
        theirs, key = m.string(data), m.alloc(0x28)
        if self.call("ecc_import_ex", theirs, len(data), key, 0) != OK:  # all ecc_import does
            return None
        m.u32(self.size, SIZE)
        assert self.call("ecc_shared_secret", self.key, key, self.out, self.size) == OK
        out = m.read(self.out, m.r32(self.size))
        self.call("ecc_free", key)
        return out


def sides(ctx):
    if not hasattr(ctx, "ecc_sides"):
        ctx.ecc_sides = Side(ctx, False), Side(ctx, True)
    return ctx.ecc_sides


def check_both_versions_agree(ctx):
    old, new = sides(ctx)
    a, b = old.export(), new.export()
    assert a[:3] == b[:3] or abs(a[1] - b[1]) <= 2, (a, b)  # a coordinate may need a byte more
    assert old.secret(b) == new.secret(a) is not None
    another = Side(ctx, True)
    another.m.draws = 50
    assert another.call("ecc_make_key", 0, 0, SIZE, another.key) == OK
    assert another.export() != b and another.secret(b) == new.secret(another.export()) is not None


def check_against_another_implementation(ctx):
    for side in sides(ctx):
        for k in (1, 2, 12345, 1 << 200, (1 << 223) + 99):
            private = ec.derive_private_key(k, ec.SECP224R1())
            point = private.public_key().public_numbers()
            ours = side.export()
            body = ours[2 + 4 + 3:]  # past the sequence, the flags and the size: two integers
            x = int.from_bytes(body[2:2 + body[1]], "big")
            body = body[2 + body[1]:]
            y = int.from_bytes(body[2:2 + body[1]], "big")
            assert packet(x, y) == ours
            theirs = private.exchange(ec.ECDH(), ec.EllipticCurvePublicNumbers(x, y, ec.SECP224R1()).public_key())
            assert side.secret(packet(point.x, point.y)) == theirs, (side.enhanced, k)


def check_bad_keys_are_refused(ctx):
    _, new = sides(ctx)
    point = ec.derive_private_key(7, ec.SECP224R1()).public_key().public_numbers()
    x, y = point.x, point.y
    good = packet(x, y)
    assert new.secret(good) is not None and new.secret(good.rstrip(b"\0")) is not None
    bad = {"off the curve": packet(x, y ^ 1), "zero": packet(0, 0), "x out of range": packet(x + P, y),
           "negative": packet(x - P, y), "another size": packet(x, y, size=24), "a size there isn't": packet(x, y, size=99),
           "a private key": packet(x, y, flags=b"\x07\x80"), "no flags": packet(x, y, flags=b"\0"),
           "something after it": packet(x, y, tail=b"\x01"), "cut short": good[:40], "empty": b"\0" * SENT}
    for what, data in bad.items():
        assert new.secret(data) is None, what
    for i in range(0, 80, 3):  # one byte changed, anywhere in it
        data = bytearray(good)
        data[i] ^= 0x15
        assert new.secret(bytes(data)) is None, i


CHECKS = [check_both_versions_agree, check_against_another_implementation, check_bad_keys_are_refused]
