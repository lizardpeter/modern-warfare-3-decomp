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

## The server could change saved settings (B0029, fixed by P0035)

The server command that sets client dvars (`CG_SetClientDvarFromServer`, inlined in the Store's server command
parser 1400A58E0) set any dvar by name in the Xbox reference. The Store build added an allow-list: the lowercased
name's CRC-32 must be one of 63 at 140550E70.

- **Bug:** the list still holds dvars the player's config saves (`DVAR_ARCHIVE`), so a server change to them was
  written into `config_mp.cfg` and outlived the match. Of the 63, 19 are named from the exe's strings; the archived
  ones among them are the grenade indicator's sizes (`cg_hudGrenadeIconWidth/Height/Offset`,
  `cg_hudGrenadePointerWidth/Height/Pivot`). The other 44 aren't strings in the exe (dvars that menus or scripts
  create).
- **Reach:** any server the player joins. Annoying rather than dangerous with this list, but it's the hole the
  community clients close for Ghosts (iw6-mod, its S11).
- **Fix (P0035):** an existing dvar with `DVAR_ARCHIVE` is left as it is. The cheat-flagged dvars scripts use (the
  hardcore HUD, the dead-chat and voice dvars, third person) and the rest are set as before; `cg_fov` and
  `cg_fovScale` were already the player's (P0026).

## A long [{directive}] overflows the stack: server to client (B0030, fixed by P0036)

`UI_ReplaceDirective` (Store `1402F2B10`, `src/ui/ui_shared.cpp`) expands the `[{...}]` markers in a localized string
(key bindings and the like). Between the markers each character goes into a 256-byte stack buffer with nothing
stopping at its end.

- **Bug:** a directive longer than 255 characters writes past the buffer, through the result buffer and the saved
  registers, into the return address. One of exactly 256 has no terminator.
- **Reach:** a server. HUD element text, which game scripts set with `setText` and the server sends as config
  strings, goes through it (`CG_TranslateHudElemMessage`, Store callers 140063F20, 140064BF0, 140065C10), and so does
  the objective text, `cg_objectiveText`, one of the dvars the server may set (14009C240). Joining a malicious server
  is enough for it to take over the client. The community clients fix the same function (Ghosts' S7).
- **Evidence:** `tests/enhanced/test_directives.py check_original_overflows`: the original returns to
  0x4141414141414141 on a 1000-character directive.
- **Fix (P0036):** a directive is at most 255 characters; a longer one is dropped whole, nothing written for it.
  Everything else is the original's (the differential test's 240 inputs).

## The server could set any client dvar at connect (B0031, fixed by P0037)

A server mirrors some of its dvars to the clients through the "codinfo" config strings (names in 18..217, values in
218..417). The Store build checks one that changes later: `CG_ParseSingleCodInfo` (1400A86B0) sets the dvar only if
it carries flag bits 0x18, or its name is on a 29-entry CRC-32 allow-list (`sub_140313730`, 14056B170). That check
is the Store's; the Xbox reference has none.

- **Bug:** `CG_ParseCodInfo` (1400A7640), which sets all of them from the game state at every connect, didn't get
  the check: whatever names the server lists are set, archived settings and `fs_game` included.
- **Reach:** any server the player joins on another machine (`cgs.localServer` 0).
- **Evidence:** `tests/differential/test_cg_servercmds_mp.py`, the reconstruction setting `fs_game` and `cg_fov`
  from the server.
- **Fix (P0037):** the game-state path applies the same check as the Store's own update path;
  `tests/enhanced/test_codinfo.py` requires the same decision for each name as the Store's `CG_ParseSingleCodInfo`.

## A party state part index wasn't checked (B0032, fixed by P0038)

A party host sends its party state to members in parts. `PartyClient_PreParsePartyState` (Store `1400DB5E0`) takes
the part index from 3 bits of the message (0..7), but the Store build holds 7 parts (0..6); the Xbox reference only
asserted the index, and ship builds drop asserts. A part numbered 7 was written past the end of the client's party
state. The Store build added a size clamp to the same function but not this check.

- **Reach:** the host of a party or lobby the player is in.
- **Fix (P0038):** a part outside the 7 is dropped. `tests/enhanced/test_party_state.py`.

## A party state member index wasn't bounded (B0033, fixed by P0039)

The party state's member list (`PartyClient_ParseMemberListFromPacket`, Store `1400DA500`) gives each member's index
as a byte from the host's message and checks only that it's greater than the last one parsed, in the reference too.
An index past the 18 member slots was used to write that member's data past the member array.

- **Reach:** the host of a party or lobby the player is in.
- **Fix (P0039):** at that one read (`1400DA5B7`), an index outside the 18 slots reads as -1, which the parse's own
  invalid-index check rejects. `tests/enhanced/test_party_members.py`.

## Checked, not affected

- **Display mode enumeration** (Ghosts' DXGI mode list, its P0040): MW3 enumerates through D3D9 and stops at 256
  modes, its table's size. What remains trusts the driver: unbounded mode names and one slot too few for a 256th
  distinct refresh rate (B0024, `robustness`), fixed with the mode list itself (P0031, docs/enhanced-build.md).
- **Unbounded string append** (BO3's `I_strcat`, its B0001): MW3 has no `I_strcat`; its `I_strncat` (`14031AC80`)
  stops with `Com_Error` when the destination is already full and copies with `I_strncpyz`.
