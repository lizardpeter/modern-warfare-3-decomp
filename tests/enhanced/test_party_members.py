"""P0039 (B0033): a party state member index outside the 18 member slots is read as -1.

- The member list parse's MSG_ReadByte at 1400DA5B7 goes to Enhanced_ReadPartyMemberIndex (the loader's call hook
  table, with the original call's bytes).
- Every byte 0..17 comes back as it is; 18..255, and MSG_ReadByte's own -1 at the end of a message, come back as -1,
  which the parse's existing "index <= last parsed" check (signed, against a last index that starts at -1) rejects.
"""
import struct

from runtime_link import CALL_HOOK_SIZE, CALL_HOOKS

BUILDS = ["iw5mp_ship"]
PATCH = "P0039"


def check_member_index_hook_in_the_table(ctx):
    h = next(h for h in CALL_HOOKS if h.hook == "Enhanced_ReadPartyMemberIndex")
    assert (h.site, h.callee) == (0xDA5B7, 0x281170)
    table = ctx.recon.exports["iw5_call_hooks"]
    base = ctx.original("MSG_ReadByte") - h.callee
    for i in range(struct.unpack("<Q", bytes(ctx.m.mu.mem_read(table, 8)))[0]):
        rva, target, original = struct.unpack("<QQ5s3x", bytes(ctx.m.mu.mem_read(table + 8 + CALL_HOOK_SIZE * i,
                                                                                   CALL_HOOK_SIZE)))
        if rva == h.site:
            assert target == ctx.enhanced("Enhanced_ReadPartyMemberIndex")
            assert struct.unpack("<Bi", original) == (0xE8, ctx.original("MSG_ReadByte") - (base + h.site + 5))
            return
    raise AssertionError("no call hook at the member index read")


def check_member_index_kept_to_the_slots(ctx):
    for value in list(range(256)) + [-1]:
        got = ctx.m.call(ctx.enhanced("Enhanced_ReadPartyMemberIndex"), [0x1000], "int", None,
                         ctx.hooks({"MSG_ReadByte": lambda mu, v=value: v & 0xFFFFFFFF}), {})[0]
        want = value if 0 <= value < 18 else -1
        assert got == want, (value, got)



CHECKS = [check_member_index_hook_in_the_table, check_member_index_kept_to_the_slots]
