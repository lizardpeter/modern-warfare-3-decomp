# Verification

`matches` means a passing automated test that runs the reconstruction and the original on the same inputs and
compares behaviour (optimised builds won't byte-match). `tools/check_records.py` fails CI if `records/functions.tsv`
claims `matches` without a harness to show it.

## compiles: the hybrid-link build

`tools/build_recon.py [--build iw5mp_ship]` compiles every `.cpp` under `src/` with clang for x64 Windows (VS2019
16.11 compatibility, MSVC ABI and name mangling) and links `build/<build>/recon.dll`. Ported from
black-ops-2-decomp's Store path (slot table from black-ops-3-decomp, TLS from ghosts-decomp). Only the x64 Store
builds are linked: the Xbox 360 references aren't run.

- Exports: every function the Store build identifies (`tools/symbols.py`: `records/names.tsv`, then the matcher's
  anchored pairs, resolved by scoped plain name, so the Xbox MAP's 32-bit decorations don't matter).
- Hybrid link: anything the reconstruction uses but doesn't define resolves to the Store exe. Functions go through a
  slot table the DLL's entry point (`iw5_hybrid_entry`) rebases, imports through the exe's import table, exe data
  through slot loads (`-mcmodel=large`, `movabsq` rewritten). Not identified yet: a `ud2` trap. `hybrid.tsv` lists
  every dependency; the link fails if code holds an exe address directly.
- Build environment (`tools/recon/`, not game source): `crt_x64.s` (`strlen`, `strcmp`, which VS2019 expands
  inline, and `__chkstk`); minimal CRT headers; `iw5_assert.h` (MW3's `MyAssertHandler` shapes; the Store builds
  have no asserts, so `IW5_NO_ASSERTS` compiles them away); `iw5_static.h` for original statics and globals.
  Headers carried over from BO2 still describe VS2010 in places and are trimmed as they come into use.

## matches: differential tests

`tests/differential/run.py [--build iw5mp_ship] [--check-records] [-k text] [--jobs N]` maps the Store exe and `recon.dll`
into one Unicorn machine (`harness.py`, from black-ops-2-decomp) and runs each exported function and its original
on the same inputs. Cases live in `test_*.py` as `CASES`, keyed by plain name. A case passes when every input gives
the same return value (floats bit for bit), the same bytes in every buffer passed by pointer, the same writes to
either image's globals and the same observed calls. Inputs on which the original faults are skipped; a
reconstruction that reaches a trap is `blocked`. Imports are stubs returning 0 unless modelled: `memset`,
`memcpy`, `memmove`, `strchr`, `strlen`, `atoi`, `tolower`, `toupper` (the C locale) and `strncpy`, which fills a
page at a time so a negative count turned `size_t` faults as the real one would.

`--check-records` fails if `records/functions.tsv` claims `matches` for a function that didn't pass. CI
(`.github/workflows/check.yml`, job `reconstruction`) builds the DLL and runs the tests with it on every push.

The default is one process. With `--jobs N`, each worker owns an emulator and loads all test cases.
The parent assigns individual functions to the workers, writes one results table in address order,
then checks the combined results against the records. Use fewer workers when memory is limited.
For example, `python3 tests/differential/run.py --jobs 3 --check-records` runs the full stock suite.

First file: `src/universal/q_shared.cpp`, the string utilities (17 functions, `test_q_shared.py`, all passing).
A deliberate change (`I_CleanChar` on 0x93, signed bytes in `I_strnicmp`) fails, so the comparison discriminates.
Each function is identified in the Store build by reading (`records/names.tsv`, `semantic+differential`): the
Store copies of a file's functions sit together, roughly in alphabetical order, and the gaps between matched ones
hold the rest of the file (docs/store-build.md). Reading also corrects the matcher: its callee pair
`LiveStorage_SetPostDownloadCommand` at `14031AD50` is `I_strncpyz`.

Second: `src/universal/com_math.cpp`, the angle and vector functions the input code uses and their neighbours (13
functions, `test_com_math.py`, about 8,700 inputs including signed zeros, denormals, infinities and NaNs with
payloads), all bit for bit. The Store build's float code is the model, not the Xbox's: it keeps `AngleDelta` and
friends in float, scales `atan2` by `180.0f / M_PI` computed in float (57.2957763671875) and adds 0 or 360 without a
branch, so `vectoyaw` returns +0.0 where `if (yaw < 0) yaw += 360` would keep -0.0; `Vec2Normalize`'s divisor is a
select (`-length >= 0 ? 1 : length`) whose NaN behaviour Ghidra's rendering of the Xbox code hides. Each of those
changed back fails its test. The harness models `atan2` and `floor` (doubles in XMM registers).

Third: the mouse's command side in `src/client_mp/cl_input.cpp`: `CL_GetMouseMovementWithSensitivity` (with
`CL_GetMouseMovement` inlined) and `CL_MouseMove` (900 inputs including infinite dvars and NaN movement), with
`ClampChar`. Read the Store's instructions for float clamps and selects, not only Ghidra's pseudocode: its speed cap
is `minss`/`maxss`, which pass a NaN movement through, and Ghidra renders the pair as `<=` comparisons that would
clamp it. Written as `cap < mx ? cap : mx` and `-cap > capped ? -cap : capped`, clang gives the same results.
Pass stack addresses out of `observe` signatures: a callee's pointer to the caller's local differs between the two
builds' frames.

Fourth: the PC mouse layer, `src/win32/win_input.cpp` (`IN_Frame` with `IN_MouseMove` inlined,
`IN_RecenterMouse`, `IN_ShowSystemCursor`) and `CL_MouseEvent`, on a model desktop (`tests/differential/win32.py`):
one window, the cursor, the foreground window and ShowCursor's count; every user32 call is recorded with its
arguments, so both sides must make the same calls in the same order. With this the Store's whole mouse path is
reconstructed and matches (docs/store-build.md, Mouse input). Pitfalls met on the way, each a test bug, not a
reconstruction bug:
- make every random choice when the input is built, never in its setup: the setup runs before each side's call;
- observe a string argument as `s` and a callee's pointer to the caller's local not at all: the two builds' literals
  and frames are at different addresses;
- models do 32-bit arithmetic where Windows does (a cursor at the int limits wraps).

Reconstruct in the reference's original order: each function tagged `// <reference VA>  <file>:<line>` with the
Store VA once identified. Control flow follows the reference; where the Store build differs (13 years of patches,
the PC platform layer), the Store build is the truth.

## Xbox 360 references

Read, not executed: they supply names, types, line order, assert expressions and the original control flow. Unicorn
runs big-endian PowerPC, so tests against a reference are possible later, with a calling-convention bridge (clang has
no Xenon MSVC ABI). Add it only if the Store build can't answer a question the reference can.

## Engine task-group evidence

Before reconstructing ordinary task scheduling, `tools/gdk/task_evidence.py` verifies the pinned Store PE,
counts distinct static caller edges for the scheduling thunk family from the existing Ghidra graph, and emits
original x64 instructions for the primary unwind extent of `TaskGroup_Init`. The reconstruction job uploads
`iw5-original-task-evidence`. Static graph edges are candidates, not observed runtime calls; inspect chained
unwind extents, indirect calls and original state writes before authoring the C++ body. The report does not
change the GDK rejection boundary or qualify any function as `matches`.

`enhanced/qcommon/native_task_queue.h` is new, platform-neutral infrastructure, not a reconstructed Store function. It uses a single owner thread, 32 outstanding entries, explicit due ticks, non-reused IDs, separate work and completion dispatch, and queued cancellation. Its host tests run with ASan/UBSan. It is not wired into the original engine; the original task ABI and helper contracts must be recovered before integration. It does not implement GDK interfaces, account sign-in, or entitlement decisions.

The first faithful task-group candidate is `src/qcommon/taskgroup.cpp` with the observed x64 layout in
`include/qcommon/taskgroup.h`. The function preserves the original registry scan, full-registry fatal path,
slot stride, conditional original helper calls, cancellation, field writes, and count increment. The two
unidentified helpers remain original executable calls; differential fixtures model them and compare call order
and buffer/global writes. Do not mark this candidate `matches` until the differential CI result is available.
No task or platform authorization behavior is changed by this faithful candidate.

The subsequent task-group reconstruction reads the original Store disassembly for the reference-release and
record-reset helpers and nine adjacent task-manager operations: occupancy, whole-group and per-slot reset,
category counts, first-free allocation, opaque qword accessors, and category/selector predicates. The two
helpers now execute reconstructed code rather than mocked implementations in the TaskGroup_Init comparison.
The external cancellation API, fatal handler and virtual destructor are modeled. Store-only unknown symbols
retain address labels; no source-location or original symbol name is inferred. This faithful work does not
change platform authorization or expose GDK interfaces. Integration and matched status remain gated by CI.

The next faithful pass reconstructs the slot cancellation variants, record-link table and cancellation
state helpers, registry shutdown, allocation retry and async completion loop from Store instructions.
The completion fixture models original XAsync status and terminal callbacks, including pending, failure,
success, and a callback that changes the slot state. The original's authorization/provider logic remains
unchanged. The reconstructed task lifecycle is a prerequisite to integrating a native provider for
ordinary non-platform work; it is not itself an enhanced runtime redirect or proof of gameplay.

## Store player record and initialization candidates

The authored `include/gdk/gdk_player.h` and `src/gdk/gdk_player.cpp` preserve the original player record stride
and initialization, Store query submission, original failure paths and callback addresses. The neighboring
picture-result, privilege initialization/check, peer permission cache and user-event routines establish the
nested layouts. Unknown regions are explicitly opaque, including the region following the verified
0x40000-byte picture-result capacity; its purpose and the full record's field coverage are not claimed.
Names for recovered fields are descriptive rather than recovered PDB identifiers.

A `label` identification in records/names.tsv is an address-only executable label, not a claimed function
boundary. The hybrid linker's original-address slots preserve the original callback pointer in this case;
it is not an enhanced redirect or a new independently callable implementation. The Store provider and
entitlement decision remain original. These source candidates have not been promoted in the function
status ledger pending differential verification and generated status refresh.

The follow-up faithful pass implements the original readiness accessor, state predicate, terminal failure
callback/notification, and eleven-check status aggregator in `src/gdk/gdk_player.cpp` and
`src/online/online_readiness.cpp`. Their original x64 disassembly is the authority; in particular, the
notification has four arguments (the fourth is zero), even though the generated pseudocode omits it.
`tests/differential/test_online_readiness.py` covers original state and return values, ordered prerequisite
evaluation, flag aggregation, and terminal failure notification. All models live exclusively in the
emulator; no source is added under `enhanced/` and no redirect or entitlement provider behavior is changed.
The new functions remain candidates until a passing differential run establishes their status; generated
status and graph files have not been edited. The original positive-result callback and its downstream
package operations remain hybrid-linked, not reconstructed in this pass.

The next player-record pass adds faithful gamer-picture request submission and
completion from the original Store disassembly. The callback retains the
original unconditional fixed-size result request after the size API, even
when the latter reports an error. Differential fixtures cover allocation
failure, successful submission, negative HRESULT cleanup, and both result
statuses. These are ordinary profile-image functions, not changes to the
entitlement path. They remain candidates until the runner verifies them.

The sign-in pass reconstructs the original controller submission, existing-context
Store query retry and user-add result continuation. The original provider result
and failure handling are retained, including the original alternate-user path.
The original license-result processing and alternate submission remain linked to
the Store executable. New differential cases compare return values, global writes,
and observed provider calls. The fixtures are emulator-only; no runtime override
or entitlement policy is added. These candidates do not establish map entry.

The following original-source pass reconstructs the connection state processor
(630 original bytes), the original connection submission wrapper, and the
alternate user submission, terminal notification and real provider UI-resolution
continuations. All timeouts, original service decisions and cleanup paths are
retained. (P0009, which reset the request after a 0 from the submission, has
been withdrawn: a 0 is also what a signed-in player's submission returns, so it
stopped PLAY; docs/online.md, "What PLAY waits for".) These
new bodies are candidates until CI differential verification. No additional
live redirects are installed for these candidates.

Additional differential fixtures cover the previously untested player record
handle accessor, all 15 original privilege descriptor constants, initial
Store query submission, and player initialization. The bulk clear helper is
observed at its exact size with zeroed fixture fields. Provider return values
are varied only in the test harness to compare the original failure and
success continuations, not to implement a replacement service.

The Store completion entry at 1401A3F50 is a ten-byte leaf thunk, verified
against the pinned PE. Its authored forwarding body calls the original
1401A3FD0 with the same two arguments. The independent test compares the
forwarded arguments using an emulator-only observation hook. The existing
address-only label is retained for installed callbacks; the callable alias
is for faithful reconstruction and testing. The original result processor
remains hybrid-linked, and no new runtime redirect is installed. The entry
is shorter than the loader's fourteen-byte redirect requirement.

The original Store result consumer at 1401A3FD0 is reconstructed in
src/gdk/gdk_store_result.cpp from the pinned 273-byte function. It retrieves
the actual provider result, preserves both distinct original failure paths,
and retains the original installed-package registration, reset and enumeration
sequence on a genuinely active license. Only the observed license member is
typed; unconsumed bytes remain opaque. Differential fixtures observe the
original provider invocation and subsequent calls; the external calls are
modeled in the emulator only. The package enumeration callback is still
hybrid-linked. No runtime redirect, provider substitution, or entitlement
policy change is installed. This is a reconstruction candidate pending CI.

The original result consumer subsequently passed all 64 differential cases.
P0012 installs an identical function body in the enhanced build. Both builds
run the same differential fixtures, including both original failure paths;
no provider or entitlement policy is changed. Runtime parity must pass CI.
