# Security

Findings confirmed against the reconstruction, with the enhanced build's fix. Each has a row in `records/bugs.tsv`
(kind `security`) and a patch in `records/patches.tsv`. Candidates still to check are in `docs/roadmap.md`
(Security).

## SOCKS5 credentials overflow the stack (B0019, fixed by P0028)

`NET_OpenSocks` (Store `14033C6D0`, `src/win32/win_net.cpp`) is Quake 3's SOCKS5 client. When the proxy asks for a
password, it builds the RFC 1929 request in a 64-byte stack buffer (`rbp-0x40`) and copies `net_socksUsername` and
`net_socksPassword` into it with their full `strlen`, unchecked. More than 61 bytes together write past the buffer
into the saved registers and the return address.

- **Reach:** both are archived string dvars, so the config file or the command line sets them; it runs when
  `net_socksEnabled` is on (off by default) as the network opens, and the proxy (the one named in `net_socksServer`)
  chooses username/password. The server can't set them on the client: neither is on the client's list of
  server-settable dvars (`140550E70`). So it needs a hostile config, not a hostile server. The same function in
  Ghosts is S20/B0025 there (Ghosts P0039).
- **Evidence:** `tests/enhanced/test_socks.py check_original_overflows`: the original faults on 255-byte credentials.
- **Fix (P0028):** each field at most 255 bytes, as the protocol allows (longer: no proxy, nothing sent), in a buffer
  that holds the largest request. The same patch fixes the greeting's unwritten byte (B0020), short association
  replies read from stale buffer bytes (B0021), and the socket leaked on failure.

## Key names from 0x80 up index before the bindings (B0022, fixed by P0029)

`Key_StringToKeynum` (Store `1400AFAC0`, `src/client/cl_keys.cpp`) returns a one-character key name as its *signed*
char. A byte from 0x80 to 0xFE comes back as -128 to -2; `bind`, `bind_swap` and `unbind` check only for -1 and pass
it to `Key_SetBinding` (`1400AF9A0`), which writes the binding at `1407F60BC + 12 * keynum`: up to 1.5 KB before the
256-entry table (`bind_swap` also reads there).

- **Reach:** a `bind` line with a non-ASCII key byte in a config file, or typed in the console (P0025). A server
  can't run client commands, so not remotely. Ghosts has the same flaw (its S17/B0009, P0041).
- **Evidence:** `tests/differential/test_cl_keys.py` runs the original on every byte: 0x80-0xFE come back negative.
- **Fix (P0029):** such a byte is no key (-1), so the commands ignore it, as for an unknown name.

## Wildcard matching takes exponential time (B0023, fixed by P0030)

`I_stricmpwild` (Store `14031AB10`) matches a `*` by calling itself once for each character it could absorb: with
several stars and a string that doesn't match, the calls grow exponentially (6 stars against 40 characters take over
200,000 instructions in the test; 14 never finish). A `?` also matches the string's terminator and reads past it.

- **Reach:** local only. Its callers match file names against the game's own filters (`Sys_ListFiles`) and message
  channel names against the `con_gameMsgWindow*Filter` dvars (`Con_InitGameMsgChannels`). BO3 has the same function
  (its B0002, P0026).
- **Fix (P0030):** the usual iterative glob with one backtrack point at the last star: the same matches, time at most
  the product of the two lengths, no recursion; `?` needs a character.

## Checked, not affected

- **Display mode enumeration** (Ghosts' DXGI mode list, its P0040): MW3 enumerates through D3D9 and stops at 256
  modes, its table's size. What remains trusts the driver: unbounded mode names and one slot too few for a 256th
  distinct refresh rate (B0024, `robustness`), fixed with the mode list itself (P0031, docs/enhanced-build.md).
- **Unbounded string append** (BO3's `I_strcat`, its B0001): MW3 has no `I_strcat`; its `I_strncat` (`14031AC80`)
  stops with `Com_Error` when the destination is already full and copies with `I_strncpyz`.
