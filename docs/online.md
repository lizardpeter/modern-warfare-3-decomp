# Online services in the Store build and enhanced isolation

The faithful Store multiplayer executable uses GDK and DemonWare. The enhanced build
uses BO2-style self-module bootstrap and local filesystem initialization. The local profile, polling completion and
local networking interfaces are available (local networking: loopback connectivity and the in-process DemonWare auth
route); the other GDK families remain unavailable. It never loads or forwards to the system runtime, even when Gaming
Services is installed.

## The GDK (XGameRuntime)

The exe links the 2024 PC GDK's thunk library (`xgameruntime.lib`, edition 240308, version 0x6336 = 25398 passed to
`InitializeApiImplEx`). Every GDK call is a thunk that asks the query wrapper `XGameRuntimeQueryApi` (140360220), which calls the runtime's `QueryApiImpl` for an interface and calls one
vtable slot. The runtime is loaded by `XGameRuntimeLoadModule` (1403601E0) with
`LoadLibraryExA("xgameruntime.dll", 0, LOAD_LIBRARY_SEARCH_SYSTEM32)`: only from System32, so a DLL in the game
folder can't stand in for it the way the X3DAudio loader does; the enhanced build redirects that one function.

All 91 thunks are named from the library itself (`tools/gdk/name_thunks.py` -> `analysis/iw5mp_ship/gdk/thunks.tsv`,
matched by interface GUIDs and slot; `records/names.tsv`, method `library`):

| Area | APIs used | Used for |
|---|---|---|
| XAsync, XTaskQueue, XThread | 19 | the async plumbing every other API completes through |
| XUser | 24 | sign-in (`XUserAddAsync`), gamertag, XUID, privileges, the DemonWare token (`XUserGetTokenAndSignatureAsync` for `https://auth3.prod.demonware.net`) |
| XGameSave | 12 | the player's saves (a GDK save container, synced by the Xbox app) |
| XStore | 10 | the game licence (`XStoreQueryGameLicenseAsync`), DLC licences |
| XPackage | 8 | DLC packages: enumerate, mount, install events |
| XNetworking | 10 | connectivity hint, TLS certificate checks for DemonWare HTTP |
| XGameInvite, XGameEvent, XGameUi, XSystem, XGame | 7 | invites, telemetry events, profile card, sandbox, title id |

## DemonWare

Compiled in whole (bdCore, bdNet, bdSocket with DTLS and NAT traversal, bdLobby with auth, storage, stats, teams,
counters, profiles, matchmaking, messaging, rich presence, content streaming, anti-cheat, event log, bandwidth test).
Log-on is `dwLogOnFrame` (1401145C0) per controller, from `Live_ControllerFrame`:

1. `dwLogOnStart` (140114C40): rate-limited start, state 1.
2. `dwLogOnUpdate` (1401148E0), state 3: resolve `auth3.prod.demonware.net` (`dwResolveHost`, bdGetHostByName).
3. State 4: `bdHTTPAuthService::authorizeXBoxOne` (title 0x906): gets the user's Xbox token for the auth URL from
   XUser, then posts it over WinHTTP (`bdHTTPWorkerWinHTTPImpl`, https, port 443).
4. State 5: wait for the auth service; status 700 is success.
5. State 6: resolve `lsg.2310.prod.demonware.net`, `bdLobbyService::connect` on TCP 3074 with the auth ticket.
6. State 7: wait for the lobby (`bdLobbyService::getStatus` == 2), then state 8, logged on: stats download, party,
   presence.

Other hosts: `mw3-stun.us/eu.demonware.net` and `stun.{us,eu,jp,au}.demonware.net` (NAT discovery), XCurl and WinHTTP
callers.

### Emulated online protocol

The Store log-on path at `140114B7C` calls `bdLobbyService::connect` at `1403F3980`. Its constructor
sets the flag at connection offset `0x98`, so the connect callback sends the 28-byte protocol 210
hello at `1404087F0`. BO2's emulated lobby uses the legacy 200 handshake and cannot serve this
client unchanged. MW3's client explicitly rejects the legacy reply while waiting for the 210 server header.

`tools/demonware/auth.py` encodes the Store auth response and packed title `0x906` client ticket.
`tools/demonware/lobby210.py` decodes the 210 hello and client proof, constructs the server challenge,
and derives the verification and record key material. `tools/demonware/records210.py` uses the
directional AES-CBC and HMAC keys from the Store record paths at `140408BB0` and `140406E20`.
The differential check runs the original Store ticket deserializer at `1404049D0` and key expansion
at `140406B40` with modeled HMAC-SHA1 primitives. Record tests cover both directions, invalid MACs
and repeated sequences. The game still needs a configured service transport and the native Online task handlers.

## Enhanced build: fail-closed GDK boundary

- `XGameRuntimeLoadModule` resolves the enhanced DLL itself by address, never a system DLL.
- Both initialization exports initialize the local game-directory path using the enhanced
  module's filename, or return an error if that fails. Shutdown is a no-op.
- This mirrors BO2's split between local startup and rejected interface queries, while retaining
  IW5's existing game-folder convention rather than T6's LOCALAPPDATA path.
- Except for the local user, gamertag, polling completion, local networking, feature-availability, XGameSave, XGame
  and XSystem interfaces, `QueryApiImpl` rejects interfaces with E_NOINTERFACE and clears the output pointer;
  a null output pointer gets E_POINTER. XStore, XPackage and other external service families remain unavailable. No system runtime or entitlement provider is invoked.
- The legacy provider is not exposed. The local profile has a session-local ID and name, retained handles, local-ID lookup, one-user capacity and polling completion. The compatibility `XUserGetId` slot returns the existing private DemonWare account key for a valid local handle, and `XUserFindUserById` resolves only that key. `XUserGetLocalId` remains the distinct session-local handle key. Both are independent of Xbox account identity. Classic and modern name queries support the local name with an empty modern suffix. It reports the profile SignedIn (locally: it is not an Xbox account), not a Store user, every Xbox account privilege allowed (the local profile has no account restrictions), and accepts change-event registrations (the profile never changes). Local work/completion queues, delayed and immediate callbacks, and the default process queue are implemented. Composite ports and generic XAsync provider operations remain unsupported. No platform authorization is supplied. No sign-in, license or DLC success is fabricated.
- Local networking (P0016): `XGameRuntimeIsFeatureAvailable` reports XNetworking (10) and nothing else; the
  connectivity hint is InternetAccess, unrestricted, initialized (the game's services are the local DemonWare); a
  change registration gets the GDK's documented initial notification, on the given queue, else the process queue,
  else at once. `XUserGetTokenAndSignatureAsync` gives a placeholder token for the DemonWare auth URL only (it goes to
  the in-process auth route, which issues its own tickets and doesn't read it); every other URL has no token. The
  security-information query answers empty metadata for the auth route only.
- XGame and XSystem: the title's own constants, which `XblInitialize` reads: title ID 66CB4BCA (the SCID's suffix),
  sandbox RETAIL.
- XGameSave (P0017): files in the game folder's `players\<container>\`, each update written through temporary files,
  completing at submission through the local XAsync (`Gdk_LocalComplete`).
- The existing libHttpClient XCurl provider still rejects all HTTP operations locally.

## Engine startup and vendor transport redirects

The Store engine's initialization at `14026D290` calls `1401A2CA0` before loading
`code_pre_gfx_mp`. The latter calls `XblInitialize` with no explicit task queue. It needs
the process task queue, the title ID and the sandbox; when the GDK boundary had none of
them, the Xbox Live SDK returned `0x800701AB` and the engine took its shutdown path, and
P0005 replaced the routine to skip `XblInitialize`. That left the Xbox Live context
creation in the player setup (`XblContextCreateHandle`, 14036A090) failing, so the setup
never reached its profile step. P0005 is withdrawn: the local queues, XGame and XSystem
let the original startup run unchanged.

| Store entry | Enhanced behavior |
|---|---|
| `1404148F0` DemonWare DNS | Returns zero addresses before Winsock, including for official authentication, lobby and STUN names. |
| `140414D00` DemonWare datagram | Returns the vendor socket's normal failure result before `sendto` or `WSASendTo`, except to the local DemonWare's discovery port on 127.0.0.1 (P0015). |
| `140449870` DemonWare TCP connect | Returns the vendor socket's connection-failure result before Winsock, including for numeric addresses. |
| `1403E9FE0` DemonWare WinHTTP start | Completes the original request with `ERROR_WINHTTP_CANNOT_CONNECT` before opening a connection. |
| `1403DF670` libHttpClient WinHTTP start | Returns the connection-failure HRESULT before opening the request. |

The engine's own UDP paths remain available. These redirects cover the identified
vendor call paths. Process-wide isolation requires a network trace.


## Faithful reconstruction and verification

The first faithful loader candidate lives in `src/gdk/xgameruntime_thunks.cpp`; its
enhanced override remains separate. The candidate restores the original lazy loader
and HRESULT behavior described in records/names.tsv, not any local service policy.
It is not marked matched pending the original-vs-reconstruction differential results.
The test models the Win32 load API and compares the call arguments, returned HRESULT
and writes to the original module global over cached, successful and failed loads.

The CI job also exports the pinned original instructions for the three loader/query
functions and all named thunks as an artifact using `tools/gdk/disassemble_runtime.py`.
This is evidence for reconstructing the remaining bodies rather than assuming that
matching a GUID and slot proves complete control flow. The enhanced rejection test
reads every actual IID/class pair from the generated thunk catalogue.


## Local DemonWare (P0008)

`enhanced/DW/local_demonware.cpp`, inside `iw5_enhanced.dll`, loopback only, started by the first lookup of its host
names. Nothing else to run.

| Step | How the game reaches it |
|---|---|
| Resolve | `BdGetHostByName` (1404148F0): `auth3.prod.demonware.net` and `lsg.*.prod.demonware.net` give 127.0.0.1; every other name (the STUN hosts included) still finds nothing. |
| Auth | `makeAuthForXBoxOne` (1403F29B0) serializes `auth_task`, `iv_seed`, and `title_id` as decimal strings using the string mode of the JSON writer (1403FE510). `BdBeginWinHttpRequest` (1403E9FE0) hands the private POST to the in-process service and completes the original HTTP response with the body and status. |
| Tickets | `{"auth_task":45,"code":700,...}`: a client ticket the game's decoder (1404049D0) reads (title 906, account 0009000000000001, "Unknown Soldier", a fresh 24-byte session key) and a random 128-byte server ticket; the service keeps the session key issued with each server ticket. |
| Lobby | `BdConnectStream` (140449870) connects 127.0.0.1:3074 to the service's own port (any other address still fails). Protocol 210 (proof check and record keys: `IW5_DemonWare210Verify`, `enhanced/DW/lobby210.cpp`): the 28-byte hello, the challenge, the client auth frame with the server ticket and its proof (which must match that ticket's session key), the server's proof, then records: AES-128-CBC with a fresh IV, HMAC-SHA1 truncated to 8 bytes, a counter per direction (BDDATA keys). |
| After the handshake | The connection ID header (type 4, a typed uint64; the task manager waits for it, `bdLobbyService::pump` 1403F5370), then a reply per task in order (type 1: typed transaction ID, typed error, typed task ID, results; `bdRemoteTask::handleTaskReply` 1403F18E0). |

| NAT traversal (P0015) | bdNet, started online once logged on (`Live_ControllerFrame` 140337580 through 140257AB0), resolves its NAT traversal hosts (`mw3-stun.us/eu`; `stun.*` are the parameters' defaults) to 127.0.0.1 and sends address discovery (`bdIPDiscoveryClient`) and NAT type discovery (`bdNATTypeDiscoveryClient`) to the service's UDP port, which `bdNetStartParams::bdNetStartParams` (140410970, enhanced) sets as the NAT traversal port, UPnP disabled. `enhanced/DW/local_stun.cpp` answers: the sender's address from the port asked; test 2 from a second port of the same address, an open NAT. bdNet then reports itself started (140257AB0's state 4 or 6). |

The local lobby serves time (0x0C/6), synthetic location (0x1B/2), and an empty mailbox (0x06/1).
It echoes empty keepalives and returns `BD_SERVICE_NOT_AVAILABLE` for the raw bandwidth probe (0x12/1)
in request order, as BO2 does. The task log reports other unavailable services.
Storage serves user uploads and downloads for the one local account (0x0A/1 and 0x0A/3), with
atomic file replacement in `players2/demonware`. Publisher requests (0x0A/7) read named local files
from `publisher` next to the game. A missing file returns `BD_NO_FILE`.

`Live_SyncOnlineDataFlags` (140220CD0) checks `1403386A0` before treating the player as ready.
That path checks the Store license byte via `1401A43F0` in addition to checking the player and
controller. A successful local DemonWare handshake does not set that byte or supply a Store license.

The Wine smoke workflow checks the project approval before staging the game. Its entitlement job
uses GitHub Actions OIDC to authenticate to the Worker in `tools/gdk/entitlement_worker.mjs`.
The Worker maps this workflow on `main` to the account recorded in `APPROVED_MW3_ACCOUNT`
for Store product `9MWLCKRNH7LC`. Clearing that binding revokes the approval for future launches.
The approval has no run ID or expiry. The GitHub credential follows GitHub's OIDC validation rules.
The Worker imports the RSA signing keys from its `GITHUB_ACTIONS_JWKS` binding. On GitHub key
rotation, refresh the binding from the issuer's published JWKS.
The game launches in its separate loopback-only job. The Worker approval governs the smoke launch
and the retail client still performs its own entitlement checks.

`tests/service/run.py` builds the service into a small console program, runs it under Wine (CI: the
`local-demonware` job) and plays the game's part with the reference protocol code in `tools/demonware/`: the auth
reply and client ticket, the handshake with the issued ticket, the connection ID, the server-time reply, a
service-not-available reply, refusal of a corrupt record, a proof from another key and a ticket it didn't issue.

### What PLAY waits for

The main menu's PLAY (`MAIN_BUTTON_LIST_0`) runs `execWithResolve xsignin` when its "already online" condition is
false. `xsignin` is `CL_Live_SignInAny` (1400CEC30): it sets the online connection request (`s_connectionState`
1448DA8F4) to 1 and calls the sign-in submission (1401A4DC0). For a player who is already signed in, the submission
returns 0 having started nothing: that is not a failure. Each frame, 1402202B0 moves the request to 2 (the
"connecting" wait), and once 1.5 s have passed and the online readiness check (140338740) passes, clears it and
resumes the menu action that asked (1402F2C50, the `execWithResolve` continuation); after 60 s it gives up with
`EXE_DEMONWARE_DISCONNECT` (or `XBOXLIVE_NETCONNECTION`). 140338740 passes only when all of these hold:

- the network-connected flag (14A706B22) is set: `bdHTTPWorkerWinHTTPImpl`'s connectivity hint callback (1403EA350)
  sets it from `connectivityLevel > LocalAccess`. It registers the callback only if
  `XGameRuntimeIsFeatureAvailable(XNetworking)`, and relies on the registration's initial notification (P0016);
- bdNet has started (14056130C is 4 or 6): online, that needs address and NAT type discovery answered (P0015);
- the player is signed in and the DemonWare log-on is complete (`dwGetLogOnStatus` 2, state 8: the local DemonWare,
  P0008, with the token of P0016).

Once resumed, PLAY opens the online menu (`menu_xboxlive`) only if `isprofilesignedin` (1403386A0: signed in, the
licence byte, and the active profile's stats loaded, 1400B1770); otherwise it runs `xsignin` again. The stats are
loaded when the player setup (1401A5A10) completes: it needs the Xbox Live context (`XblInitialize` run, P0005
withdrawn), the profile's state SignedIn, its privileges and a change-event registration, and then its profile
step (1401A6020) needs the XGameSave provider (P0017) to set the active profile (140270570) and load its stats
(1400B17B0).

The withdrawn P0009 made the request go back to 0 whenever the submission returned 0, i.e. for every signed-in
player, so PLAY did nothing; without it the original waited out the 60 s because the first two conditions never
held. With all of the above, PLAY opens the online menu (Find Game, Private Match, ...) and its "Fetching Online
Profile" wait (`popup_gettingdata`). That closes once `Live_SyncOnlineDataFlags` (140220CD0) reports none of 0x338;
the last missing bit was 0x100, `SocialConfig_Ok`, which needs the publisher file `social_TU21.cfg`. The local
DemonWare serves it and `playlists_tu21.aggr` from built-in defaults (P0018; a file in `publisher\` wins). The
playlist script's entries are comma-separated (`mp_dome,tdm,1`); `check_local_playlists_parse` runs the game's
own parser over it.

### Through to a private match

The smoke run (`.github/workflows/startup-smoke.yml`) now goes PLAY → Private Match → Start Game through the native
menus with the shipped DLLs, and the client receives advancing snapshots on Seatown (Team Deathmatch, the lobby's
default; CI run 46210236xxx onwards, `store-client-state.txt`: `state=9 ... map=maps/mp/mp_seatown.d3dbsp`), which
`tools/gdk/map_entry_gate.py` accepts as map entry. Still answered as unavailable or missing, without blocking that
path: the player's own storage files on first run (`mpdata`, `metplayerdata`: `BD_NO_FILE`), storage task 5
(`RCCheck`, `eliteCreateAClassBlob`), services 0x1C and 0x32, the bandwidth test (as BO2), and the motd/iotd and
heatmap publisher files. The PLAY path through the native menu is checked by the startup smoke run (store-client-state.txt samples the
request, bdNet's state and the flag after PLAY).


## Connection evidence and map-entry gate

The smoke test logs bounded per-API local XUser return values, without logging identity or token data.
The read-only pinned-PE report `tools/gdk/connection_evidence.py` lists original direct callers and
instructions of the connection functions. Neither static call graphs nor interface GUID queries prove an API ran.
The smoke run now enables original engine logging and an active-action echo, and fails unless both the original
client initialization completion and the active-action echo appear in order. The active-action mechanism comes
from the Xbox reference; absence of these markers on Store means **unverified**, not a diagnosis of the failure.
A passing marker gate still needs screenshot and input review for playable gameplay. The existing local service
protocol tests exercise an isolated synthetic client, not an authenticated retail game session. No Store, Xbox
identity, token or privilege authorization has been added or modified in this pass.

### Observed retail user setup (CI 46124549841)

The actual Store multiplayer run recorded XUserAddAsync and XUserAddResult returning S_OK, followed by XUserGetId returning E_NOINTERFACE. No token request was observed. The original user setup callback rejects a failed Xbox ID lookup; a local identity is not an Xbox account. The subsequent compatibility update supplies the private account key at the numeric ID boundary, without changing the token, privilege, Store or sign-in-state results. The new behavior is pending a live run. The original retail session is still unavailable in the isolated environment. Local lookup, capacity, name components and invalid options are tested independently.

### Synthetic token ABI fixture

`tests/native/test_token_mock.cpp` is a standalone host-only fixture with unmistakably synthetic strings. It uses the real local queue adapter and checks the 32-byte x64 result header, string lengths including terminators, result-buffer bounds, callback dispatch, cancellation and one-shot retrieval. It is built only as a separate CI test executable. No game DLL, runtime vtable, token service, network request or entitlement decision uses this fixture. The enhanced build's own token result (P0016) has the same layout.

### Game-facing local response integration test

The startup smoke workflow runs the enhanced build as shipped (the former separate `runtime-ci-local` variant is now
the normal build, P0016) in a fresh network namespace containing only loopback. The XUser token response is a
placeholder, available only for the POST token request to the in-process DemonWare auth route. The workflow collects
each observed API result and requires independent client activation evidence. A token result or service handshake
alone is not map-entry proof.

### Local HTTP worker prerequisite

Run 46127037564 confirmed the synthetic token was consumed but no HTTP handler ran. Its rejected interface audit also recorded the networking security-info family. Original `1403EC3C0` queries `XNetworkingQuerySecurityInformationForUrlUtf16Async` before entering the worker callback `1403EA3E0`; only after that callback retrieves metadata does it call `1403E9FE0`. The original auth constructor retains the domain, not just the resolved IPv4 address. The enhanced build recognizes the exact private auth route and provides an empty local-transport metadata result because no TLS connection exists. It never claims certificate verification and all other URLs are refused. The in-process HTTP handler accepts only the exact auth route and POST (the original domain or the resolved loopback address); all other routes fail without a network call.
