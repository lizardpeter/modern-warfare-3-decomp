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
