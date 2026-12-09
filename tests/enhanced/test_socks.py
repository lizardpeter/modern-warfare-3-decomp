"""P0028 (B0019, B0020, B0021): NET_OpenSocks with bounds.

Against a scripted SOCKS5 server (every send's bytes recorded in full):
- usernames and passwords up to 255 bytes each go out whole in one RFC 1929 request (the original's 64-byte buffer
  overflows past 61 bytes together), and the call returns normally with the relay set;
- a 256-byte one means no proxy: no socket, nothing sent, usingSocks 0;
- with credentials the greeting is [5, 2, 0, 2]; without, [5, 1, 0] as before;
- an association reply shorter than 10 bytes, a failed association send and every other failure leave usingSocks 0,
  close the socket and set socks_socket to 0;
- the original, given the same 255-byte credentials, writes past its 64-byte buffer (B0019's evidence).
"""
import struct

from unicorn import x86_const as X

BUILDS = ["iw5mp_ship"]
PATCH = "P0028"
SOCKET = 0x1234
ARGS = (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)
DVARS = {"server": 0x148A8CB28, "port": 0x148A8CB30, "user": 0x148A8CB38, "password": 0x148A8CB40}
USING, SOCK, RELAY = 0x148A8CB04, 0x148A8CD48, 0x148A8CB48
GREETING_NONE, GREETING_USER, AUTH_OK = b"\x05\x00", b"\x05\x02", b"\x01\x00"
ASSOCIATED = b"\x05\x00\x00\x01" + bytes([192, 168, 7, 9]) + b"\x13\x88"
LOG = []
SCRIPT = {}


def arg(mu, i):
    return mu.reg_read(ARGS[i])


def ret(mu, v):
    mu.reg_write(X.UC_X86_REG_RAX, v & 0xFFFFFFFFFFFFFFFF)


def models(ctx):
    def socket(m, mu):
        LOG.append(("socket",))
        ret(mu, SOCKET)

    def gethostbyname(m, mu):
        LOG.append(("gethostbyname",))
        ret(mu, SCRIPT["hostent"])

    def htons(m, mu):
        v = arg(mu, 0) & 0xFFFF
        ret(mu, (v >> 8 | v << 8) & 0xFFFF)

    def connect(m, mu):
        LOG.append(("connect",))
        ret(mu, 0)

    def send(m, mu):
        n = arg(mu, 2) & 0xFFFFFFFF
        LOG.append(("send", bytes(mu.mem_read(arg(mu, 1), n))))
        fail = SCRIPT.get("fail_send") == sum(1 for c in LOG if c[0] == "send")
        ret(mu, -1 if fail else n)

    def recv(m, mu):
        replies = SCRIPT["replies"]
        i = sum(1 for c in LOG if c[0] == "recv")
        LOG.append(("recv",))
        r = replies[min(i, len(replies) - 1)]
        if isinstance(r, int):
            return ret(mu, r)
        m.program_write(arg(mu, 1), r)
        ret(mu, len(r))

    def closesocket(m, mu):
        LOG.append(("closesocket", arg(mu, 0)))
        ret(mu, 0)

    def last_error(m, mu):
        ret(mu, 10061)
    ctx.imports({f"ws2_32.dll!{n}": (f, 0) for n, f in [
        ("socket", socket), ("gethostbyname", gethostbyname), ("htons", htons), ("connect", connect),
        ("send", send), ("recv", recv), ("closesocket", closesocket), ("WSAGetLastError", last_error)]})


def run(ctx, fn, user=b"", password=b"", replies=(GREETING_NONE, ASSOCIATED), fail_send=None, port=27960):
    models(ctx)
    LOG.clear()
    SCRIPT.clear()
    SCRIPT.update(replies=list(replies), fail_send=fail_send)

    def setup(w):
        ip = w.alloc(bytes([10, 1, 2, 3]))
        SCRIPT["hostent"] = w.alloc(struct.pack("<QQhhIQ", 0, 0, 2, 4, 0, w.alloc(struct.pack("<QQ", ip, 0))))
        for key, value in (("server", b"proxy"), ("user", user), ("password", password)):
            w.ptr(DVARS[key], w.alloc(bytes(0x10) + struct.pack("<Q", w.alloc(value + b"\0")) + bytes(0x48)))
        w.ptr(DVARS["port"], w.alloc(bytes(0x10) + struct.pack("<i", 1080) + bytes(0x4C)))
        w.u32(USING, 0x77)
        w.write(RELAY, b"\xAA" * 16)
    r = ctx.m.call(fn, [port], "void", setup, {}, {})
    writes = r[2]

    def read(va, n, default):
        return bytes(writes.get(va + i, default[i:i + 1])[0] for i in range(n))
    state = {"using": struct.unpack("<I", read(USING, 4, struct.pack("<I", 0x77)))[0],
             "socket": struct.unpack("<Q", read(SOCK, 8, bytes(8)))[0],
             "relay": read(RELAY, 16, b"\xAA" * 16)}
    return r[0], list(LOG), state


RELAY_SET = struct.pack("<HHIQ", 2, 0x8813, int.from_bytes(bytes([192, 168, 7, 9]), "little"), 0)


def sends(log):
    return [c[1] for c in log if c[0] == "send"]


def check_long_credentials(ctx):
    user, password = b"u" * 255, b"p" * 255
    r, log, s = run(ctx, ctx.enhanced("NET_OpenSocks"), user, password, [GREETING_USER, AUTH_OK, ASSOCIATED])
    assert not isinstance(r, str), r
    out = sends(log)
    assert out[0] == b"\x05\x02\x00\x02", out[0]
    assert out[1] == b"\x01\xff" + user + b"\xff" + password, len(out[1])
    assert out[2] == b"\x05\x03\x00\x01\x00\x00\x00\x00" + struct.pack(">H", 27960)
    assert s["using"] == 1 and s["relay"] == RELAY_SET and s["socket"] == SOCKET, s


def check_original_overflows(ctx):
    r, log, s = run(ctx, ctx.original("NET_OpenSocks"), b"u" * 255, b"p" * 255, [GREETING_USER, AUTH_OK, ASSOCIATED])
    assert isinstance(r, str) and "fault" in r, f"the original survived 513 bytes in its 64-byte buffer: {r}"


def check_too_long_means_no_proxy(ctx):
    for user, password in ((b"u" * 256, b""), (b"", b"p" * 300), (b"u" * 256, b"p" * 256)):
        r, log, s = run(ctx, ctx.enhanced("NET_OpenSocks"), user, password, [GREETING_USER, AUTH_OK, ASSOCIATED])
        assert not isinstance(r, str), r
        assert not log and s["using"] == 0, (len(user), len(password), log, s)


def check_greetings(ctx):
    _, log, s = run(ctx, ctx.enhanced("NET_OpenSocks"))
    assert sends(log)[0] == b"\x05\x01\x00" and s["using"] == 1 and s["relay"] == RELAY_SET
    _, log, s = run(ctx, ctx.enhanced("NET_OpenSocks"), b"peter", b"", [GREETING_USER, AUTH_OK, ASSOCIATED])
    assert sends(log)[:2] == [b"\x05\x02\x00\x02", b"\x01\x05peter\x00"] and s["using"] == 1, sends(log)


def check_failures_close_the_socket(ctx):
    cases = [  # (replies, failing send, credentials)
        ([GREETING_NONE, ASSOCIATED[:9]], None, b""),       # association reply too short (B0021)
        ([GREETING_NONE, b"\x05\x00"], None, b""),
        ([GREETING_NONE, ASSOCIATED], 2, b""),              # association send fails
        ([GREETING_NONE, ASSOCIATED], 1, b""),
        ([-1], None, b""),
        ([b"\x05\xff"], None, b""),
        ([GREETING_USER, b"\x01\x01"], None, b"x"),
        ([GREETING_USER, -1], None, b"x"),
        ([GREETING_NONE, -1], None, b""),
    ]
    for replies, fail, user in cases:
        r, log, s = run(ctx, ctx.enhanced("NET_OpenSocks"), user, b"", replies, fail)
        assert not isinstance(r, str), r
        assert s["using"] == 0 and s["socket"] == 0, (replies, fail, s)
        assert log[-1] == ("closesocket", SOCKET), (replies, fail, log)
        assert sum(1 for c in log if c[0] == "closesocket") == 1


CHECKS = [check_long_credentials, check_original_overflows, check_too_long_means_no_proxy, check_greetings,
          check_failures_close_the_socket]
