"""LibTomCrypt 1.17 and LibTomMath 0.41: the big integers, hashes, AES, generators, DER, RSA and elliptic curves."""

import hashlib
import random
import struct

import pefile
from cryptography.hazmat.primitives import hashes, serialization as ser
from cryptography.hazmat.primitives.asymmetric import padding, rsa

import build
from replay import M64, X, Replay

LIBRARIES = ("libtomcrypt", "libtommath")
# prng_descriptor, hash_descriptor, cipher_descriptor and ltc_mp (docs/external-libraries.md)
TABLES = {
    "iw5mp_ship": (0x14A708750, 0x14A709150, 0x14A70A150, 0x14A70BE80),
    "iw5sp_ship": (0x14668D7E0, 0x14668C7E0, 0x14668E940, 0x14668FFE0),
}
SIZES = (("prng_descriptor", 0xA00), ("hash_descriptor", 0x1000), ("cipher_descriptor", 0x1600), ("ltc_mp", 0x1A0))
# where the function pointer that finds a descriptor is in it
HASH, CIPHER, OTHER = 88, 32, 16
DESCRIPTORS = {
    "sha1_desc": ("sha1_init", HASH),
    "sha256_desc": ("sha256_init", HASH),
    "md5_desc": ("md5_init", HASH),
    "tiger_desc": ("tiger_init", HASH),
    "rijndael_desc": ("aes_setup", CIPHER),
    "rijndael_enc_desc": ("aes_setup", CIPHER),
    "yarrow_desc": ("yarrow_start", OTHER),
    "fortuna_desc": ("fortuna_start", OTHER),
    "ltm_desc": ("init", OTHER),
}
DESCRIPTOR_SIZES = {HASH: 0x80, CIPHER: 0xB0, OTHER: 0x50}


def descriptors(exe, address):
    """{name: where the exe has it}"""
    pe = pefile.PE(str(exe), fast_load=True)
    image = bytes(pe.get_memory_mapped_image())
    out = {}
    for name, (function, offset) in DESCRIPTORS.items():
        at = image.find(struct.pack("<Q", address[function][0])) if function in address else -1
        if at >= 0:
            out[name] = pe.OPTIONAL_HEADER.ImageBase + at - offset
    return out


def fixed_key(rnd):
    """A 1024-bit RSA key that is the same in every run."""

    def prime():
        while True:
            p = rnd.getrandbits(512) | 3 << 510 | 1
            if (p - 1) % 65537 and all(pow(a, p - 1, p) == 1 for a in (2, 3, 5, 7)):
                return p

    p, q = prime(), prime()
    d = pow(65537, -1, (p - 1) * (q - 1))
    return rsa.RSAPrivateNumbers(
        p, q, d, d % (p - 1), d % (q - 1), pow(q, -1, p), rsa.RSAPublicNumbers(65537, p * q)
    ).private_key()


def run(exe, build_id, functions, address):
    rnd = random.Random(7)
    library = build.build(*LIBRARIES)
    data = library[3]
    shared = [(data[n], size, va) for (n, size), va in zip(SIZES, TABLES[build_id])]
    m = Replay(exe, library, functions, shared, build.qsort_code())
    s = m
    F = {n: v[0] for n, v in address.items()}
    D = descriptors(exe, address)
    # the library's own descriptors are the exe's too: yarrow_start registers and looks up the library's
    for n, va in D.items():
        if n in data and n != 'ltm_desc':
            m.write(data[n], m.read(va, DESCRIPTOR_SIZES[DESCRIPTORS[n][1]]))
    m.write(TABLES[build_id][3], m.read(D['ltm_desc'], 0x1A0))
    # mp_int's four bytes between sign and dp, which copying one carries along
    pad = lambda *registers: lambda m: [m.mu.reg_read(r) + 12 + i for r in registers for i in range(4)]
    m.padding = {F['mp_exch']: pad(X.UC_X86_REG_RCX, X.UC_X86_REG_RDX), **{F[n]: pad(X.UC_X86_REG_R8) for n in ('s_mp_mul_digs', 's_mp_mul_high_digs') if n in F}}
    W, u32 = m.write, m.u32
    st = m.string

    def c(name, *args):
        """Call a function by name, if this exe has it."""
        return s.call(F[name], *args) & 0xFFFFFFFF if name in F else None

    g = lambda n: F['ltm_desc.c:' + n]
    H = {h: c('register_hash', D[h + '_desc']) for h in ('sha1', 'sha256', 'md5', 'tiger')}
    H['sha1b'] = c('register_hash', D['sha1_desc'])
    CI = c('register_cipher', D['rijndael_desc'])
    PR = {p: c('register_prng', D[p + '_desc']) for p in ('yarrow', 'fortuna') if p + '_desc' in D}
    c('find_hash', st(b'sha256'))
    c('find_hash', st(b'nope'))
    c('find_prng', st(b'yarrow'))
    c('find_prng', st(b'x'))
    c('hash_is_valid', 0)
    c('hash_is_valid', 9)
    c('cipher_is_valid', 0)
    c('cipher_is_valid', 40)
    c('prng_is_valid', 0)
    c('prng_is_valid', 32)
    c('error_to_string', 3)
    c('error_to_string', 500)
    msg = bytes(rnd.randrange(256) for _ in range(5000))
    mb = st(msg)
    out = s.alloc(8192)
    ln = s.alloc(16)
    u32 = lambda a, v: W(a, struct.pack('<I', v))
    for h, i in H.items():
        for n in (0, 1, 55, 56, 63, 64, 65, 119, 120, 1000):
            u32(ln, 64)
            r = c('hash_memory', i, mb, n, out, ln)
            if h in ('sha1', 'sha256', 'md5'):
                assert s.read(out, getattr(hashlib, h)().digest_size) == getattr(hashlib, h)(msg[:n]).digest()
    u32(ln, 3)
    c('hash_memory', 0, mb, 5, out, ln)
    for h in ('sha1', 'sha256', 'md5', 'tiger'):
        z = s.alloc(512)
        c(h + '_init', z)
        for a, b in ((0, 10), (10, 100), (110, 7), (117, 640), (757, 0)):
            c(h + '_process', z, mb + a, b)
        c(h + '_done', z, out)

    # big numbers
    def mp(v=None, neg=0):
        p = s.alloc(32)
        if v is None:
            c('mp_init', p)
        else:
            c('mp_init', p)
            b = v.to_bytes(max(1, (v.bit_length() + 7) // 8), 'big')
            c('mp_read_unsigned_bin', p, st(b), len(b))
            if neg and v:
                u32(p + 8, 1)
        return p

    def val(p):
        u, a, g = struct.unpack('<III', s.read(p, 12))
        d = s.r64(p + 16)
        v = sum(struct.unpack('<I', s.read(d + 4 * i, 4))[0] << (28 * i) for i in range(u))
        return -v if g else v

    rb = lambda n: rnd.getrandbits(n) | 1 << (n - 1)
    P = lambda n, neg=0: mp(rb(n) if n else 0, neg)
    sizes = [
        (0, 0),
        (1, 28),
        (28, 28),
        (29, 60),
        (100, 300),
        (300, 100),
        (900, 870),
        (3000, 200),
        (3000, 3000),
        (5000, 4900),
    ]
    for i, (a, b) in enumerate(sizes):
        for sa, sb in ((0, 0), (0, 1), (1, 1))[: 3 if a < 1000 else 1]:
            A, B, C = P(a, sa), P(b, sb), mp()
            for f, op in (
                ('mp_add', lambda x, y: x + y),
                ('mp_sub', lambda x, y: x - y),
                ('mp_mul', lambda x, y: x * y),
            ):
                c(f, A, B, C)
                assert val(C) == op(val(A), val(B)), (f, a, b)
            c('mp_sqr', A, C)
            assert val(C) == val(A) ** 2
            c('mp_cmp', A, B)
            c('mp_cmp_mag', A, B)
            c('mp_cmp_d', A, 5)
            c('mp_count_bits', A)
            c('mp_cnt_lsb', A)
            c('mp_unsigned_bin_size', A)
            for d in (0, 1, 3, 77, 1 << 20):
                c('mp_mul_d', A, d, C)
                c('mp_add_d', A, d, C)
                c('mp_sub_d', A, d, C)
            c('mp_div_2', A, C)
            c('mp_mul_2', A, C)
            c('mp_abs', A, C)
            c('mp_copy', A, C)
            C2 = s.alloc(32)
            c('mp_init_copy', C2, A)
            for k in (0, 1, 28, 45, 400):
                c('mp_mul_2d', A, k, C)
                c('mp_div_2d', A, k, C, mp())
                c('mp_mod_2d', A, k, C)
            if a >= 1000:
                continue
            dp = s.alloc(16)
            for d in (1, 2, 3, 10, 64, 12345):
                c('mp_div_d', A, d, C, dp)
                c('mp_mod_d', A, d, dp)
                c('mp_div_3', A, C, dp)
            c('mp_div_d', A, 0, C, dp)
            c('mp_div', A, B, C, mp())
            c('mp_mod', A, B, C)
            c('mp_gcd', A, B, C)
            c('mp_lcm', A, B, C)
            c('mp_to_unsigned_bin', A, out)
            for r in (2, 10, 16, 64):
                c('mp_toradix', A, out, r)
                c('mp_read_radix', C, out, r)
            c('mp_read_radix', C, out, 65)
            c('mp_toradix', A, out, 1)
            c('bn_reverse', out, 9)
            c('mp_exch', A, B)
            c('mp_zero', C)
            c('mp_set', C, 99)
            c('mp_set_int', C, 0xDEADBEEF)
            c('mp_rshd', A, 1)
            c('mp_lshd', A, 2)
            c('mp_clamp', A)
            c('mp_grow', A, 200)
            c('mp_init_size', s.alloc(32), 50)
            c('mp_clear', C)
    for k in (0, 27, 28, 100):
        c('mp_2expt', mp(), k)

    def mods():
        yield rb(256) | 1
        yield (1 << 224) - (1 << 96) + 1
        yield (1 << 255) - 19
        yield (1 << 521) - 1
        yield rb(300) | 1
        yield rb(200) & ~1
        yield (1 << 280) - 57
        yield rb(2000) | 1
        yield rb(61) | 1
        yield (1 << 521) - (1 << 400) - 1
        yield (1 << 560) - 12345

    for m in mods():
        n = m.bit_length()
        M = mp(m)
        A, B, E, C = mp(rnd.randrange(m)), mp(rnd.randrange(m)), mp(rb(min(n, 160))), mp()
        c('mp_mulmod', A, B, M, C)
        assert val(C) == val(A) * val(B) % m
        c('mp_sqrmod', A, M, C)
        c('mp_invmod', A, M, C)
        c('mp_invmod_slow', A, M, C)
        if m & 1:
            c('fast_mp_invmod', A, M, C)
        c('mp_exptmod', A, E, M, C)
        assert val(C) == pow(val(A), val(E), m)
        c('mp_exptmod', A, mp(65537), M, C)
        for f in ('mp_reduce_is_2k', 'mp_reduce_is_2k_l', 'mp_dr_is_modulus'):
            c(f, M)
        d = s.alloc(16)
        if m & 1:
            c('mp_montgomery_setup', M, d)
            rho = struct.unpack('<I', s.read(d, 4))[0]
            c('mp_montgomery_calc_normalization', C, M)
            number = mp(val(A) * val(B))
            c('mp_montgomery_reduce', number, M, rho)
            number = mp(val(A) * val(B))
            c('fast_mp_montgomery_reduce', number, M, rho)
        MU = mp()
        c('mp_reduce_setup', MU, M)
        number = mp(val(A) * val(B))
        c('mp_reduce', number, M, MU)
        assert val(number) == val(A) * val(B) % m
        if n < 900:
            c('s_mp_exptmod', A, E, M, C, 0)
            c('s_mp_exptmod', A, E, M, C, 1)
        if m >> 28 * ((n + 27) // 28) == 0 and m > (1 << n) - (1 << 28):
            c('mp_reduce_2k_setup', M, d)
            number = mp(val(A) * val(B))
            c('mp_reduce_2k', number, M, struct.unpack('<I', s.read(d, 4))[0])
        if m > (1 << n) - (1 << (n - n // 4)):
            L = mp()
            c('mp_reduce_2k_setup_l', M, L)
            number = mp(val(A) * val(B))
            c('mp_reduce_2k_l', number, M, L)
        if m == (1 << 280) - 57:
            c('mp_dr_setup', M, d)
            number = mp(val(A) * val(B))
            c('mp_dr_reduce', number, M, struct.unpack('<I', s.read(d, 4))[0])
    for p in (2, 3, 4, 97, 65537, (1 << 127) - 1, (1 << 128) + 1, 561, rb(100) | 1):
        r = s.alloc(16)
        c('mp_prime_is_prime', mp(p), 8, r)
        c('mp_prime_is_divisible', mp(p), r)
    for p in (97, (1 << 127) - 1, rb(90) | 1):
        c('mp_prime_miller_rabin', mp(p), mp(3), s.alloc(16))
    for f, k in (('s_mp_add', 0), ('s_mp_sub', 0)):
        c(f, P(500), P(300), mp())
    for f in ('s_mp_mul_digs', 'fast_s_mp_mul_digs', 's_mp_mul_high_digs', 'fast_s_mp_mul_high_digs'):
        c(f, P(500), P(300), mp(), 29)
        c(f, P(500), P(300), mp(), 7)
    for f in ('s_mp_sqr', 'fast_s_mp_sqr'):
        c(f, P(500), mp())
    for f in ('mp_karatsuba_mul', 'mp_toom_mul'):
        c(f, P(2000), P(2000), mp())
    for f in ('mp_karatsuba_sqr', 'mp_toom_sqr'):
        c(f, P(2000), mp())
    # descriptor wrappers
    pp = s.alloc(16)
    s.call(g('init'), pp)
    a = s.r64(pp)
    s.call(g('init_copy'), pp, a)
    A, B, C, M_ = P(400), P(200), mp(), mp(rb(256) | 1)
    for n in ('add', 'sub', 'mul'):
        s.call(g(n), A, B, C)
    for n in ('addi', 'subi', 'muli'):
        s.call(g(n), A, 1234, C)
    for n in ('neg', 'copy', 'sqr', 'div_2'):
        s.call(g(n), A, C)
    for n in ('gcd', 'lcm', 'invmod', 'sqrmod'):
        s.call(g(n), A, M_, *((M_, C) if n == 'sqrmod' else (C,)))
    s.call(g('divide'), A, B, C, mp())
    s.call(g('modi'), A, 77, s.alloc(16))
    s.call(g('mulmod'), A, B, M_, C)
    s.call(g('exptmod'), A, B, M_, C)
    for n in ('get_int', 'count_bits', 'count_lsb_bits', 'unsigned_size'):
        s.call(g(n), A)
    s.call(g('get_digit'), A, 1)
    s.call(g('get_digit'), A, 9999)
    s.call(g('compare'), A, B)
    s.call(g('compare'), B, A)
    s.call(g('compare'), A, A)
    s.call(g('compare_d'), A, 3)
    s.call(g('set_int'), C, 7)
    s.call(g('twoexpt'), C, 99)
    s.call(g('write_radix'), A, out, 16)
    s.call(g('read_radix'), C, out, 16)
    s.call(g('unsigned_write'), A, out)
    s.call(g('unsigned_read'), C, out, 40)
    s.call(g('isprime'), M_, s.alloc(16))
    s.call(g('montgomery_setup'), M_, pp)
    q = s.r64(pp)
    s.call(g('montgomery_normalization'), C, M_)
    s.call(g('montgomery_reduce'), mp(val(M_) * 5 + 3), M_, q)
    s.call(g('montgomery_deinit'), q)
    s.call(g('deinit'), a)
    c('mpi_to_ltc_error', 0)
    c('mpi_to_ltc_error', M64 - 1)
    c('mpi_to_ltc_error', M64 - 2)
    c('mpi_to_ltc_error', 44)
    # aes, ctr
    for k in (16, 24, 32, 15):
        sk = s.alloc(4096)
        c('aes_setup', mb, k, 0, sk)
        if k != 15:
            c('aes_ecb_encrypt', mb, out, sk)
            c('aes_ecb_decrypt', out, out + 64, sk)
            assert s.read(out + 64, 16) == msg[:16]
    c('aes_setup', mb, 16, 9, sk)
    u32(ln, 30)
    c('aes_keysize', ln)
    u32(ln, 5)
    c('aes_keysize', ln)
    ct = s.alloc(8192)
    for mode in (0, 0x1000):
        c('ctr_start', CI, mb, mb + 64, 32, 0, mode, ct)
        c('ctr_encrypt', mb, out, 5, ct)
        c('ctr_encrypt', mb + 5, out, 100, ct)
        c('ctr_done', ct)
    # prngs
    for p in PR:
        z = s.alloc(32768)
        c(p + '_start', z)
        c(p + '_add_entropy', mb, 30, z)
        c(p + '_add_entropy', mb + 30, 32, z)
        if p == 'fortuna':
            for i in range(8):
                c(p + '_add_entropy', mb + 40 * i, 32, z)
        c(p + '_ready', z)
        c(p + '_read', out, 100, z)
        c(p + '_read', out, 16, z)
        u32(ln, 4096)
        c(p + '_export', out, ln, z)
        n = struct.unpack('<I', s.read(ln, 4))[0]
        z2 = s.alloc(32768)
        c(p + '_import', out, n, z2)
        if p == 'yarrow':
            c('yarrow_start', z)
            c('yarrow_add_entropy', mb, 30, z)
            c('yarrow_ready', z)
            Y = z
        else:
            c(p + '_done', z)
    # ecc
    WP = PR['yarrow']
    K = []
    for ks in (28, 24):
        k = s.alloc(256)
        r = c('ecc_make_key', Y, WP, ks, k)
        if r == 0:
            K.append(k)
    c('ecc_make_key', Y, WP, 99, s.alloc(256))
    assert K
    k2 = s.alloc(256)
    c('ecc_make_key', Y, WP, 28, k2)
    for t in (0, 1):
        u32(ln, 512)
        c('ecc_export', out, ln, t, K[0])
        n = struct.unpack('<I', s.read(ln, 4))[0]
        im = s.alloc(256)
        buf = st(s.read(out, n))
        c('ecc_import', buf, n, im)
    im2 = s.alloc(256)
    bad = bytearray(s.read(buf, n))
    bad[-3] ^= 5
    c('ecc_import', st(bytes(bad)), n, im2)
    u32(ln, 64)
    c('ecc_shared_secret', K[0], k2, out, ln)
    s1 = s.read(out, 28)
    u32(ln, 64)
    c('ecc_shared_secret', k2, K[0], out, ln)
    assert s1 == s.read(out, 28)
    u32(ln, 3)
    c('ecc_shared_secret', K[0], k2, out, ln)
    c('ltc_ecc_is_valid_idx', 0)
    c('ltc_ecc_is_valid_idx', -1)
    c('ltc_ecc_is_valid_idx', 50)
    c('ecc_free', k2)

    # DER, RSA
    L = lambda v=4096: (u32(ln, v), ln)[1]
    got = lambda: s.read(out, struct.unpack('<I', s.read(ln, 4))[0])
    enc = []
    I = s.alloc(16)
    for v in (0, 1, 127, 128, 255, 256, 1 << 63, rnd.getrandbits(300), (1 << 24) - 1):
        for sg in (0, 1):
            m = mp(v, sg)
            c('der_length_integer', m, L())
            r = c('der_encode_integer', m, out, L())
            if r == 0:
                b = got()
                enc.append(b)
                p = st(b)
                c('der_decode_integer', p, len(b), mp())
                c('der_decode_integer', p, len(b) - 1, mp())
        if v < 1 << 32:
            c('der_length_short_integer', v, L())
            c('der_encode_short_integer', v, out, L())
            b = got()
            c('der_decode_short_integer', st(b), len(b), I)
            c('der_encode_short_integer', v, out, L(1))
    c('der_encode_integer', mp(5), out, L(1))
    bits = st(bytes(rnd.getrandbits(1) for _ in range(300)))
    for n in (1, 8, 9, 100, 300):
        c('der_length_bit_string', n, L())
        c('der_encode_bit_string', bits, n, out, L())
        b = got()
        enc.append(b)
        c('der_decode_bit_string', st(b), len(b), out, L())
        c('der_decode_bit_string', st(b), len(b), out, L(2))
    for n in (0, 1, 127, 128, 255, 256, 1000):
        c('der_length_octet_string', n, L())
        c('der_encode_octet_string', mb, n, out, L())
        b = got()
        enc.append(b)
        c('der_decode_octet_string', st(b), len(b), out, L())
        c('der_decode_octet_string', st(b), len(b), out, L(0))
    c('der_length_octet_string', 70000, L())
    c('der_length_bit_string', 800000, L())
    for w in (
        (1, 2, 840, 113549, 1, 1, 1),
        (1, 3, 14, 3, 2, 26),
        (2, 5),
        (2, 100, 3),
        (1,),
        (4, 1, 1),
        (1, 40, 1),
        (1, 2, 1 << 27),
    ):
        p = st(struct.pack('<%dI' % len(w), *w))
        c('der_length_object_identifier', p, len(w), L())
        r = c('der_encode_object_identifier', p, len(w), out, L())
        if r == 0:
            b = got()
            enc.append(b)
            c('der_decode_object_identifier', st(b), len(b), out, L(64))
            c('der_decode_object_identifier', st(b), len(b), out, L(1))
    for v in (0, 1, 127, 128, 1 << 20, 1 << 31):
        c('der_object_identifier_bits', v)
    for t, g in (('ia5', b'Hello, World! \x07@#'), ('printable', b"Hello World 123 (a+b)=c/d,e-f?")):
        for txt in (g, g * 9, g * 30, b'', b'\xff\x80'):
            p = st(txt)
            c(f'der_length_{t}_string', p, len(txt), L())
            r = c(f'der_encode_{t}_string', p, len(txt), out, L())
            if r == 0:
                b = got()
                enc.append(b)
                c(f'der_decode_{t}_string', st(b), len(b), out, L())
                c(f'der_decode_{t}_string', st(b), len(b), out, L(1))
        for ch in (65, 0, 10, 32, 200, 255, 300, 97, 126, -1):
            c(f'der_{t}_char_encode', ch)
            c(f'der_{t}_value_decode', ch)
    for txt in ('abc', 'h\u00e9llo \u20ac\u07ff\u0800', 'x' * 200, '\u4e00' * 100):
        b = txt.encode('utf-16le')
        p = st(b)
        n = len(b) // 2
        c('der_length_utf8_string', p, n, L())
        c('der_encode_utf8_string', p, n, out, L())
        b = got()
        enc.append(b)
        c('der_decode_utf8_string', st(b), len(b), out, L())
        c('der_decode_utf8_string', st(b), len(b), out, L(1))
    for ch in (65, 0x7F, 0x80, 0x7FF, 0x800, 0xFFFF):
        c('der_utf8_charsize', ch)
    for v in (0, 1, 7):
        c('der_encode_boolean', v, out, L())
        b = got()
        enc.append(b)
        c('der_decode_boolean', st(b), len(b), I)
    c('der_encode_boolean', 1, out, L(2))
    c('der_length_boolean', L())
    c('der_decode_boolean', st(b'\x01\x01\x55'), 3, I)
    ut = s.alloc(64)
    for d in (
        b'9105062345Z',
        b'910506234540Z',
        b'910506234540-0700',
        b'9105062345+0130',
        b'910506234540+0700',
        b'99',
        b'91x506234540Z',
    ):
        b = b'\x17' + bytes([len(d)]) + d
        enc.append(b) if len(d) > 4 and b'x' not in d else 0
        r = c('der_decode_utctime', st(b + bytes(8)), L(len(b)), ut)
        c('der_length_utctime', ut, L()) if r == 0 else 0
        c('der_encode_utctime', ut, out, L()) if r == 0 else 0
    for ch in b'059a+Z':
        c('char_to_int', ch)

    # lists: type data size used prev next child parent
    def lst(items):
        b = b''
        for t, d, n in items:
            b += struct.pack('<iiQIiQQQQ', t, 0, d, n, 0, 0, 0, 0, 0)
        return s.alloc(len(b), b)

    T = dict(
        BOOL=1,
        INT=2,
        SHORT=3,
        BIT=4,
        OCT=5,
        NULL=6,
        OID=7,
        IA5=8,
        PRN=9,
        UTF=10,
        UTC=11,
        CHO=12,
        SEQ=13,
        SET=14,
        SETOF=15,
    )
    oid = st(struct.pack('<4I', 1, 3, 6, 1))
    one = s.alloc(16)
    u32(one, 1)
    u32(one + 4, 77)
    items = [
        (T['BOOL'], one, 1),
        (T['INT'], mp(rnd.getrandbits(200)), 1),
        (T['SHORT'], one + 4, 1),
        (T['BIT'], bits, 20),
        (T['OCT'], mb, 30),
        (T['NULL'], 0, 0),
        (T['OID'], oid, 4),
        (T['IA5'], st(b'ia5!'), 4),
        (T['PRN'], st(b'Prn'), 3),
        (T['UTF'], st('utf\u00e9'.encode('utf-16le')), 4),
    ]
    outs = lambda: [
        (T['BOOL'], s.alloc(16), 1),
        (T['INT'], mp(), 1),
        (T['SHORT'], s.alloc(16), 1),
        (T['BIT'], s.alloc(64), 40),
        (T['OCT'], s.alloc(64), 64),
        (T['NULL'], 0, 0),
        (T['OID'], s.alloc(64), 16),
        (T['IA5'], s.alloc(64), 64),
        (T['PRN'], s.alloc(64), 64),
        (T['UTF'], s.alloc(64), 32),
    ]
    l = lst(items)
    c('der_length_sequence', l, len(items), L())
    r = c('der_encode_sequence_ex', l, len(items), out, L(), T['SEQ'])
    seq = got()
    assert r == 0
    for o in (1, 0):
        c('der_decode_sequence_ex', st(seq), len(seq), lst(outs()), len(items), o)
    c('der_decode_sequence_ex', st(seq), len(seq) - 3, lst(outs()), len(items), 1)
    c('der_encode_sequence_ex', l, len(items), out, L(10), T['SEQ'])
    bad = [(99, one, 1)]
    c('der_encode_sequence_ex', lst(bad), 1, out, L(), T['SEQ'])
    c('der_length_sequence', lst(bad), 1, L())
    nest = [(T['SEQ'], l, len(items)), (T['SHORT'], one + 4, 1)]
    c('der_length_sequence', lst(nest), 2, L())
    c('der_encode_sequence_ex', lst(nest), 2, out, L(), T['SEQ'])
    b = got()
    c(
        'der_decode_sequence_ex',
        st(b),
        len(b),
        lst([(T['SEQ'], lst(outs()), len(items)), (T['SHORT'], s.alloc(16), 1)]),
        2,
        1,
    )
    big = [(T['OCT'], mb, 1000), (T['OCT'], mb, 130)]
    c('der_encode_sequence_ex', lst(big), 2, out, L(), T['SEQ'])
    b = got()
    c(
        'der_decode_sequence_ex',
        st(b),
        len(b),
        lst([(T['OCT'], s.alloc(2000), 2000), (T['OCT'], s.alloc(2000), 2000)]),
        2,
        1,
    )
    c('der_encode_set', lst(items[:8]), 8, out, L())
    b = got()
    c('der_decode_sequence_ex', st(b), len(b), lst(outs()[:8]), 8, 0)
    c('der_encode_set', lst(bad), 1, out, L())
    so = [(T['OCT'], mb + i * 3, 3 + i % 3) for i in range(6)]
    c('der_encode_setof', lst(so), 6, out, L())
    c('der_encode_setof', lst(items[:2]), 2, out, L())
    for v in range(1, 17):
        c('ltc_to_asn1', v)
    a = lambda it: [q for x in it for q in x]
    c('der_encode_sequence_multi', out, L(), *a([(T['SHORT'], 1, one + 4), (T['OCT'], 9, mb)]), 0, 0, 0)
    b = got()
    c(
        'der_decode_sequence_multi',
        st(b),
        len(b),
        *a([(T['SHORT'], 1, s.alloc(16)), (T['OCT'], 20, s.alloc(32))]),
        0,
        0,
        0,
    )
    for b in enc:
        b = bytes(b)
        c('der_decode_choice', st(b), L(len(b)), lst(outs() + [(T['UTC'], s.alloc(64), 1)]), 11)
    c('der_decode_choice', st(b'\x99\x01\x00'), L(3), lst(outs()), 10)
    c('der_decode_choice', st(b), L(len(b)), lst([(T['CHO'], 0, 0)]), 1)
    # rand_prime, hashes' users
    for n in (8, 16, -16):
        m = mp()
        c('rand_prime', m, n, Y, WP)
    c('rand_prime', mp(), 1, Y, WP)
    c('pkcs_1_mgf1', H['sha1'], mb, 20, out, 100)
    c('pkcs_1_mgf1', H['sha256'], mb, 20, out, 64)
    key = fixed_key(rnd)
    pub = key.public_key()
    der = key.private_bytes(ser.Encoding.DER, ser.PrivateFormat.TraditionalOpenSSL, ser.NoEncryption())
    pd = pub.public_bytes(ser.Encoding.DER, ser.PublicFormat.SubjectPublicKeyInfo)
    p1 = pub.public_bytes(ser.Encoding.DER, ser.PublicFormat.PKCS1)
    k = [s.alloc(128) for _ in range(3)]
    [c('rsa_import', st(d), len(d), q) for d, q in ((der, k[0]), (pd, k[1]), (p1, k[2]))]
    c('rsa_import', st(p1[:-9]), len(p1) - 9, s.alloc(128))
    r_ = s.alloc(16)
    h = hashes.Hash(hashes.SHA1())
    h.update(b'x')
    dg = h.finalize()
    sigs = [
        (key.sign(b'x', padding.PSS(padding.MGF1(hashes.SHA1()), 8), hashes.SHA1()), 3, 8),
        (key.sign(b'x', padding.PKCS1v15(), hashes.SHA1()), 1, 0),
    ]
    for sg, pad, salt in sigs:
        for kk in (k[1], k[0]):
            c('rsa_verify_hash_ex', st(sg), 128, st(dg), 20, pad, H['sha1'], salt, r_, kk), struct.unpack(
                '<I', s.read(r_, 4)
            )
        c('rsa_verify_hash_ex', st(sg), 128, st(dg[::-1]), 20, pad, H['sha1'], salt, r_, k[1])
        c('rsa_verify_hash_ex', st(sg), 100, st(dg), 20, pad, H['sha1'], salt, r_, k[1])
        em = pow(int.from_bytes(sg, 'big'), 65537, pub.public_numbers().n).to_bytes(128, 'big')
        if pad == 3:
            c('pkcs_1_pss_decode', st(dg), 20, st(em), 128, 8, H['sha1'], 1024, r_)
            c('pkcs_1_pss_decode', st(dg), 20, st(em), 128, 9, H['sha1'], 1024, r_)
        else:
            c('pkcs_1_v1_5_decode', st(em), 128, 1, 1024, out, L(), r_)
            c('pkcs_1_v1_5_decode', st(em), 128, 2, 1024, out, L(), r_)
    x = st(pow(12345, 65537, pub.public_numbers().n).to_bytes(128, 'big'))
    c('rsa_exptmod', x, 128, out, L(), 1, k[0])
    assert int.from_bytes(got(), 'big') == 12345
    c('rsa_exptmod', x, 128, out, L(), 0, k[0])
    c('rsa_exptmod', x, 128, out, L(5), 0, k[0])
    c('rsa_free', k[2])
    s.call(F['rsa_make_key'], Y, WP, 128, 65537, s.alloc(128), seconds=200)
    c('rsa_make_key', Y, WP, 99, 65537, s.alloc(128))

    return s
