"""win32/win_net.cpp: NET_OpenSocks (Store 14033C6D0) against a scripted SOCKS5 server.

The model lives in the OBJECTS region: which call fails (socket, gethostbyname, connect, a send), the host's address
family, and up to three replies the server gives (length and bytes). Every Winsock call is logged there with its
arguments and, for send, the bytes sent, so both runs must say the same things to the server in the same order. The
greeting's fourth byte when credentials are set is never written by the original (B0020): the log masks it.
Usernames and passwords stay short enough for the 64-byte buffer; longer ones overflow it (B0019, the enhanced
build's test).
"""
import random
import struct

from unicorn import x86_const as X

from harness import OBJECTS

rng = random.Random(1928)

MODEL = OBJECTS + 0x8000  # u32 fail (bit 0 socket, 1 gethostbyname, 2 connect, 3+i the i-th send), u32 family
REPLIES = MODEL + 0x10    # three replies: u32 status (-1: error, else the length), then 64 bytes
REPLY_SIZE = 0x44
HOSTENT = MODEL + 0x200
LOG = OBJECTS + 0xA000    # u32 count, u32 sends, u32 recvs; then entries of 0x50 bytes
SOCKET, HOST_IP = 0x1234, bytes([10, 1, 2, 3])
ARGS = (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)
DVARS = {"net_socksServer": 0x148A8CB28, "net_socksPort": 0x148A8CB30, "net_socksUsername": 0x148A8CB38,
         "net_socksPassword": 0x148A8CB40}


def u32(mu, va):
    return struct.unpack("<I", bytes(mu.mem_read(va, 4)))[0]


def arg(mu, i):
    return mu.reg_read(ARGS[i])


def log(m, mu, call, a=0, data=b""):
    n = u32(mu, LOG)
    m.program_write(LOG + 12 + 0x50 * n, struct.pack("<II", call, a & 0xFFFFFFFF) + bytes(data[:64]).ljust(72, b"\0"))
    m.program_write(LOG, struct.pack("<I", n + 1))


def failing(mu, bit):
    return u32(mu, MODEL) >> bit & 1


def socket(m, mu):
    log(m, mu, 1, arg(mu, 0) | arg(mu, 1) << 8 | arg(mu, 2) << 16)
    mu.reg_write(X.UC_X86_REG_RAX, 0xFFFFFFFFFFFFFFFF if failing(mu, 0) else SOCKET)


def gethostbyname(m, mu):
    log(m, mu, 2, 0, m.read_cstr(arg(mu, 0)))
    mu.reg_write(X.UC_X86_REG_RAX, 0 if failing(mu, 1) else HOSTENT)


def htons(m, mu):
    v = arg(mu, 0) & 0xFFFF
    mu.reg_write(X.UC_X86_REG_RAX, (v >> 8 | v << 8) & 0xFFFF)


def connect(m, mu):
    assert arg(mu, 0) == SOCKET
    log(m, mu, 3, arg(mu, 2), bytes(mu.mem_read(arg(mu, 1), 8)))
    mu.reg_write(X.UC_X86_REG_RAX, 0xFFFFFFFF if failing(mu, 2) else 0)


def send(m, mu):
    assert arg(mu, 0) == SOCKET
    n = arg(mu, 2) & 0xFFFFFFFF
    data = bytearray(mu.mem_read(arg(mu, 1), min(n, 64)))
    if n == 4 and data[:3] == b"\x05\x02\x02":
        data[3] = 0  # B0020: never written
    sends = u32(mu, LOG + 4)
    m.program_write(LOG + 4, struct.pack("<I", sends + 1))
    log(m, mu, 4, n | arg(mu, 3) << 16, bytes(data))
    mu.reg_write(X.UC_X86_REG_RAX, 0xFFFFFFFF if failing(mu, 3 + sends) else n)


def recv(m, mu):
    assert arg(mu, 0) == SOCKET
    recvs = u32(mu, LOG + 8)
    m.program_write(LOG + 8, struct.pack("<I", recvs + 1))
    log(m, mu, 5, arg(mu, 2) | arg(mu, 3) << 16)
    status = struct.unpack("<i", bytes(mu.mem_read(REPLIES + REPLY_SIZE * min(recvs, 2), 4)))[0]
    if status > 0:
        m.program_write(arg(mu, 1), bytes(mu.mem_read(REPLIES + REPLY_SIZE * min(recvs, 2) + 4, status)))
    mu.reg_write(X.UC_X86_REG_RAX, status & 0xFFFFFFFF)


def wsa_get_last_error(m, mu):
    log(m, mu, 6)
    mu.reg_write(X.UC_X86_REG_RAX, 10061)


# the exe imports these by ordinal; pefile names them
IMPORTS = {f"ws2_32.dll!{n}": (f, 0) for n, f in [("socket", socket), ("gethostbyname", gethostbyname),
                                                   ("htons", htons), ("connect", connect), ("send", send),
                                                   ("recv", recv), ("WSAGetLastError", wsa_get_last_error)]}


def setup(fail=0, family=2, replies=(), server=b"proxy.example", port=1080, user=b"", password=b""):
    def run(w):
        w.write(MODEL, struct.pack("<II", fail, family))
        for i, r in enumerate(list(replies)[:3]):
            status, data = (r, b"") if isinstance(r, int) else (len(r), r)
            w.write(REPLIES + REPLY_SIZE * i, struct.pack("<i", status) + bytes(data).ljust(64, b"\0"))
        addr = w.alloc(HOST_IP)
        w.write(HOSTENT, struct.pack("<QQhhIQ", 0, 0, family, 4, 0, w.alloc(struct.pack("<QQ", addr, 0))))
        w.write(LOG, bytes(12))
        for name, value in (("net_socksServer", server), ("net_socksUsername", user),
                            ("net_socksPassword", password)):
            w.ptr(DVARS[name], w.alloc(bytes(0x10) + struct.pack("<Q", w.alloc(value + b"\0")) + bytes(0x48)))
        w.ptr(DVARS["net_socksPort"], w.alloc(bytes(0x10) + struct.pack("<i", port) + bytes(0x4C)))
        w.u32(0x148A8CB04, 0x77)        # usingSocks: cleared first
        w.write(0x148A8CB48, b"\xAA" * 16)  # socksRelayAddr
    return run


GREETING_NONE, GREETING_USER = b"\x05\x00", b"\x05\x02"
AUTH_OK = b"\x01\x00"
ASSOCIATED = b"\x05\x00\x00\x01" + bytes([192, 168, 7, 9]) + b"\x13\x88"


def inputs():
    good = [GREETING_NONE, ASSOCIATED]
    out = [{"args": [27960], "setup": setup(replies=good)},
           {"args": [28961], "setup": setup(replies=[GREETING_USER, AUTH_OK, ASSOCIATED], user=b"peter",
                                            password=b"hunter2")},
           {"args": [1], "setup": setup(replies=[GREETING_USER, AUTH_OK, ASSOCIATED], password=b"only")},
           {"args": [1], "setup": setup(replies=[GREETING_USER, AUTH_OK, ASSOCIATED], user=b"u" * 30,
                                        password=b"p" * 29)},          # 3 + 59 bytes: just fits
           {"args": [5], "setup": setup(fail=1)},
           {"args": [5], "setup": setup(fail=2)},
           {"args": [5], "setup": setup(fail=4)},
           {"args": [5], "setup": setup(family=23, replies=good)},     # not IPv4
           {"args": [5], "setup": setup(family=1, replies=good)},
           {"args": [5], "setup": setup(fail=8, replies=good)},        # greeting send fails
           {"args": [5], "setup": setup(fail=16, replies=good)},       # association send fails: ignored
           {"args": [5], "setup": setup(fail=16, replies=[GREETING_USER, AUTH_OK, ASSOCIATED], user=b"a")},
           {"args": [5], "setup": setup(replies=[-1])},
           {"args": [5], "setup": setup(replies=[b"\x05\x00\x00"])},  # three bytes
           {"args": [5], "setup": setup(replies=[b"\x04\x00"])},
           {"args": [5], "setup": setup(replies=[b"\x05\xFF"])},      # no acceptable method
           {"args": [5], "setup": setup(replies=[GREETING_USER, b"\x01\x01"], user=b"x")},
           {"args": [5], "setup": setup(replies=[GREETING_USER, b"\x02\x00"], user=b"x")},
           {"args": [5], "setup": setup(replies=[GREETING_USER, -1], user=b"x")},
           {"args": [5], "setup": setup(replies=[GREETING_NONE, -1])},
           {"args": [5], "setup": setup(replies=[GREETING_NONE, b"\x05"])},
           {"args": [5], "setup": setup(replies=[GREETING_NONE, b"\x05\x00"])},  # two bytes: reads stale buf[3]
           {"args": [5], "setup": setup(replies=[GREETING_NONE, b"\x05\x01\x00\x01" + bytes(6)])},
           {"args": [5], "setup": setup(replies=[GREETING_NONE, b"\x05\x00\x00\x03" + bytes(6)])},
           {"args": [65535], "setup": setup(replies=good, port=0x12345)}]
    for _ in range(40):
        ulen, plen = rng.randrange(0, 31), rng.randrange(0, 30)
        reply = rng.choice([GREETING_NONE, GREETING_USER])
        out.append({"args": [rng.randrange(0, 65536)],
                    "setup": setup(replies=[reply, AUTH_OK if reply == GREETING_USER else ASSOCIATED, ASSOCIATED],
                                   user=bytes(rng.randrange(97, 123) for _ in range(ulen)),
                                   password=bytes(rng.randrange(33, 127) for _ in range(plen)),
                                   port=rng.randrange(0, 65536))})
    return out


CASES = [
    {"name": "NET_OpenSocks", "ret": "void", "builds": ["iw5mp_ship"], "imports": IMPORTS, "inputs": inputs()},
]
