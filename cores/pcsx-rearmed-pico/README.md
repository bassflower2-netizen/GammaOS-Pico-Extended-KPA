# PCSX-ReARMed PS1 port: CPU, GPU, SPU, HLE, SIO/cards, MDEC, data CD and ISO boot

The checked CI-green fallback is
[`fca4a0a57f5fd2b039249138bb0bbf89b38e36fb`](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/fca4a0a57f5fd2b039249138bb0bbf89b38e36fb).
[Extended run 47478013905](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47478013905)
passed the native host/ARM/QEMU file import/replay, owner/worker and state gates,
both-menu manual slot lifecycle, original cores, input sanitizers, both generated
themes and full firmware. The separate Neo workflow passed too. Its
[firmware artifact](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47478013905/artifacts/15914717801)
contains 42,615,777 bytes (SHA-256
`1fa0a3cddd30d13a88bca326a47fcf5ce5457be96b7bae08424a30923181490f`).
Preserve this fallback while automatic suspend/resume completes fresh CI.
No hardware/game compatibility result is implied.

## Production integration

### Automatic CD suspend/resume, separate from manual slots

Healthy CD **Exit Game** and long Power press now pause the worker, flush/check
the background writer, save all dirty raw cards and check that they are clean.
Only then does the frontend replace any temporary capture with the current
machine, write the existing checked `SUSPEND.PS1`, and publish a small checked
launch profile. The state still lives under the full media SHA and exact
CD/region/timing/card-mask directory. Automatic operation never writes a manual
`SLOT0.PS1`..`SLOT9.PS1` or recovery `EXPORT.PS1`.

The profile is `/saves/ps1/RESUME/<eight full path-SHA components>/PROFILE.DAT`.
Its 96-byte versioned/hashed record binds the exact canonical selected path and
bounded NTSC/PAL, Standard/Native and enabled-card values. It cannot authorize
new cards, choose an arbitrary state path or bypass the core's separate full
build/media/typed-state/card-image checks. Publication uses the existing checked
FAT copy-on-write replacement. Missing or invalid profile metadata uses the
ordinary cold menu. This path index is not the Classic filesystem screenshot
Suspend Point List; manual PS1 slots remain inside both in-game menus.

Common Resume on Power On / Resume on Game Open settings request restoration.
Holding B consumes the request and opens the cold menu for a fresh launch.
A valid profile opens saved cards with `card_create=0`, restores the separate
suspend state through the worker before any frontend guest frame, then releases
the imported temporary capture. Failed state validation/read parks the session
without running a fresh frame; exit/reopen to retry, or hold B at the next launch.
EXE launches retain their earlier non-state flow and never publish a PS1 marker.

Each completed shutdown stage is retained across retries. A failed card save
keeps the old temporary capture; failed state/profile writes keep the current
capture and ownership. No guest frames, reset or manual state changes are
allowed after automatic shutdown begins. Retry **Exit Game/Power off**, or use
explicit **Discard cards and exit/power off**. Discard must successfully tombstone
the automatic profile before closing; a failed invalidation stays admitted for
retry. Card images, suspend payload and manual files are not deleted by the
tombstone. Discard does not roll back card writes already completed. A failed
close keeps its completed profile stage and retries close
without another capture or pause of partially torn-down output. The boot resume
marker is published only after successful state/profile writes and checked
worker close; settings/writer flushes precede physical poweroff. Normal exit
saves the per-game profile without requesting an immediate boot back into it.

Strict UBSan frontend tests execute both-menu/Power paths, all sixteen restored
profiles, B-fresh/disabled/foreign requests, pre-frame load refusal, writer/card/
state/index/close failures, retry retention, discard invalidation and unchanged
manual-slot actions. Actual FAT16/32 tests exercise all profiles, selection and
hash binding, repaired-hash invalid fields, long/path bounds, short reads,
failed replacement preservation and checked tombstones. Required native worker
and real-machine suspend/reopen/replay gates remain enabled without timeout or
validation changes. Full ARM-QEMU/firmware results follow this commit's push.

Next executable step: inspect those new native/firmware results and fix the first
concrete failure; once green, start Saturn with a pinned/licensed core, bounded
caller-owned memory and a real host/ARM boot fixture before KPA worker/menu
integration. Keep PCE/Lynx/Neo Geo and original cores. Only after all agreed
systems are integrated, assemble the consolidated test candidate and recovery
instructions; hardware testing and flashing remain deferred.

### Manual CD snapshot slots in both PS1 menu variants

The PS1 menu now connects the checked worker storage/load operations to shared
IGM rows and the simple overlay. On a healthy CD session, choose **Capture
temporary snapshot**, **State slot** (1..10), then **Save snapshot to slot**.
Slots map to the existing `SLOT0.PS1`..`SLOT9.PS1` filenames; the frontend never
constructs paths or invokes a core on its own thread. Selection is local to the
launch and wraps in both directions. No other core's save-slot setting changes.

A capture is retained until explicit **Release temporary snapshot**, successful
reset, automatic suspend or close. Explicit Capture no longer drops an existing snapshot implicitly. Save
writes the captured point, and failed writes retain it for retry. Release frees
only that temporary capture; persisted slot files remain. To load a file, release
the temporary snapshot first, choose a slot, then **Load slot**. Dirty cards must
be saved explicitly first. Successful load retains a reusable snapshot and makes
enabled cards dirty through the existing checked restore. No card is silently
acknowledged, overwritten, discarded or reformatted by the menu.

Filesystem actions flush/check the existing card writer before dispatch. A busy
writer, retained capture, missing/incompatible state or I/O error keeps the game
and menu available. ENGINE/COLD or an unavailable session parks guest execution
for checked exit. Shutdown requests block manual state changes. EXE launches keep their prior
non-state rows and do not expose unsupported snapshot operations. The cold menu
and packaged SD guide explain the build/options/card-image requirement.

The shared row arrays now hold 16 entries and the simple list 14. The simple
panel shows a scrolling ten-row window plus a position indicator, keeping state
controls above its status/footer. Rendering reads frontend metadata only and
never dispatches worker commands from a cached-video callback. No new asset or
shared menu renderer change is required: both generated themes use the same
existing row contract, labels and ASCII glyphs.

Strict local UBSan tests execute actual button paths through both
menu variants: capture/save, blocked load, explicit release, successful load and
exit. Additional cases cover all slot bounds/wraps, pending writer, failed save,
missing/incompatible files, dirty cards, fatal load retention, poweroff refusal,
EXE row filtering, unchanged old lifecycle cases and bounded read-only painting.
The core import/restore gates remain unchanged; parent 31a314d's host/ARM/native
jobs already prove real FAT16/32 import and SD load/replay. Its full firmware
run is tracked below before selecting a newer green fallback.

Automatic suspend/resume is connected above. The following ABI/device sections
record earlier integration stages; their historical limitations are superseded
by the current production sections and remaining-work list.

### Checked PS1 file loading after reopen/reset, ABI 8

`ps1_worker_snapshot_load(slot)` and `ps1_worker_snapshot_resume()` now execute
the complete fixed-path read/import/restore sequence on the same reusable worker,
owned arena and exclusive admission as frames. The first selects manual slots
0..9; the second selects only the separate `SUSPEND.PS1` file. No caller path or
recovery-archive name can redirect a load. An existing leased capture returns
BUSY, invalid slots reject before callbacks and dirty live cards reject before
filesystem reads. Missing, truncated, oversized or partially read files never
reach the machine. The session checks the full envelope again before import.
SD reads use bounded 32 KiB intervals and the existing output-free watchdog
heartbeat, with both session/worker reentry guards held throughout.
Cold open drains the HLE bootstrap's queued complete GPU commands through the
normal parked renderer before publishing the session. The explicit-present
gate remains off, so this emits no frontend AV or guest frame. Import and
restore retain their existing quiescent-GPU checks. This fixes the immediate
reopened-import BUSY result observed in runs
[47475857534](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47475857534)
and [47476281407](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47476281407);
the success/rejection/replay assertions remain enabled.

ABI 8 appends `snapshot_import` (72-byte ARM32 table). It verifies the actual
object/source build, complete-media identity, exact launch options, header/body
SHA-256 and every typed version-10 section. Recomputed public hashes and CRCs
alone do not bypass native Config/event/cache/device validation. The coordinator
also checks saved/live region and clock, the generated HLE ROM, CD geometry and
ID/label, and the enabled card bindings. It copies into separate owned record
staging and replaces only the private session identity, CD selection generation,
FAT geometry CRC and card revision counters, then rechecks the candidate. Live CPU, RAM, devices,
cards, revisions, AV and media stay untouched throughout import.

Enabled cards must be clean and their complete raw images must exactly match
the saved record. This intentionally refuses an older state that would replace
different card data; a slot mask alone is insufficient. Saved/live exhausted
revisions reject. Import rebases counters to the admitted clean live card, so a
file cannot select an arbitrary future acknowledgement revision. Existing
restore then advances those live counters before marking cards dirty; old save
acknowledgements cannot clear the restored revision. Loading never writes or
acknowledges a card. Save cards explicitly
before reopening a state that includes the same card images.

Only a fully checked rebound candidate receives the private capture SHA guard
and a used-length publication. The existing checked restore then applies it;
its COLD/failed-cleanup ownership rules remain in force. A rejected file leaves
the healthy machine available and never replaces an existing capture. Staging
may change after successful initial preflight; the persisted source is immutable.
Successful load retains a reusable trusted capture and invalidates the firmware
video cache. The frontend hooks are described above.
Current snapshot support remains the HLE-booted CD path; EXE launching stays
available but does not gain snapshots in this stage.

Header/linker/builder/loader/SD packager require ABI 8 and reject ABIs 4/5/6/7.
Format-1 envelope layout stays fixed, but its ABI and build fields must match;
this does not promise old-build state compatibility. All prior checks, original
FAT fixture sizes and timeouts remain. A separate 120-second import gate on
host, ARM-Linux and the exact native overlay tests PAL/NTSC, card-disabled and
two-card reopen, ISO/CUE equivalence, repaired-hash typed/geometry rejection,
dirty/different cards and exact RAM/pixel/PCM replay without import/restore I/O.
Native owner/worker FAT16/32 gates additionally load manual and suspend files
after reset and preserve the machine on missing/read/size failures.

The manual save/load/drop and separate automatic suspend/resume connection with
clean card persistence and failure retention are implemented above. Saturn is
next after fresh CI. Hardware tests remain deferred
until all agreed systems and the consolidated recovery package are complete.

### Separate manual-slot and suspend storage through the firmware worker (ABI 7 stage)

`ps1_worker_snapshot_save(slot)` and `ps1_worker_snapshot_suspend()` now dispatch
storage of an existing trusted capture on the same reusable worker and owned
session as recovery export. Manual slots are exactly 0 through 9, named
`SLOT0.PS1` through `SLOT9.PS1`. Suspend uses only `SUSPEND.PS1`. The fixed root
`/saves/ps1/EXPORT.PS1` remains a separate explicit recovery destination.

The two new storage operations use a per-media and per-profile directory under
`/saves/ps1`. All 32 media SHA-256 bytes are encoded as eight uppercase eight-digit
hex directory components, followed by `P<cd><region><fractional><card-mask>`.
Every component is 8.3-safe; the complete directory is 88 bytes. No user filename,
FAT placement, abbreviated hash or unvalidated caller path selects a destination.
Identical-content ISO/CUE aliases share a namespace; CD/EXE, clock/region and
enabled card profiles stay distinct. The envelope retains the full build identity
even though a new explicit save may replace an older build's file in its slot.

All three destinations reuse the checked ABI-7 core copy, disjoint owned staging,
header/body/profile verification and synchronized mkdir/whole-file writer. An
out-of-range slot is rejected before identity/core/writer callbacks. Reentry stays
BUSY, and I/O failure retains the capture, dirty cards and exclusive admission for
retry. These operations do not capture again, advance a frame, acknowledge cards,
drop a snapshot or close the machine. Core ABI, prior checks and all timeouts are
unchanged. This is the save side only: no poweroff hook, automatic resume,
external-file load or incomplete menu flow is exposed.

Strict session/worker regressions cover all ten names, invalid/max-uint slots,
reentry, failure retention and capture invalidation after reset/drop. Native
owner/worker gates use real FAT16/32 storage for slots 0 and 9, separate suspend
and recovery, independent full-file framing/hash checks and distinct allocated
chains. A deliberately partial manual overwrite must preserve the complete old
slot, then succeed on retry without changing capture metadata, AV or dirty cards.
Only test-owned files are removed between cases to retain the original 16 MiB
fixture; production never deletes these saves automatically.

That save-only stage required the reopened-media/card-image/revision coordinator
now implemented above. Filename and public SHA checks alone remain insufficient
to authorize a reopen or promise cross-build compatibility.

### Checked framed recovery export through the real SD writer, ABI 7

`ps1_worker_snapshot_export()` now routes an explicit export of the still-leased
trusted capture through the owned firmware session. The core first verifies its
private captured-record SHA-256 and the existing typed snapshot coordinator's
nonmutating check. Only then can it copy into a disjoint caller buffer. Bad
length/alias/integrity requests leave both destination and published length
untouched. No guest execution, AV or disk callback occurs inside this core copy.
The private generation-bound snapshot and restore capability remain unchanged.

`ps1_state_file.c` defines a pointer-free format-1 envelope with a 256-byte
explicit little-endian header: PS1STATE magic, exact total/payload lengths,
core ABI, CD/region/fractional/card-slot options, build and complete-media
identities, payload SHA-256, header SHA-256 and 80 zero reserved bytes. The header
hash uses its own zeroed field. Exactly the used capture bytes follow; unused
capture capacity is never written. Header, profile, size, reserved fields and
both digests are checked again by the session before any writer callback.
Neither public SHA nor framing authorizes arbitrary external state restoration.
The inner record still contains the original per-open backend binding.

A separate aligned export staging span is partitioned from the existing 256 MiB
owned arena, with overflow and overlap preflight and no fallback allocation.
The session retains the synchronized host callbacks and writes only
`/saves/ps1/EXPORT.PS1`, using checked mkdir/whole-file replacement on the worker.
This explicit recovery archive is separate from the manual/suspend destinations
above and future automatic suspend/resume hooks. Export does not acknowledge, save or discard dirty memory
cards, advance frames, drop the capture or release admission. I/O failure leaves
the capture and dirty cards available for retry. A malformed core-produced
frame is rejected before any filesystem callback and parks the session for close.
The menu does not expose an incomplete load/export workflow; no external import
or reopened-media load is added by this stage.

The appended `snapshot_export` function requires ABI 7 (68-byte ARM32 table).
Header/linker, builder, exact loader, SD packager and package/native tests agree;
ABI 4/5/6 rejection is retained. The build identity includes the shared framing
sources. Firmware and native host link the same framing/portable AVB SHA adapter;
the native host still contains no PS1 engine. All earlier core/menu gates and
30/60/90/120-second limits remain unchanged.

Local strict/UBSan tests check an independent Python header/body SHA/LE vector,
every header byte, payload/profile/size/alias failures and unchanged outputs.
Session tests cover staging, malformed frames, writer failure/retry, capture and
dirty-card retention, and reentry. Native regressions export the actual guarded
record, reject CRC-repaired tampering without output, then use real FAT16/32
owner/worker export, a deliberately partial data write, full old-file digest
preservation and a successful retry without AV or memory-card acknowledgement.

Next: verify native and full firmware CI, then implement the separate validated
reopened-media/card-image/revision rebind and external record preflight before
exposing loadable manual slots and separate suspend/resume. The recovery envelope
is not a promise of cross-build or cross-session compatibility. Saturn follows.

### Checked captured extent and firmware metadata

The firmware session now consumes the actual used length returned by a successful
core snapshot capture. Zero or a value larger than the reserved capture capacity
returns ENGINE and triggers checked drop of the incomplete capture. A failed
drop parks the session while retaining ownership until checked close. A valid
capture records its nonzero bounded extent; a second capture remains BUSY and
does not erase the first one. Restore requires that firmware-owned capture.

`ps1_session_snapshot_info` and the reusable worker command return a pointer-free
format-1 descriptor containing used bytes, reserved capacity and the checked
actual build/media/launch identity. Query performs no disk access, allocation,
AV callback, frame or restore; output publishes only on success. Shared metadata
output preflight excludes the overlay, arena, session/volume and retained
callback contexts. The caller owns its output until Done. No record pointer or
buffer view escapes. Successful drop/reset/close clears the extent; a rejected
dirty reset retains it. Restore cold/engine failures make it unavailable.
That metadata stage retained core ABI 6; the checked export stage above now
requires ABI 7.

Local strict tests cover zero/over-capacity/max-uint published lengths, checked
drop/retry and failed-drop ownership retention, unchanged failure output,
metadata/identity dispatch, capture/reset/drop lifetime, guarded stack/reentry,
video and real KPA pacing. Native owner/worker tests on both FAT16/32 compare the
real sub-capacity extent with the active launch identity, reject arena/volume
aliases without I/O and demand invalidation after successful reset. Every old
capture/restore, card, native, input/menu and packaging gate/timeout remains.

This descriptor supplies a bounded capture extent for the next persistence
stage; it is not a serialized save format or a check of arbitrary record bytes.
Next: verify new native jobs, then add checked record export/framing plus the
separate reopened-media rebind coordinator and card image/revision binding
before exposing PS1 manual files and separate suspend/resume. Saturn follows.

### Firmware-owned launch identity, ABI 6

The loaded core now exports `identity`, a read-only query for the actual
production object/source build digest, complete media-content/TOC digest,
EXE/CD mode, region, fractional clock and enabled card-slot mask. The 88-byte
format-1 structure has fixed-width fields and no pointers, FAT placement, path,
or session generation. It can be compared across an identical reopen; the
private generation-bound snapshot identity and trusted-record SHA-256 capability
remain unchanged. This metadata is not permission to restore an external file.
Card-slot masks do not identify card image contents or revision history.

The firmware session obtains this identity after open and verifies its format,
nonzero digests and exact launch options before publishing an active machine.
A failed identity admission follows the existing checked cleanup/retained-owner
path. The session checks for drift before snapshot capture/restore and after a
successful cold reset. Drift returns CHANGED, parks frames and retains ownership
until successful close. Query outputs publish only on success and must exclude
the core overlay, arena, session metadata, volume and retained callback contexts.
The reusable worker dispatches this query on its existing guarded stack; the
caller's output stays live until Done, and all callback reentry remains BUSY.
The query performs no media read, guest frame, allocation, writer call or AV.

This is ABI 6: the ARM32 export table is now 64 bytes, with an appended checked
identity function. The blob header/linker, native builder, exact firmware loader,
SD packager and generated package/native regressions agree on version 6. The
previous ABI 4 rejection is retained and ABI 5 is explicitly rejected as well.
The existing package basename, original cores and every previous test/timeout
remain unchanged. Local strict session, guarded-worker/pacing/video and actual
FAT16/32 package checks pass. Native CI also exercises the real query across
EXE/ISO/CUE and PAL/NTSC, repeated reopen, ISO/CUE equivalence, no-I/O publication,
lease alias rejection and the actual owner/worker path. Those paths compare
identity against the actual launch options for both a card-disabled EXE and a
CD launch with both card slots enabled; both queries must perform no I/O.

Next: verify all native and full firmware jobs, then implement the separately
validated reopened-media state/rebind coordinator using this real launch
identity, explicit card image/revision binding and mutation preflight. Only then
expose PS1 manual files and separate automatic suspend/resume persistence.
Saturn and the consolidated software candidate/download/recovery guide follow.

### Linear whole-source reads on real FAT chains

The complete-content hash is now backed by a private, persistent FAT cluster
cursor. The shared `fat_read` API starts at a file's first cluster on every call;
using it with increasing 4 KiB offsets rescanned an ever longer prefix. A new
real 8 MiB regression reproduced 69,327 block calls on FAT16 before this fix.
The hasher now validates/advances a cached chain cursor and rebases a private
file descriptor for each bounded read. Each call walks only its own window;
FAT16/FAT32 links and exFAT chained/contiguous geometry are interpreted without
changing the shared FAT ABI, volume descriptor, original source or other cores.
Bad/short chains and immediate self-loops fail without publishing a digest.
Reads, hashes and synchronous watchdog heartbeats keep their 4 KiB bounds.

The FAT16/FAT32 UBSan regression now checks exact independent SHA-256 vectors
for an 8 MiB source, a deterministic block-call budget, 512-byte and 16 KiB
clusters, fragmentation across read windows, and truncated/self-loop failure
publication. The 512-byte-cluster cases drop to 4,240 FAT16 and 4,368 FAT32 block
calls with the same digest. This is a linear traversal bound, not an on-device
throughput measurement. Existing reset, owner, worker, mode, menu and package
checks stay enabled. External state persistence is still the next integration:
validate a reopened-media state/rebind coordinator with explicit region/card/
build identity before manual slots and separate suspend/resume; then Saturn.

### Complete media content identity and checked reset

`blob_media.c` now computes a versioned SHA-256 identity before machine/card
preparation. EXE identity covers its exact validated header and complete text.
CD identity covers the normalized numeric TOC (tracks, modes, source mapping,
sector widths/counts, stored/virtual gaps) and **every byte of every selected
source file**, including audio tracks and unused prefixes. Explicit little-endian
serialization excludes host pointers, FAT placement, filenames, CUE comments
and structure padding. Equivalent cooked single-track ISO/CUE selections share
an identity. Path relocation with identical content/layout does not change it.
The sum of complete source sizes is limited to 1 GiB before bulk reading;
unusual selections with excessive skipped prefixes/repeated large sources may
therefore reject. Reads stream through a 4096-byte worker-stack buffer, without
allocation or writes. Outputs publish only on success. Media must remain stable
and readonly throughout the operation and open session.

Cold open stores that digest privately and folds it into the existing per-open
snapshot binding. The session generation fence remains: this does **not** make
old capsules usable after close/reopen. Reset still refuses dirty cards before
any I/O, then performs its existing checked cold close. Before preparing the
replacement machine or cards it recomputes and compares the complete identity.
Changed bytes or TOC return `PS1_BLOB_CHANGED`; read failure returns IO during
reopen. The old machine/capsule is already invalidated, not resumable. Firmware
retains ownership until close, and the menu offers recovery rather than guest
frames after this failure. A normal reopen with identical bytes/layout remains
valid even when FAT descriptors differ. Initial invalid-media failures keep the
existing ENGINE classification. ABI 6 retains this reset/snapshot contract and
appends the read-only firmware identity query described above.

Long reads issue an output-free zero-length stdout callback after each chunk.
The KPA host services its watchdog on these synchronous heartbeats, still on
the owned worker; callback reentry remains BUSY. No framebuffer/core view is
retained and no guest frame or audio is executed by fingerprinting. A callback
or partial read failure publishes no digest. This can add startup/reset I/O for
large discs; a cancellable loading display remains a later frontend improvement.

The local FAT16/32 identity regression covers independent Python SHA-256
serialization vectors, ISO/CUE equivalence, CUE metadata/path/FAT relocation,
EXE/data/audio tail changes, virtual-gap changes, heartbeat cancellation and
read failures with unchanged output. Existing host/ARM/native overlay reset
profiles now also change real selected EXE/CD bytes and CUE geometry, require
CHANGED plus closed CPU/capsules/no AV or automatic writes, and allow a fresh
same-content rebind. The old dirty-card, successful-reset replay, failed body
load, failed card reload and worker/owner gates/timeouts remain in place. The
body-read fault injector specifically targets guest loading after its first
text block, keeping the newly added read-only hash pass independent. Native
worker tests also require actual watchdog heartbeats.

This is the content/admission foundation for persistence, not an external state
loader. Next: verify all native and firmware jobs, then add a separately framed,
validated reopened-media state/rebind coordinator with explicit region/card/build
identity and mutation preflight before exposing manual slots and separate
suspend/resume files. Keep trusted same-open snapshots and all old cores intact.
Saturn and the consolidated software candidate/download/recovery guide follow.


### Current frontend and SD integration

The complete firmware and native profiles passed at the fallback above, but
the old native harness installed its image under a private `pcsx-pico.blob`
alias, separately from the SD builder's `pcsx-rearmed-pico.blob`. That masked a
real integration mismatch: the delivered image was not at `CORE_PATH_PS1`, so
the firmware boot check and launcher could not find the packaged PS1 core.

The shared firmware path is now `/cores/pcsx-rearmed-pico.blob`, matching the SD
builder and final-byte comparison. A new FAT16/32 test takes the actual file
emitted by `build_sdcard.py`, preserves its basename and checks it through
production `ps1_core_check`. An incompatible old-name decoy must stay ignored;
old ABI images at the delivered name must still reject. The regression fails
against the old loader path and passes after this correction.

The actual native ARM-QEMU harness now also packages its exact overlay through
the production builder and installs the emitted basename on its synthetic FAT
card without renaming. All existing loader, frame, snapshot, reset, owner and
256 KiB worker profiles/timeouts remain in place. This connects the delivered
SD path to real native execution instead of proving packaging and loading only
in isolation. The core stays on ABI 5; no old-name fallback is searched.

KPA now scans direct unarchived EXE, ISO and CUE children of `/roms/ps1` and
launches the PS1 worker from **both** `gba_driver.c` dispatch sites. BIN track
files are reached by their CUE; archives, CHD and game subdirectories are not
listed. The scanner preserves all previous console numbers and appends PS1 as
13. `ps1_cart_path` resolves cluster/size/exFAT flags against the canonical
directory, rejects ambiguous or changed entries, reopens and checks the result,
and publishes the full filename only on success. A truncated 127-byte display
name is never used as the executable/disc path. CDs stream from FAT rather than
entering the legacy ROM buffer. Native media/content checks still apply.

Both Current and Classic expose the system, with a digital Controls layout,
original procedural console silhouette/text resources and a shared prelaunch
screen. Choose NTSC/PAL and Standard/Native fractional timing before Start.
Each card independently offers Off, Use saved, or explicit **New (overwrite on
save)**. An existing file defaults to Use saved; a missing/unreadable file never
authorizes formatting. The worker validates existing raw 128 KiB cards before
CPU boot. New creates a dirty RAM card; **Save cards** and automatic CD exit/poweroff write/replace
`/saves/ps1/CARD1.MCD` or `CARD2.MCD`. Both images are shared across games, as
physical memory cards would be; choose the appropriate saved images yourself.
No card, game ROM or real BIOS is bundled. HLE boot remains experimental.

All frame, pause/present, reset, memory-card, snapshot and close commands use
`ps1_worker_*`. The frontend runs on the existing launcher thread; interpreter
work retains the reusable, separately guarded 256 KiB worker slot. Paused menus
present the cached image without guest frames. Overlay paint callbacks read
cached frontend metadata and never reenter the worker. Dirty/failed close
keeps the session admitted and offers save/retry or explicit discard. Pending
background card writes block both card saving and ownership release even when
explicit discard is requested. Partial
cleanup failures cannot resume guest execution. Input/overlay teardown occurs
before successful close releases ownership, including power-off. A failed
start with a retained lease enters recovery instead of returning to another core.

CD games expose checked manual slots and separate automatic suspend/resume as
described above. EXE games hide state rows. Classic's filesystem screenshot
Suspend Point List remains hidden for PS1; both in-game menus expose its slots.

The full workflow fetches this run's exact QEMU-tested PS1 blob, packages it as
`/cores/pcsx-rearmed-pico.blob`, verifies it byte for byte and includes GPL,
embedded font and zlib notices plus the pinned source inventory. The SD builder
checks exact ABI 8/load/entry/span before replacing any output. Firmware object
checks cover both new path/session files. Actual pack decoding checks Neo Geo
and PS1 resources in both generated themes; the raw Current pack retains its
16 MiB limit. Existing native/ARM/host, original-core and Neo checks remain.

`test_frontend.sh` adds production lifecycle tests with deterministic service
failures, real FAT16/32 scanner/selected-path tests (including 199-byte filenames,
wrong identities, short outputs, archived media, canonical paths and old-core
rosters), and SD ABI/output-preservation checks. `pico_input_test.sh` retains
ASan/UBSan and adds PS1 face/shoulder/direction/map-namespace checks. Local
frontend/worker tests use strict warnings and UBSan; the unchanged input ASan
runner may require CI when the local executor uses ptrace. Actual native ARM,
full firmware, generated asset and final ZIP results follow this commit's push.


The engine remains [libretro/pcsx_rearmed](https://github.com/libretro/pcsx_rearmed/tree/921faa093e588c892d702b96419af2196f3d08dc)
revision `921faa093e588c892d702b96419af2196f3d08dc`, with its GPL-2.0-or-later
license and per-file notices. `upstream.json` now verifies 83 source/header/license
files, preserving all previous 78 hashes. The actual gpulib command/VRAM/output
implementation, P.E.Op.S. software rasterizer and core GPU timing glue join the
existing real CPU/GTE/MMIO/timer/IRQ/DMA/SPU. The actual pinned `psxbios.c` and its
Shinonome font now supply BIOS HLE services, generated kernel trampolines and
boot defaults. GPU, SPU and BIOS services have no test backend replacements.
The actual pinned `pad.c` and adapted `sio.c` now supply digital controller
serial transport, timed IRQs and two raw memory cards. The pinned MDEC decoder
now supplies actual IDCT, YUV/RGB conversion, MMIO and DMA0/1. The native runtime
now owns configuration, real frame notices and diagnostics. Only forbidden
real-BIOS bypass/desktop cleanup providers remain test-only; reaching either
aborts the runtime probe. The actual
CD controller, FIFO, timed IRQs and DMA3 now use synchronous FAT sector access.

`pcsx_pico_gpu_open` binds real command FIFO, VRAM read/write, DMA-chain,
status, VBlank and freeze callbacks to a caller-owned VRAM workspace. The pinned
mapping is 2097152 bytes plus its 4096-byte front guard, aligned to 64 bytes.
This includes gpulib's overdraw/overscan guard, not additional emulated VRAM.
Both host and native builds use the same supplied mapping callback, with no
GPU heap allocation, OS mapping or rendering thread. The rasterizer keeps the
upstream-required `-fno-strict-aliasing` setting; other checks are unchanged.

Video delivery is synchronous through `pcsx_pico_video_fn`. The checked view
contains native PS1 16/24-bit pixels, source stride/available bytes, placement
and output dimensions. A null pixel pointer represents blanking. Invalid
bounds, format or source pointers are rejected before delivery. The consumer
must copy/consume the view before returning; this does not yet convert it to
the KPA display format. Default positioning is at the output origin. The driver
primes gpulib's display intersection after installing the real frame counters,
so repeated writes at display origin zero are not lost on later frames.

GPU close cancels channel-2 DMA and its pending callback/completion flag while
preserving other DMA flags. It finishes partial command/VRAM bookkeeping before
unmapping, detaches backend pointers and permits clean reuse of the workspace.
GPU and SPU reject overlapping workspaces and cross-device callback reentry.
Cold CPU/clock reset requires both devices closed; deadline restoration allows
already restored devices but rejects their active output/transition callbacks.
These are single-owner APIs requiring a parked, exclusively owned interpreter;
The KPA session below supplies common overlay admission; the reusable worker
and hardware output bridge now provide the next frontend boundary.

The existing SPU binding uses a caller-owned 16-byte aligned workspace and a
synchronous signed 16-bit stereo sink at 44100 Hz. All seven allocations in the
pinned non-threaded init are preflighted and redirected to fixed arena slots.
Call `pcsx_pico_spu_bytes` for the actual build's requirement. Closing clears
pending sound/DMA4 work and preserves unrelated DMA state. No OS audio driver,
sound/render worker, semaphore or dynarec is enabled. CPU memory now uses the
separate caller-owned arena contract below; remaining host I/O/state imports
are still explicit in native inventory.

## Startup, tests and native inventory

The production FAT EXE loader and cold CPU/timer startup are retained. The
payload must load successfully before a new CPU/clock context is published.
A short body read clears its load range; discard that incomplete image instead
of resuming an old RAM image. The low-level EXE loader can preserve an already
initialized clock. Real timer/IRQ masking, acknowledge/RFE, one-shot/repeat,
NTSC/PAL/fractional timing and relative/overdue/wrapping deadline restoration
remain covered. This is not a full machine state-file parser.

The Extended workflow requires host execution, ARM Linux soft-float execution
in QEMU and freestanding ARMv7 soft-float production inventory before firmware
packaging. The inventory now requires 197 actual CPU/GPU/SPU/DMA/timer/HLE/SIO/card/MDEC/CD/CUE/ISO/inflater/CRC exports,
rejects unresolved graphics/sound callbacks and leaked test providers, and lists
all remaining imports. Separate `gpu-imports.txt` and `spu-imports.txt` checks
reject device heap/OS-map bypasses and require the SPU arena allocator hooks.
Separate `bios-imports.txt`, `font-imports.txt`, `io-imports.txt` and
`mdec-imports.txt` and `cd-imports.txt` require the real HLE font, SIO/card,
decoder and CD bindings and reject heap, OS mapping and desktop file bypasses
in those paths. The artifact is still a
relocatable inventory, not a runnable/flashable overlay.

All original MIPS arithmetic/load/store/branch-delay, timer exception, FAT16/32
loader bounds, short-read, private LK integer-header and mode tests are retained.
The sound regression still checks original ADPCM through DMA4, SPU RAM IRQ,
ordering-table DMA6, stereo volume differences, trusted internal state replay,
workspace guards, callback reentry, clock wrap and clean reuse.

The new original `VIDEO.EXE` fixture is generated in C and written by the real
FAT writer. The actual MIPS interpreter programs the actual GPU and SPU through
MMIO, then waits in a branch loop. Real VBlank/event scheduling produces a
rendered 320x240 view and nonzero stereo samples together. Pixel checks cover
red fill, a green rectangle and blue triangle. Further checks submit a cyan
rectangle through real linked-list DMA2, exercise drawing-area clipping,
VRAM upload/readback and a raw 16-bit textured sprite, then verify native 24-bit
bytes. Trusted GPU registers plus a VRAM copy must restore the whole prior view
exactly. No ROM, BIOS, texture asset or recorded audio is supplied.

Lifecycle checks reject short/misaligned/wrapping or CPU/SPU-overlapping VRAM,
verify reciprocal overlap protection, prevent GPU/SPU/CPU-reset reentry from
video callbacks, close during a partial image upload with pending DMA, retain
unrelated DMA flags and reopen with cleared VRAM. Raster timing tests now use
both actual graphics and sound backends, including unchanged display origin
across successive frames.

Local strict host runtime and loader tests pass on FAT16 and FAT32, with real
pixels, 24-bit views, GPU state replay and simultaneous nonzero audio. A separate
production-only link resolves every required device binding and contains no
probe providers or device heap/OS-map bypasses. Source hashes, shell/Python/
workflow syntax and file modes are checked. Actual ARM/native/full firmware
results for this change are pending its push; the full green fallback is above.

## BIOS HLE cold lifecycle

`pcsx_pico_bios_prepare` now cold-resets the parked interpreter, RAM/ROM and
clock domain, rebuilds previously isolated RAM write mappings, selects HLE explicitly and calls the real `psxBiosInit`. It
requires closed GPU/SPU/SIO and a disjoint, 16-byte aligned 64 KiB scratch arena.
Short, misaligned, wrapping, invalid-region and CPU/mapper-overlapping scratch
is rejected before mutation. The actual HLE fills RAM dispatch/trap tables and
generates its emulated ROM metadata in memory; no BIOS file is opened.

Only the pinned HLE source redirects `uncompress` to the new font-only bridge.
It uses the repository's existing zlib 1.2.3 inflater with `MY_ZCALLOC`, supplies
a bounded bump allocator and checks stream completion, checksum, consumed
input and the two exact ROM output ranges. There is no font heap fallback.
Preparation succeeds only after both fonts inflate; all paths release the
scratch lease. The scratch can subsequently become a device workspace. This
is an immutable-font decoder, not a newly exposed media/archive parser. The
source closure and native artifact preserve the Shinonome 14-dot font notice
(Yasuyuki Furukawa public-domain original, /efont/ maintenance, Wei Mingzhi
conversion), upstream PCSX license and repository zlib license. These fonts
are free source assets, not extracted commercial BIOS data.

Startup order is now: call `pcsx_pico_memory_open` with a checked CPU arena;
prepare HLE; open actual SPU and
GPU; call `pcsx_pico_bios_boot_state`; load the selected EXE with
`pcsx_pico_load_exe`; then run the interpreter. Boot-state setup uses the
actual GPU/SPU callbacks. Loading the EXE afterward preserves HLE RAM tables
and gives the EXE its own PC/GP/SP. Cold `pcsx_pico_boot_exe` remains available
for BIOS-free programs when the HLE lifecycle is closed. To close HLE, park
the CPU and close SIO/GPU/SPU first; repeated startup and output reentry reject.
The API requires one owner and makes no concurrent/thread-safety claim.

A cold prepare is destructive. Invalid arguments preserve machine state,
but an engine failure requires a new cold prepare, not continuation of old
RAM. The existing EXE loader's body-read failure contract is unchanged.

The original generated `HLE.EXE` executes real MIPS JAL calls through A0/B0
trampolines, not direct test calls to C service functions. It verifies
`strlen`, `memcpy`, emulated `InitHeap`/`malloc`/`free` reuse, `memset`, event
open/enable/deliver/test/consume/close and GPU status/command services. Tests
run for NTSC and PAL/fractional timing on FAT16 and FAT32, with cache on/off.
They verify generated font/ROM data, scratch guards and release, invalid
workspace rejection, restoration of an isolated write LUT, startup ordering,
close and repeat initialization. The BIOS-free cold entry also restores the
write LUT after a successful EXE read. All
previous real CPU/timer/GPU/SPU/state replay fixtures remain in the same suite.
Local strict host execution passes; actual ARM QEMU/native/full firmware
results for this change are established by the push workflow.

The first HLE push `2af2ee1` passed the actual ARM Linux QEMU suite and Geolith
native tests in [run 46897981405](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/46897981405).
Its bare-metal job exposed a concrete CRC declaration conflict: newlib's
`uint32_t` is `unsigned long`, while the repository zlib header declares
`crc32` with `uInt` (`unsigned int`). The PS1-local `pcsx_crc32.c` now includes
the unchanged LK CRC algorithm under an internal name and explicitly converts
at the zlib API boundary. Shared LK CRC/integer headers and existing cores are
unchanged. Known-vector and incremental CRC checks join the existing HLE
regression. The complete follow-up run above passed native/ARM QEMU and firmware
packaging, and is now the checked green fallback.

## Digital controllers and raw memory cards

`pcsx_pico_io_open` binds the actual SIO and pad engines to two digital-pad
snapshots and the engine's fixed two 128 KiB card arrays. `pcsx_pico_pad_set`
accepts native PS1 active-high button bits and connection state; the real pad
engine generates the serial ID, header and active-low button bytes. Multitap,
analog mode, rumble and lightguns are not exposed by this frontend.

`prepare_sio.py` first checks the pinned SIO source hash and unique adaptation
anchors, then excludes only desktop card file/conversion/UI helpers. The
actual serial command, byte response and IRQ/event code is retained. The
adaptation rejects sectors outside 0..1023 before indexing card RAM, validates
write XOR checksums before committing, and resets all private partial-transfer
state on cold open. Bad writes return the failure byte and do not dirty RAM.
The card providers never call desktop stdio, stat or allocate memory.

Open takes explicit enabled slots and exact-size raw images; a NULL image for
an enabled slot explicitly creates the standard empty card format in RAM.
Never substitute NULL for a failed SD read. Serial/HLE writes mark a revision
dirty, without disk I/O in the emulation path. Copy a card into disjoint caller
storage with `pcsx_pico_card_copy`, persist that snapshot, then acknowledge its
revision only on success. A stale acknowledgement cannot clear newer writes.
A failed save keeps the dirty card available for retry. Normal close rejects
unsaved changes; explicit discard is reserved for cancellation/error teardown.
Close cancels the SIO event and acknowledges only its IRQ, recalculating the
CPU interrupt cause while preserving unrelated interrupt flags. Cold CPU,
clock and HLE resets require the SIO lifecycle closed.

The production `emu/ps1/ps1_cards.c` helper reads and writes exact 128 KiB raw
images at `/saves/ps1/CARD1.MCD` and `CARD2.MCD` through the real FAT reader and
writer. It performs no automatic format on a missing, malformed or unreadable
file. Size rejection preserves the caller buffer; a short body read clears it
for discard. Whole-file writes inherit the FAT writer's existing allocation/
replacement contract, not a new power-loss atomicity guarantee. The helper is
compiled into the KPA firmware alongside the existing EXE loader, and checked
against LK's private integer header. Its launcher/overlay caller follows later.

The original generated `SERIAL.EXE` performs real MIPS MMIO transfers and waits
across real SIO event deadlines. Tests poll both digital ports and a disconnect,
write/read both cards including sector 1023, reject an out-of-range address and
bad checksum, preserve dirty revisions on save failure and stale completion,
round-trip exact images through FAT16/32, reject malformed/short card reads,
and reopen during a partial poll without stuck input or stale IRQ state. The
actual GPU/SPU remain active while the serial program advances frame time.
The native inventory checks the real providers and rejects SIO/card heap or
desktop file imports. `SaveFuncs` now uses the bounded native transport below;
no external serial/pad state-file compatibility is claimed yet.

Local strict host and standalone loader regressions pass; ARM Linux QEMU,
bare-metal inventory and complete KPA packaging remain enforced by the push
workflow. All prior CPU/HLE/GPU/SPU and Neo Geo/PCE/Lynx checks are retained.

## MDEC and DMA0/1 integration

`prepare_mdec.py` verifies the pinned `mdec.c` hash and each adaptation anchor.
The actual quantization, run-length decode, AAN IDCT, colour conversion and DMA
engine are retained. The source closure adds only that one pinned file. There
are no substitute MDEC test providers, host codec calls or decoder heap/OS
mapping imports. Cold CPU/clock/HLE startup resets the actual decoder and its
DMA0/1 registers, avoiding state inherited from a previous emulated machine.

The native adaptation validates DMA word counts before signed/byte conversion,
keeps both input and output inside the mapped 2 MiB RAM window, and checks a
whole requested set of macroblocks before writing output. Every RLE fetch is
also bounded. Encoded input/output overlap, truncated input, zero/oversized
transfers and undersized quantization uploads abort without producing a new
image. The pinned engine's full two-table upload requires 128 bytes; this
stage does not add a separate 64-byte quantization-table mode or a new custom
cosine-table implementation. General game compatibility remains unclaimed.

Partial output clamps each copy to the DMA destination length and retains the
exact remaining cursor. The decoder stays busy until that buffer is drained.
Output requested before input works even when its RAM destination is zero.
MDEC reset cancels both decoder DMA events, start bits, completion flags and
pending output, while preserving other DMA channels. Trusted backend freeze
round-trips preserve nonzero partial cursors and a legal one-past-RAM RLE end;
saving no longer rewrites those pointers. These replays now use production
`SaveFuncs` and its checked stream lease, not a probe-only serializer. This is
not an external state-file parser.

The original generated `MDEC.EXE` uses real MIPS MMIO to upload quantization
and original RLE data, run DMA0/1, wait for real completion events/IRQ flags,
and transfer decoded 15-bit pixels through DMA2 into actual GPU VRAM/video
output. Exact quadrant/colour checks cover 15- and 24-bit output and STP; an
AC vector also executes the non-DC IDCT path. Additional tests split a decoded
block into one-word outputs, restore its produced state midway, verify exact
continuation for both formats, and exercise last-RAM input, RAM/stream bounds,
input/output overlap, reset cancellation and guard bytes. All prior actual
CPU/HLE/SIO/card/GPU/SPU/FAT16/32 tests remain in the same suite.

## CI download failure and repair

The SIO push `8845567` passed host, native and Geolith checks in
[run 46902507951](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/46902507951).
Its ARM Linux job timed out during tool installation, before executing any
probe, while downloading the unnecessary 347 MB
`libstdc++-arm-none-eabi-newlib` recommendation. The PS1 matrix now explicitly
installs only each mode's required C toolchain, headers and QEMU, with
`--no-install-recommends` and bounded apt retries. All three matrix modes,
checks, the 15-minute job timeout and the firmware dependency remain enabled.
The MDEC follow-up passed all modes, existing core builds and full KPA/SD
packaging in the green run linked at the top. That commit is now the fallback.

Local strict host decoder/device tests pass on FAT16 and FAT32, along with
standalone loader/LK-header checks and a production-only symbol/import link.
Actual ARM QEMU, bare-metal inventory and full firmware results for this
change are enforced by its push workflow.

## Read-only data CD and DMA3 integration

The actual pinned `cdrom.c`, command definitions, CD backend header, PPF/SBI
interface header and `decode_xa.c` join the source closure. `pcsx_cd.c` binds
the actual command/FIFO/IRQ/DMA3 controller to `emu/ps1/ps1_disc.c`, using a
fixed 2352-byte raw sector cache and synchronous FAT reads. No desktop file
API, I/O thread or disc allocation is introduced. Optional external PPF/SBI
patches and subchannel files are disabled; the controller generates its real
TOC-derived sub-Q. The CRC-16/CCITT helper matches the pinned CRC convention.

The original file-only media interface accepts one raw Mode-2/Form-1 data track. It
checks exact file/sector size, lead-out range, raw sync, requested MSF header,
mode and duplicated data subheader. It rejects Form-2/audio, malformed headers,
short reads and out-of-range sectors, and clears failed sector output before
publishing a cache entry. The cdra boundary uses binary MSF; guest commands
still use the actual controller's BCD validation. Prefetch is a synchronous
cache hint. The bounded CUE selection and media/region identification below
reuse this raw track interface; the bounded mixed/audio extension is described below. The explicit ISO boot API below now loads an executable, but
`CheckCdrom` and the disc identity globals now use the checked preflight below.
The main-EXE callback is now bound through the checked ROM bootstrap below.

The real SPU CD/XA/volume callbacks are now bound with the same busy/cycle guards
as the existing device callbacks. The mixed-media interface below now supplies
CDDA from declared AUDIO spans. Unsupported or failed audio reads clear the
whole output buffer. XA Form-2 media remains unsupported, although the actual
XA decoder and callbacks are compiled and bound.

Startup is: initialize CPU/HLE; open GPU and SPU; open the data CD on a parked,
exclusively owned interpreter; then execute. CD open validates its first sector
before publication. The FAT volume and read-only disc file must remain alive
until close. Close CD before sound/video or cold CPU/clock/HLE reset. Closing
resets the actual controller, detaches its cache, cancels CD events and DMA3,
acknowledges its CD IRQ and preserves unrelated DMA/IRQ flags.

`prepare_cdrom.py` pins and checks its one adaptation anchor: the full DMA3
copy AND filler must fit mapped RAM before any output write. The original
controller's remaining command/FIFO/seek/IRQ behavior is retained. The FAT
sector helper is also compiled into KPA firmware and checked against LK's
private integer header; the PS1 launcher/overlay caller follows later.

The original generated `CDREAD.EXE` performs real MIPS Nop/GetTN/Setmode/Setloc/
ReadN commands, waits for actual command/data IRQs and transfers a sector via
FIFO/DMA3. Idle polling advances the real device event dispatcher, including
GPU/SPU timing. Tests verify exact original sector bytes at LBA 1 and the last
sector, malformed media, SD read failure producing DiskError without stale
DMA data, near-RAM-end DMA rejection, guards, clean reopen, clock/device close
protection and cancellation that preserves unrelated flags. Both FAT16 and
FAT32 run the same suite, alongside all prior core/device tests. No real disc,
ROM, BIOS, patch or subchannel asset is included.

Local strict host runtime, production-only link/import inventory, source pins,
loader/private-header and workflow/mode checks pass. The push workflow still
requires ARM Linux QEMU, native ARM soft-float inventory and full KPA/SD output.

## Primary ISO9660 tree and explicit CD boot

`emu/ps1/ps1_iso.c` now mounts the primary ISO9660 tree on the checked raw data
track. It verifies descriptor signatures/version and termination within 32
descriptors, matching little/big-endian numeric fields, single-volume geometry,
2048-byte blocks, root/child extents and directory record/name boundaries.
It traverses at most eight path components without recursion, with a 127-byte
path and directories bounded to 256 KiB. Zero padding advances to the next
directory block. Lookup is ASCII case-insensitive, accepts slash/backslash and
uses file version `;1` if omitted. Duplicate matching records, dot traversal,
interleaved/extended-attribute/multi-extent files and unsupported flags reject.
Joliet, Rock Ridge, sparse extents and alternate logical block sizes are not
implemented. Synchronous reads copy only the 2048-byte Form-1 payload; a media
error clears the whole requested result. No allocation, stdio or host I/O
thread is introduced. This helper is compiled into KPA firmware and checked
against LK's private integer header as well as native/host toolchains.

`ps1_iso_load_boot` reads a bounded 2048-byte `SYSTEM.CNF`, requires exactly
one `BOOT=cdrom:...` key, accepts CR/LF, whitespace, comments and ASCII case,
and resolves the full path in the mounted tree. A missing CNF alone selects
`PSX.EXE;1`; malformed/unreadable CNF never silently falls back. It supports a
validated RAM `STACK` override; `TCB=4` and `EVENT=10` (hexadecimal, 16 events)
are the supported HLE defaults. Other counts, unknown keys and duplicate keys
reject before loading. NUL padding must be terminal and all zero. The existing
strict PS-X EXE inspection runs before any payload write. This first HLE boot
path also requires load and stack addresses at/above 64 KiB, preserving kernel
tables. Header/lookup rejection leaves RAM and output metadata untouched. A
body error clears the whole EXE load range and leaves metadata unpublished;
the caller must discard that incomplete image instead of resuming old RAM.

`pcsx_pico_cd_load_boot` integrates this loader with the mounted CD's actual
interpreter RAM. Startup order is CPU allocation, HLE prepare, GPU/SPU open,
HLE boot-state setup and CD open (either order for those last two), then this
explicit boot entry. It requires a parked, exclusively owned, HLE-ready machine
and rejects device/output reentry. Only after the complete body read succeeds
does it call real `psxBiosCnfLoaded` with validated defaults, clear the actual
instruction cache and publish PC/GP/SP/FP plus the pinned boot T0/T3 values.
It preserves the prepared HLE, GPU/SPU, clock and event context. The mounted
FAT volume stays alive until CD close. The KPA launcher binding follows later.
The checked `LoadCdromMainExe` ROM bootstrap below also reuses this loader.

The new original fixture generates all raw sectors, a two-block root directory,
one nested directory, CNF and a PS-X EXE in C on real FAT16/32. The actual MIPS
interpreter boots that EXE, calls HLE `strlen` through its A0 trampoline and
checks its result for NTSC and PAL/fractional timing. It also checks the missing
CNF fallback, case/version resolution, cross-block reads, malformed numeric
fields, descriptors, directory/name bounds, duplicate entries, unsupported
interleaving/multi-extent/CNF settings, EXE ranges and SD read failure. A bad
second payload block proves complete load-range clearing and unchanged CPU
register publication after a partial load. Output callbacks cannot reenter
boot; device close/reopen and all previous PS1/Neo Geo/PCE/Lynx checks remain.
No original game, BIOS, disc image or SYSTEM.CNF is shipped: fixtures are
generated from this test source only. Local strict host, loader/private-header,
source-pin, production-link/import, workflow syntax and file-mode checks pass;
ARM QEMU, native ARM inventory and full KPA/SD results follow the push workflow.

## HLE CD executable file services

`LoadCdromFile` is now a production binding to the owned, mounted data CD and
the checked primary ISO tree. The actual A0 `LoadHeader` (41h) and `Load` (42h)
services call it, with no test replacement or desktop file provider. Header
reads use the existing strict PS-X EXE inspection. Full loads require a text
range above the 64 KiB HLE kernel area, copy exact bounded payload bytes and
clear the actual instruction cache only after success. Header-only reads do
not write text RAM. Successful calls return the original EXE header plus the
BCD position immediately after the header/payload, as expected by the actual
HLE controller seek sequence. Metadata and PC/GP/SP remain unpublished on
failure; a body error clears the entire load range for discard. HLE-ready
state, interpreter ownership, live CD and output/transition reentry guards
apply. Explicit CD boot also now verifies that HLE remains enabled.

`prepare_bios.py` verifies the unchanged pinned HLE source hash and exact
adaptation anchors. It retains the actual A0 service, EXEC-header copy, cache
flush and controller mode/seek/IRQ flow. It replaces unbounded guest string
handling with `pcsx_pico_cd_guest_path`, checking RAM aliases, NUL termination
before RAM end, the complete aligned EXEC output, current-directory size and
127-byte canonical path. Device-prefixed/root paths resolve from the ISO root;
relative paths use the HLE current directory. Invalid/missing-file failure
returns before attempting a seek with an undefined location. This bounds these
two HLE services; it is not general hardening of every other BIOS string/file
service or external state parser.

The original MIPS ISO fixture now calls A0 LoadHeader, observes untouched text
RAM, then calls A0 Load and verifies both payload and returned EXEC fields.
Missing files, unterminated RAM-end paths and truncated EXEC buffers return
failure through the actual BIOS trampoline. Direct checks cover relative
paths, uncached RAM aliases, BCD header/full positions, callback reentry and
partial-read range clearing without header/time/register publication. NTSC and
PAL/fractional timing pass on real FAT16/32 alongside the complete earlier
machine suite. Native inventory requires both actual providers and the real
HLE object's bounded-path import, rejecting a bypass. Local strict host,
production-only link/import, source-adaptation, syntax and mode checks pass.

The parent `53317459aa2b1189bee25059876b14f0c05b57e9` passed host, ARM QEMU,
native inventory and Geolith in
[run 46947078622](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/46947078622).
Its full firmware was still running when that independent follow-up was
prepared. The HLE CD follow-up and complete firmware/SD are now fully green
at `cd706f3`; the disc-identity follow-up `1a543bb` and managed ROM bootstrap
`8ba09f5` subsequently passed complete CI. Mixed-TOC/CDDA follow-up `28f38a6` is now the
fully green fallback above.

## Disc preflight, identity and actual controller GetID

`ps1_iso_boot_inspect` uses the same bounded CNF resolution and strict EXE
header checks as the boot loader. It returns the selected extent, entry/stack
metadata, path, trimmed primary volume label, canonical basename serial and
region hint without loading payload or touching CPU/clock/device state.
`ps1_iso_probe` opens/mounts a FAT-backed raw track for that read-only preflight,
so a future KPA owner can choose PAL/NTSC before HLE or device initialization.
Both output structures publish only after all checks succeed.

The mount now records the actual primary-descriptor LBA; labels are not assumed
to live at sector 16 when a boot descriptor precedes it. Labels are bounded to
32 printable ASCII bytes with space/NUL padding. Serial extraction uses the
EXE basename alone, accepts formatted `SLES_000.00;1` and plain nine-character
forms, and normalizes case. This first subset recognizes SxE/SxP/SxU families
with the supported SL/SC/SI prefixes and five numeric serial digits. Sector-4
region markers match the pinned engine's short US/JP/EU markers. Known hints
that disagree reject. These are emulation metadata hints, not an authenticity
or hardware-license check. Other serial families remain unrecognized rather
than receiving the upstream desktop fallback `SLUS99999`; neither missing CNF
nor an unknown homebrew name invents a game serial. The media-selection layer
below supplies a checked raw single-track slice to this unchanged identity path.

The actual native `CheckCdrom` callback now publishes that checked label/serial
to `CdromLabel`/`CdromId` and a known region to `Config.PsxRegion`. Unknown region
keeps the owner's selected region. `CdromFrontendId` remains explicitly zero;
no opaque desktop identity is fabricated. This resolves the actual CD
controller's serial import and disc-rescan callback, without a test replacement.
Open and close clear all identity fields, preventing inheritance on reuse.
Read/format failure preserves the current medium's previously published identity.
The callback requires the owned HLE machine and rejects output/transition
reentry. With auto-region enabled, a known region that disagrees with the
already initialized PAL/NTSC clock rejects; it never retimes open GPU/SPU.
The owner must preflight and select the cold timing first. An explicit manual
timing override remains possible with auto-region disabled.

Original MIPS fixtures issue the real controller Nop/GetID commands, wait for
both timed IRQ phases and consume the actual eight-byte FIFO response. Tests
cover US, Japan and Europe serial/region results, plus the real unrecognized
disc error with an empty serial for homebrew. No game/BIOS/real disc data is
included: test identifiers, minimal marker bytes and all raw sectors are
generated in C. Other regressions cover basename/case extraction, absent-CNF
fallback without a fake ID, conflicting hints, bad label/sector headers, SD
failure preserving output/identity/registers, a non-first primary descriptor,
auto-clock mismatch, callback reentry and clear identity on close/reopen.
All prior HLE/CPU/timing/GPU/SPU/SIO/card/MDEC/CD/ISO tests still run on FAT16/32.
Local strict host, LK-header, production-only link/import, source-pin, syntax
and mode checks pass. The push workflow retains mandatory ARM QEMU, native ARM
inventory, Geolith and full KPA/SD validation.

## Checked main-EXE ROM bootstrap and failure contract

`LoadCdromMainExe` is now the real native provider, replacing its aborting
probe stub. It accepts only the native read-only entry (`NULL` dump path),
requires an armed, owned HLE-ready machine, runs the checked `CheckCdrom`, and
then calls the existing bounded CNF/EXE loader. Known auto-region mismatch is
rejected before payload loading; the open GPU/SPU and clock are never retimed.
The validated HLE defaults, cache invalidation and PC/GP/SP publication still
occur only after the whole payload succeeds. Unsupported desktop dump requests
and invalid direct callback calls reject without SD I/O or machine mutation.

`prepare_bios.py` verifies the same source hash and additional unique vector/
bootstrap anchors. The actual HLE initializer now emits its existing bootstrap
HLE opcode at the generated ROM reset vector, instead of its dummy opcode.
`pcsx_pico_cd_boot_begin` checks that vector, the mapped interpreter, HLE-ready
state, open CD/GPU/SPU, stop flag and idle bootstrap status before arming the
ROM entry at `bfc00000`. It clears pending interpreter load-delay/cache fetch
bookkeeping through the real post-load notification. Execute the actual CPU,
then query `pcsx_pico_cd_boot_status` and `pcsx_pico_cd_boot_error` before running
frames. Status moves idle -> armed -> loading -> complete/failed; the loading
state spans the synchronous FAT reads. Errors retain the detailed `PS1_ISO_*`
result. The older parked explicit EXE boot API remains separate from this
managed bootstrap status, and rejects calls during an armed/completed/failed
managed bootstrap.

The source-pinned HLE trap checks the main loader's result. Any failure latches
failed status, sets the CPU stop byte to `f1`, and parks PC on that same generated
ROM bootstrap. This extra PC guard is necessary: the pinned interpreter's
`Execute` respects stop, but `ExecuteBlock` does not. Repeated block calls still
hit the failed-state gate, perform no new disc reads and cannot fall through
into a ROM trailer or partial RAM image. The hook preserves a specific load
error instead of replacing it with a generic argument error. CD close/open
clears bootstrap metadata, but never clears CPU stop; recovery requires closing
devices and cold HLE prepare. Only the trusted owner may reset CPU state.

Original MIPS regressions execute the production-generated ROM opcode through
the actual interpreter/HLE table. Success publishes the correct entry/GP/SP,
then runs the original program's real HLE strlen and A0 CD file-load services.
NTSC and PAL/fractional timing both pass on FAT16 and FAT32. Failure cases cover
unarmed execution, bad CNF, invalid EXE header, SD I/O failure and a malformed
second payload block. They check unchanged GP/SP, complete partial-load-range
clearing, detailed status, no ROM fall-through, halted `Execute`, repeated
`ExecuteBlock` with no further I/O, rejected retry, stop surviving CD reuse and
successful recovery after a fresh cold prepare. A corrupted reset vector,
premature/repeated arming, dump paths and output-callback reentry also reject.
The test adds only original sentinel instructions after the actual ROM trap;
no real BIOS/ROM/game data is supplied.

Native inventory now requires the real main loader and all four bootstrap
status/entry/hook exports, plus imports of the actual HLE failure hook and
main loader from the adapted BIOS object. Local strict host, production-only
link/import, source-pin/adaptation, loader/private-LK-header, syntax and mode
checks pass. ARM QEMU, native ARM and full firmware/SD results follow its push
workflow. All earlier core/device regressions remain mandatory.

## Bounded CUE selection and actual CD lifecycle

`emu/ps1/ps1_media.c` now opens canonical absolute FAT `.cue`, `.bin` or `.iso` paths.
Its CUE subset accepts at most 4096 bytes, 384 bytes per line and relative
`FILE ... BINARY` with `TRACK 01 MODE1/2048`, `MODE1/2352` or `MODE2/2352` and a mandatory
`INDEX 01 mm:ss:ff`. Input may then declare up to 98 AUDIO tracks in BINARY
files, as detailed below. Cooked data and raw audio require separate FILEs.
Quoted filenames, spaces, relative subdirectories, CR/LF, tabs, UTF-8 BOM,
case-insensitive keywords and REM/TITLE/PERFORMER metadata are covered. Paths
are bounded to 255 bytes, normalize CUE backslashes and stay beneath the CUE
directory. Absolute/drive paths, dot/parent traversal, empty components,
unterminated quotes, controls, truncation and unknown commands reject.

`ps1_disc_open_slice` distinguishes physical file sectors from logical disc
LBAs. `INDEX 01` skips a file prefix; reads start at that offset and are bounded
by the remaining file size. The selected data track still starts at binary
MSF 00:02:00, and every raw sector must have the matching normalized logical
MSF header. Prefix bytes are never read as disc sectors. Stored raw bytes are
preserved; cooked inputs use the explicit reconstruction contract below.
Both parser and open/probe publish caller outputs only after success.
`ps1_media_probe` supplies the existing checked ISO identity/region preflight
before cold machine preparation.

Later AUDIO tracks can declare stored `INDEX 00` or virtual PREGAP silence,
as detailed in the declared-pregap extension below. Gaps before track 1 and
combined INDEX 00/PREGAP declarations on one track still reject.
Extra data tracks, audio-first discs, mixed widths inside one FILE, MODE2/2048, MODE2/2336 and
other sector formats reject. This is a bounded normalized CUE subset, not a
general CUE reader or game compatibility claim. The upstream desktop CUE
parser is not linked: the new implementation uses bounded stack storage and
the existing FAT reader, with no stdio, heap, I/O thread or writable disc path.

`pcsx_pico_cd_open_path` checks the same owned-machine and device lifecycle
before any media I/O, holds its transition guard through selection and binds
the selected slice to the real CD controller/cache. TOC, lead-out, ISO/HLE
file services and managed ROM bootstrap all use that same selected image.
The original file-only open remains available. Close/reset/stop behavior and
all prior bootstrap failure contracts are retained. The FAT media selector
is compiled into KPA firmware, the native inventory and both runtime modes.

Original generated FAT16/32 fixtures place a complete raw ISO after 150
deliberately invalid prefix sectors and select it through a CUE and nested
long filename. Regressions check first/last sector and lead-out, independent
region preflight, malformed/unsupported metadata and paths, out-of-file INDEX,
SD failure, unchanged failed outputs and callback/open reentry. Actual ROM
HLE bootstrap executes the selected program and its real A0 CD file services
for NTSC and PAL; a partial second payload read stops safely and requires cold
recovery. All previous CPU/device/card/ISO tests still run. Local strict host
and private-LK-header tests pass; production-only link/import, source-pin,
syntax and mode checks pass. Actual ARM QEMU, native ARM and full firmware/SD
validation follow this push. No real ROM, BIOS or disc content is included.

## Explicit raw Mode-1 track, ISO and controller integration

`ps1_disc_open_track` adds an explicit raw Mode-1/2352 track beside the existing
Mode-2/Form-1 path. CUE parsing retains the declared mode in the selected disc.
Mode is checked for every sector together with sync, normalized logical MSF,
file-slice bounds and exact read size. A mismatched mode fails and clears the
read buffer; invalid track arguments preserve the previous output descriptor.
The legacy file-only open and slice APIs remain Mode-2, with no format guessing.
Use a `MODE1/2352` CUE to select a Mode-1 BIN. Nothing synthesizes a sector or
changes a supplied raw header, payload or trailer. Raw EDC/ECC validation and
mixed-mode tracks remain outside this contract. The explicit cooked-input
API below supplies its own missing header and trailer.

The bounded ISO reader now extracts Mode-1 data at raw byte 16, while Mode-2
data stays at byte 24. Identity, region selection, CNF/EXE, A0 Load/LoadHeader
and managed ROM bootstrap all use that same reader. `cdra_getStatus` publishes
the selected mode to the actual controller, including its GetID disc-type byte.
The existing serial/region checks and absence of an invented identity remain.

`prepare_cdrom.py` checks the same pinned upstream hash and three additional
unique anchors. The adapted real controller skips its four-byte Mode-1 header
or twelve-byte Mode-2 header for 2048-byte transfers. Full 2340-byte mode still
returns the whole sector after sync, including the original trailer. Mode-1
payload is never treated as an XA subheader by the filter. Trusted backend
restore reconstructs the matching FIFO size, so an exhausted Mode-1 FIFO does
not acquire eight phantom bytes. Existing IRQ/timing/DMA3 bounds, raw Mode-2
behavior, close/reset guards and failure cancellation are retained. The raw
layouts are described in [PSX-SPX CDROM format](https://psx-spx.consoledev.net/dev/ps1/cdr/cdromformat/).

Original MIPS regressions exercise Mode-1 first/last sectors, 2048-byte DMA,
mixed CPU FIFO reads and DMA, XA sound/filter flags with deliberately matching
payload bits, and exact 2340-byte raw output for both modes. They check SD
failure without stale DMA data, guards, clear/reopen and trusted FIFO state
replay. Actual GetID runs for unknown, US, JP and EU fixtures in both modes;
the Mode-1 type byte stays distinct. Mode-1 CUE fixtures retain a skipped
150-sector prefix and boot the actual HLE ROM in NTSC/PAL, including partial
body failure, stop/no-retry and cold recovery. All previous CPU/device/card/
ISO/Mode-2 tests remain mandatory on FAT16 and FAT32. Fixtures contain only
original generated data, not real discs or BIOS/ROM assets.

Local strict host, standalone loader/private-LK-header, production-only link/
import, source-pin/adaptation, syntax and mode checks pass. Native inventory
requires the actual raw track provider and rejects a remaining
unresolved track binding. Actual native ARM, ARM QEMU and full KPA/SD results
are established by this push. PS1 still has no loadable hardware overlay or
reusable KPA worker; these runtime probes do not claim hardware compatibility.

## Cooked Mode-1 ISO input and complete raw reconstruction

`ps1_disc_open_cooked` accepts an explicit, exact 2048-byte-per-sector file
slice. The selected disc now retains source sector width separately from
logical disc mode. `.iso` selects an entire cooked Mode-1 file; a bounded
`MODE1/2048` CUE selects its `INDEX 01` slice beneath the CUE directory. The
physical seek uses that declared source width, including any skipped prefix.
Legacy `.bin`/file-only APIs still mean raw Mode-2; there is no content sniffing
or fallback reinterpretation. Empty, misaligned and out-of-file slices reject
before publication. The existing ISO/boot probe checks the filesystem and EXE.

Each cooked read produces one complete, unscrambled 2352-byte Mode-1 sector
in caller storage: sync, logical BCD MSF, mode byte, unchanged 2048-byte payload,
EDC, zero intermediate field and P/Q parity. The original implementation follows
[ECMA-130 clause 14 and Annex A](https://ecma-international.org/wp-content/uploads/ECMA-130_2nd_edition_june_1996.pdf).
The EDC uses the CD polynomial, not the unrelated IEEE/zlib CRC. P precedes Q
over the two byte lanes of the specified word matrix. Bounded GF(256) arithmetic
uses no heap, mutable lookup tables, initialization race or secondary I/O worker.
Raw input continues to return its original sector bytes unchanged.

The real controller therefore receives the same raw contract for ISO and BIN:
2048-byte FIFO/DMA uses Mode-1 payload placement, while full 2340-byte reads
include the reconstructed header and actual computed check fields. Existing
GetID, ISO identity/region preflight, A0 file services, trusted FIFO replay and
managed ROM bootstrap all consume the selected image without alternate test
providers. A short source read clears all 2352 output bytes and cannot publish
stale cache data. CD close, DMA bounds and cold-recovery rules are retained.

`sector_vectors.py` independently solves Annex A parity syndromes in word-matrix
coordinates, rather than copying the C encoder's byte-stride/feedback method.
It generates checksums of original zero/pattern sectors for LBA 0, 1, 74 and 75.
The mandatory host/ARM suite compares whole reconstructed sectors, including
EDC/P/Q and the MSF carry. CUE slices with a deliberately invalid stored prefix
must produce the same bytes as direct ISO input. Further checks cover exact
geometry, range/output guards and clearing after SD failure. Real MIPS code
reads cooked media through CPU FIFO plus DMA, XA filter/sound mode and complete
2340-byte mode, including error/reopen and trusted FIFO restore.

Cooked GetID checks all four existing identity/region cases. Direct ISO and
cooked CUE boot the actual HLE ROM in NTSC/PAL on FAT16/32. The partial-load
fault verifies that the first text block has reached RAM before failing the
second; the whole range is then cleared, CPU stopped and retry blocked until
cold recovery. All prior raw Mode-1/2 and core/device regressions remain active.
The exported cooked provider remains required by native inventory.
Local strict host, LK-header/loader, production-only link/import, source-pin,
syntax and mode checks pass; actual ARM/native/full KPA results follow the push.
No commercial disc, ROM or BIOS data is present in any fixture.

## Bounded mixed data/audio TOC and actual CDDA playback

The first mixed-media stage accepts one raw Mode-1/2 data track followed by AUDIO tracks
in one BINARY file, up to 99 tracks total within the existing 4 KiB CUE
limit. Track numbers must be sequential, each track must have exactly one
INDEX 01, and file-sector indices must strictly increase. The declared-pregap
extension below adds stored/virtual gaps to later AUDIO tracks. Extra data
tracks and audio-first discs still reject. The multi-file extension below also permits a cooked data file. No implicit pregap or silent source
reinterpretation is introduced. Capacity/ordinal/index failure preserves output.

`ps1_media_open_toc` validates every contiguous span against the file, source
width and MSF limit before publishing. The disc retains the full TOC and
lead-out separately from its first data track. Existing `ps1_media_open` and
boot/identity APIs still return/use only that bounded data slice, so ISO
descriptors and EXE reads cannot run into PCM sectors. A skipped file prefix
does not shift logical disc MSF. Legacy raw BIN and cooked ISO remain one-track
media, and failed opens preserve the previous descriptor.

`ps1_media_read_cdda` validates the complete table and reads exactly one audio
sector into disjoint caller storage, preserving little-endian signed stereo
bytes. Data/lead-out/invalid spans reject, and a valid output buffer is cleared
on failure. There is no heap, audio file decoder, I/O thread or background cache.
The owned controller now binds this TOC to actual `cdra_getTN`/`cdra_getTD`,
CDDA and prefetch callbacks. CDDA I/O is guarded against lifecycle and output
reentry. Close clears the entire medium and identity. Ordinary ReadN still
rejects audio and invalidates its data cache. GetID retains the data track's
mode and checked identity.

The pinned controller adaptation checks three additional unique anchors.
Track lookup and generated sub-Q use checked gap lengths and declared starts,
removing the desktop backend's assumed 150-frame gaps. Track changes occur at
the following track's declared gap boundary, allowing the actual Play/AutoPause/lead-out state machine
and SPU CDDA backend to operate together. A failed CDDA read feeds silence;
the existing engine does not expose a new audio-read error IRQ. This is the
documented synchronous read-failure contract, not invented media recovery.

Original FAT16/32 fixtures cover a skipped prefix, all audio sectors around
two track boundaries, invalid data/audio access, malformed EOF spans, guards,
failed-output clearing and the 99-track limit. Track 100 rejects without
publication; the native callback also resolves track 99 correctly and clears
that larger TOC on reuse. A real MIPS program issues GetTN, Play and GetlocP,
observes AutoPause and lead-out IRQs and configures the actual SPU through MMIO.
Both positive and negative samples reach each stereo channel. An injected SD
failure produces silence, while clocks, commands and teardown still complete.
The audio callback also verifies blocked CDDA I/O/close reentry. Mixed CUE
fixtures boot through the real HLE ROM in NTSC/PAL, including partial-image
failure, range clearing, stop/no-retry and cold recovery. All previous raw,
cooked and device regressions remain active. No real disc/ROM/BIOS/audio asset
is included. Local strict host, LK-header/loader, production-only link/import,
source-pin, syntax and mode checks pass. Native inventory requires both new
media providers as exports 169/170; actual ARM/native/full KPA results follow
this push. PS1 hardware overlay/worker/menu integration remains unfinished.

## Multiple BINARY files and file-local track spans

`ps1_cue_parse` now retains each FILE declaration and each track's file index,
stored sector width and local INDEX 01. Track numbering stays sequential across
files; indices increase inside one file and may restart, including at zero,
when a new FILE begins. A FILE must contain a complete indexed track before
the next declaration. Every filename receives the same relative-path, quoting,
control, traversal and length checks. Names share a bounded 4 KiB pool rather
than reserving 256 bytes for every possible track. Both descriptor structures
have compile-time 8 KiB size limits. The existing overall CUE/track limits apply.

`ps1_media_open_toc` resolves and opens all declared BINARY files beneath the
CUE directory before publication. Each file has an exact checked stored
sector width and each track an explicit file-local first sector and length.
Every span must be nonempty and fit its source; the cumulative logical length
must fit the binary MSF limit. All but the final track in a file end at that
file's next INDEX; the final track ends at EOF. A new file's skipped prefix is
not inserted as a pregap. Missing or misaligned later files fail the whole
open and preserve the prior output descriptor. No fallback format is guessed.

Logical track starts and lead-out now accumulate selected spans across files.
The data-only ISO/identity/boot view still refers to its first bounded source.
CDDA validates the complete mapping, selects the correct source and computes
its file-relative seek from the logical LBA. File changes cannot read through
an earlier EOF or feed previous-file cache data. Failed reads clear the full
PCM sector. A MODE1/2048 data file may precede separate 2352-byte AUDIO files;
mixed stored widths in a single FILE still reject. No heap, stdio or I/O thread
is introduced. The cold-open staging stack belongs on the owned worker when
KPA launch is integrated; these APIs do not promise a tiny UI-thread stack.

Original FAT16/32 regressions compare all audio sectors from equivalent one-,
two- and three-file layouts. They cover shared-file tracks, quoted nested
paths, zero/restarted indices, different skipped prefixes, absent/misaligned
later files, empty FILE declarations and traversal in later paths. The actual
MIPS/IRQ/Play/AutoPause/GetlocP/lead-out/SPU program runs for all three layouts,
with signed stereo output and separate SD-failure/silence runs. Raw and cooked
data files with separate audio also boot through the real NTSC/PAL HLE ROM,
including partial-body failure, clearing, stop/no-retry and cold recovery.
The cooked/raw combination reads its AUDIO span through the actual CDDA
callback too. All earlier raw, cooked, same-file, device and 99-track tests
remain active. No ROM, BIOS, disc or recorded audio asset is included.

Local strict host, LK-header/loader, bounded descriptor/stack, production-only
link/import, source-pin, syntax and mode checks pass. Native inventory still
requires all 170 exports and both actual TOC/CDDA providers. Actual ARM/native
and full KPA/SD results follow this push. PS1 overlay/worker/menu integration
remains unfinished; Saturn follows PS1.

## Declared stored and virtual pregaps

Later AUDIO tracks now admit either `INDEX 00` before their mandatory INDEX 01
or a declared `PREGAP` before INDEX 01. Stored gaps retain the actual source
sectors; virtual gaps insert silence without consuming source bytes. Gap
lengths are explicit, not inferred from a new FILE's skipped prefix. INDEX 00
cannot follow INDEX 01, repeat, move backwards or consume the previous track's
entire program. Combined stored/virtual declarations on one track, initial
track gaps, other indices and unsupported layouts reject. Zero-gap inputs and
all existing one-/multi-file paths retain their previous geometry.

Each resolved track separates logical INDEX 01, preceding total/stored gap,
source INDEX 01 and program length. Same-file program spans end at the next
INDEX 00 when present; other spans still end at the next INDEX 01 or source EOF.
Logical starts and lead-out include explicit gaps, with cumulative binary MSF
overflow checks before publication. The first data slice excludes the next
track's stored pregap, so ISO/EXE reads never consume audio gap sectors. Both
descriptor structures remain below their compile-time 8 KiB limits. Strict
host stack reports put this unit's nested cold-open frames below 32 KiB;
FAT callees/caller frames are additional, so launch still belongs on the
planned owned 256 KiB worker, not a tiny UI stack.

CDDA validates the full mapping before choosing virtual silence or a checked
stored/source read. Invalid metadata, data LBAs, lead-out and SD short reads
clear the valid output sector. Virtual silence succeeds without issuing FAT
I/O even when SD reads would fail. No new heap, stdio, media cache or worker
thread is introduced here. The actual pinned CD controller now calls the
required `pcsx_pico_cd_pregap` provider instead of assuming 150 frames.
Track ownership changes at the explicit gap start, GetTD still names INDEX 01,
and the existing sub-Q path reports index 0 with a countdown, then index 1
with elapsed time. AutoPause follows that same ownership boundary. Closing
clears the gap view together with the existing medium and identity.

Original FAT16/32 fixtures cover stored and virtual gaps in both shared and
separate BINARY files. They compare every stored PCM sector, program sector
and virtual silent sector, validate data-slice isolation, and reject malformed
index order, overlapping/empty spans, EOF indices, MSF overflow and corrupted
gap descriptors without publishing partial output. The real MIPS program now
runs seven layouts with and without SD failure: GetTN, forward/backward Setloc,
Play, GetlocP countdowns at the first/last gap frame and exact INDEX 01,
AutoPause, lead-out and actual signed stereo SPU output. Zero-gap regressions
remain mandatory. Raw stored-gap and cooked virtual-gap selections also run
through NTSC/PAL HLE ROM boot, partial-body failure, range clearing, stop/no-retry
and cold recovery. All fixtures are generated original data, not commercial
disc/ROM/BIOS/recorded audio assets.

Local strict host, LK-header/loader, descriptor/stack, production-only link,
source-pin/adaptation, syntax and mode checks pass. Native inventory now
requires 171 exports and the controller's actual pregap import; prior provider
checks remain active. Actual ARM/native/full KPA results follow the push.

## Caller-owned native CPU memory and lifecycle

`pcsx_pico_memory_open` now preflights one 64-byte aligned caller-owned arena
for the actual interpreter's four memory slots: 2 MiB RAM plus 64 KiB PIO,
64 KiB hardware/scratch, 512 KiB generated HLE ROM, and both actual read/write
LUTs. `pcsx_pico_memory_bytes` uses the real build's pointer width: 2818048 bytes
on ARM32 and 2883584 on the 64-bit host probe. These are CPU slots only; GPU,
SPU and temporary HLE font scratch keep their separate disjoint arena APIs.
Invalid, short, misaligned, wrapping, global-overlapping or already occupied
memory is rejected before registers/configuration or caller bytes change.

The new source-pinned `prepare_memory.py` retains the real emulated bus,
LUT construction, mirrors, cache-isolation and MMIO behavior. Its only changes
replace desktop allocation/mutable map hooks, guard public lifecycle entry and
make raw memory reset HLE-only. RAM, ROM, hardware and LUT requests must match
the exact preflighted slots and sequence. There is no malloc/calloc/free, OS
mapping, preferred-address retry or mutable host-hook fallback in this path.
The native reset fills PIO, restores writable mirrors and clears the generated
ROM without probing Config.Bios filenames through stdio. A separately supplied
commercial BIOS is not supported by this HLE-only stage.

Opening calls the actual `psxInit`/interpreter/LUT implementations within the
transition lease, not replacement CPU test code. Direct public memory init,
unmap or shutdown calls cannot allocate outside that lease or detach a live
machine. The exposed internal backend names remain core-only implementation
details. The public close requires a parked CPU and closed CD, SIO, GPU, SPU
and HLE lifecycles; output callbacks cannot release their CPU storage. Close
shuts down interpreter bookkeeping, detaches all RAM/ROM/LUT/fetch pointers,
clears register/deadline state and erases the used arena. Repeated close is
harmless, and the same arena may then initialize a fresh machine. There is no
CPU thread/join or common KPA overlay admission in this API yet.

All existing CPU/GTE, timer, IRQ, DMA, GPU/SPU, HLE, SIO/card, MDEC, CDDA/CUE/ISO
and ROM-bootstrap regressions now execute through this production arena on
FAT16 and FAT32. New checks cover full-arena guards, rejected argument/output
isolation, all four slot bounds, KUSEG/KSEG0/KSEG1 and RAM mirrors, isolated
writes and writable-LUT reset, HLE-only reset despite a configured filename,
blocked direct mapper/lifecycle misuse, HLE/SIO leases in isolation, GPU/SPU
callback close rejection, full close erasure/pointer clearing and clean reuse.
The real source closure remains pinned to the same 83 files. No ROM, BIOS,
disc or recorded-audio asset is supplied.

The production-only host link resolves all 183 required exports in 45 objects
and reduces its explicit pending imports from 34 to 28. Native inventory now
requires the CPU memory providers, rejects desktop map-hook exports and checks
`memory-imports.txt` for CPU heap/OS-map/BIOS-stdio bypasses. The workflow retains
all prior checks and uploads this additional inventory with the native object.
Local strict host, LK-header/loader, production-only link/import, source-pin,
shell/Python/workflow syntax and modes pass. Actual ARM QEMU/native/full KPA
results follow this push. The artifact remains NOT-FOR-FLASHING; the complete
PS1 overlay/worker/menu and Saturn integration are still pending.

## Native configuration, frame notices and diagnostic callbacks

`pcsx_runtime.c` now supplies the actual `PcsxConfig` object, `EmuUpdate`,
`SysPrintf` and `SysMessage` in production. Configuration uses the pinned ABI
with interpreter, HLE and default cycle-multiplier initial values; frontend
settings validation and persistence remain separate. The old probe no longer
supplies those engine providers. It registers a real native frame callback
and observes its counts, so the existing timing, GPU/SPU and full machine tests
exercise the same production binding that the future worker will use.

`pcsx_pico_runtime_open` binds a synchronous frame/cycle notice and optional
diagnostic sink on a parked owned interpreter. A live binding retains the CPU
arena even when all other devices are closed. Close/rebind from callbacks or
device transitions reject. Close detaches both function pointers and their
shared context before memory may close. Each delivered frame reports the actual
engine frame counter and cycle; it does not invent pacing, output or a host
frame loop. Missing or recursive frame delivery latches an error and stops the
CPU with `0xf2`. Further notices cannot resume callbacks until a new binding;
rebinding clears the error but never clears CPU stop or recovers old execution.

Native diagnostic formatting uses a 256-byte stack buffer and synchronous
callback. Long messages truncate to 255 bytes plus NUL; the callback receives
the exact available length and a normal/message discriminator. No diagnostic
is retained after return. Detached, absent-sink and recursive diagnostics are
dropped without filesystem/terminal I/O. The production unit has no direct
heap/thread/file imports; `vsnprintf` remains an explicit formatter provider
to bind when linking the complete native image. HLE debug stdin/stdout is
not exposed: runtime open rejects its enabled flags, and diagnostic delivery
also rejects them before formatting guest-console data. This does not claim a
ported terminal or a fully validated HLE guest printf implementation.

New regressions cover rejected bindings without register mutation, actual
frame/cycle values including cycle wrap, idle and callback memory retention,
close/rebind rejection, optional sinks, recursive diagnostic suppression,
message truncation, absent/reentrant frame stop and latched error handling,
detached contexts and clean reuse. All original FAT16/32 machine tests remain
active through the native binding. The production-only host link now resolves
191 required exports in 46 objects and has 25 pending imports, down from 28.
Native inventory requires the real config/frame/diagnostic providers, rejects
probe exports, and checks/uploads `runtime-imports.txt` alongside every prior
inventory. The source closure remains pinned to the same 83 upstream files.
Local strict host, LK-header/loader, production-only link/import, source-pin,
Python/shell/workflow syntax and file modes pass. Actual ARM/native/full KPA
results follow this push. No ROM, BIOS, disc or recorded audio is supplied.

## Explicit native HLE no-terminal contract

The source-pinned HLE adaptation now removes its desktop terminal access.
`getchar` returns the pinned disabled-input value `0x7f`; `gets` returns zero
without writing guest RAM. These calls never use host stdin/getc, even if stale
debug flags are enabled. The native runtime still rejects such enabled flags;
this is explicit unavailable-console behavior, not a ported interactive terminal.

Guest printf, puts and character output are discarded without traversing guest
format/string pointers, formatting host varargs or spilling argument registers
through guest SP. The actual HLE trampolines, return PC and cycle paths remain.
The stdout write path keeps its existing disabled-output byte-count return
without reading the requested buffer; stdout putc retains its pinned disabled
result. Card file descriptors continue through the existing actual card path.
The unsupported real-BIOS noninvasive debug hooks likewise perform no guest
buffer access. These choices do not enable a guest console or change digital
pad input, memory-card transport or the frontend's separate native diagnostics.

This also closes an unsafe native path in the pinned guest printf parser: it
previously parsed guest formats and saved/restored a0-a3 through SP even while
output was disabled. The native path now neither walks unterminated formats nor
touches an out-of-range argument stack. Discarding unavailable output must not
become an unbounded host read or a write across the emulated RAM boundary.

The original HLE MIPS fixture now calls both A0/B0 getchar/gets entries, printf
with an unterminated format at the final RAM byte and an unmapped format, puts
with unmapped pointers, stdout write with a `0xffffffff` length and putc. It
checks precise return values, unchanged RAM-end sentinels and adjacent PIO,
normal return/continued execution and all original heap/event/GPU services.
Runs cover NTSC/PAL and debug flags off/on, plus cache modes, on FAT16/FAT32.
All previous machine, card, disc, callback and lifecycle regressions remain.

The production-only host link retains all 191 required exports and 46 objects
while reducing explicit pending imports from 25 to 22. Native inventory now
rejects desktop stdin/getc/printf and file stdio in the whole machine and the
HLE object. Bounded native diagnostic `vsnprintf` and existing checked string
formatting remain explicit native formatter dependencies. Local strict host,
LK-header/loader, production-only link/import, source-pin/adaptation, Python/
shell/workflow syntax and modes pass. Actual ARM/native/full KPA results follow
the push. The source closure remains pinned to the same 83 upstream files;
there are no ROM, BIOS, disc or recorded audio assets in these fixtures.

## Production bounded SaveFuncs transport

`pcsx_state.c` now supplies the actual `PcsxSaveFuncs` ABI in the native object.
Begin binds one caller-owned, disjoint buffer on a parked owned interpreter;
the opaque token is valid only for that transaction. Buffer size is capped at
32 MiB, and buffers/output metadata cannot overlap CPU, active GPU/SPU storage,
registers, configuration or provider metadata. Active state transport retains
CPU memory. Begin/finish/abort and transfers reject device/runtime callbacks,
so neither frame notices nor output callbacks can initiate state mutation.
There is no heap, filesystem, terminal, compression or state I/O thread here.
The legacy file-open callback rejects paths; its close callback aborts a token.

Read/write operations copy a whole field or return a short transfer without
touching its destination. Direction, bounds, alias and seek failures latch;
later transfers cannot conceal a prior error. Checked seeks use SET/CUR/END,
handle LONG_MIN without signed overflow and stay inside initialized/readable
data. Writers may backpatch but cannot create uninitialized holes. Finish
publishes the write high-water length only on success; readers must consume
their entire supplied span. Invalid finish metadata can be retried or aborted.
Failure never publishes an output length. Finish/abort detach the buffer and
release the CPU lease so clean reuse is possible.

The actual component freeze routines do not propagate short read/write errors.
Their callers must check finish. This transport does not validate serialized
backend fields, make arbitrary external files safe, roll back a partially
loaded device, identify discs/builds or implement full-machine persistence.
For now reads are restricted by contract to trusted bytes produced by this
exact backend. A failed component read can already have mutated earlier fields:
discard/cold-reset that machine, never resume it. A failed write must never be
published as a save file. The next container/coordinator must validate complete
sizes, identities and sections before any destructive backend restore.

The real CD FIFO replay and MDEC partial-output restore now use this production
provider without swapping global function pointers. They retain exact FIFO,
raw/cooked sector, DMA/IRQ and decoded-pixel assertions on FAT16/32. The former
test-only SaveFuncs definition and ad hoc CD/MDEC transports have been removed.
New regressions cover guarded buffers, rejected admissions/metadata aliases,
CPU lease retention, complete reads/writes, backpatch lengths, exact read end,
overflow/short transfers, direction errors, sticky errors, LONG_MIN seek,
forbidden holes, legacy close/abort, detached tokens and callback admission.
All existing core/device/lifecycle tests remain active.

The production-only host link resolves 197 required exports in 47 objects and
reduces explicit pending imports from 22 to 21. Native inventory requires the
real SaveFuncs/state/runtime-admission providers and checks/uploads the new
`state-imports.txt`; direct state heap/file/thread dependencies reject. Local
strict host, LK-header/loader, production-only link/import, source-pin, Python/
shell/workflow syntax and modes pass. Actual ARM/native/full KPA results follow
this push. The source closure remains pinned to the same 83 upstream files.
No ROM, BIOS, disc or recorded audio is supplied.

## Coordinated nine-section snapshot capture

`pcsx_snapshot.c` now coordinates the real participants over production
SaveFuncs. A parked owned HLE interpreter, open GPU/SPU/CD and completed managed
ROM bootstrap are required. The caller supplies at least 6 MiB of record space
and 50,816 bytes of 64-byte-aligned scratch, disjoint from the record, core,
identity and output length. No allocator, filesystem, compression or thread is
introduced. Active transfers retain the existing CPU lease. Runtime/device
callbacks and an existing state transaction reject admission before mutation.

The nine sections contain the actual CPU registers/deadlines, native Config,
frame counter and interpreter instruction cache; RAM/PIO/HW/generated ROM; typed real timers and private raster progress; GPU freeze plus GPUREAD latch and VRAM;
SPU freeze/extra, sound RAM, native runtime flags and complete XA/CDDA FIFOs/history; tagged HLE service metadata and guest tokenizer/branch continuation; tagged MDEC registers/RAM offsets/pixel buffer/pending DMA/quantization tables;
tagged native pad/card metadata and raw cards plus typed SIO/digital-pad continuation; tagged native CD
identity/cache/bootstrap metadata plus typed actual controller/status continuation. CPU memory LUTs,
backend workspace pointers and host FAT handles are not serialized. HLE capture
copies its actual service statics directly instead of staging them into ROM.
The previously checked MDEC adapter retains its partial-output cursor handling.

Capture invokes the engine's before-save notification to normalize pending
interpreter loads and catches sound up to that CPU cycle. It therefore changes
normal save-related engine bookkeeping. HLE services can advance more than one
normal audio block before dispatch; the SPU now catches up in bounded blocks
under its existing busy/output guard. A lag greater than one quarter second or
more than two samples backwards rejects; a stalled catch-up fails. Pending GPU
commands or image transfers reject because the existing GPU freeze ABI cannot
represent that pipeline state. This does not yet promise capture at every
possible instruction or GPU phase.

The 256-byte `PSN1` header has little-endian version 10, total size, native layout
cookie, section directory and independent 32-byte build/media identities. The
frontend must supply identities derived from the actual build and complete
selected medium; all-zero placeholders reject. Header and each contiguous
section carry CRC32. Native section payloads are tied to the exact build,
pointer width and endianness rather than a portable cross-build state ABI.
Failure invalidates the header and never publishes a length. A successful host
fixture capture currently occupies 4,926,424 bytes, including the 5,120-byte cache,
four-byte GPU read latch, 20-byte native SPU runtime extension and 241,992-byte
XA/CDDA FIFO/history extension plus the 20-byte HLE tag/runtime extension and four-byte MDEC tag, plus 30 bytes for tagged IO/SIO and pad request/replug continuation and 69 bytes for tagged CD binding/controller status, plus 32 bytes for complete timer/raster continuation.

`pcsx_pico_snapshot_check` inspects framing, independent expected identities,
section ordering/bounds and CRCs, plus the exact CPU-section length, typed
cache tags, GPU, SPU, HLE, MDEC, IO, CD and timer payloads, without calling backend load routines or
mutating the engine. SPU inspection uses the saved CPU cycle, not live globals. A
valid CRC does not validate the remaining backend fields, authenticate a file
or make arbitrary external bytes safe to restore. There is deliberately no
complete snapshot restore entry yet. Other payload validators and full in-flight
pipeline coverage still require work before complete machine round-trips can
be claimed.

Regressions perform actual coordinated captures after managed HLE CD boot for
NTSC/PAL, raw/cooked multi-file media and FAT16/32: eight captures. They check
parked-CPU support, exact RAM/HW/ROM bytes, unchanged ROM after HLE capture,
record/scratch guards, short/misaligned/overlapping admissions, callback reentry,
wrong build/media identities, changed payloads, truncation and a directory
corruption with a correctly recomputed header CRC. Inspection preserves CPU
context. All previous device, card, disc, loader and ownership tests remain.

The production-only host link now resolves 286 required exports in 51 objects
and retains 20 explicit pending host imports. Native inventory requires the
actual capture participants and checks/uploads `snapshot-imports.txt`, rejecting
snapshot heap/file/thread dependencies. Local strict host, LK-header/loader,
production-only link/import, source-pin, Python/shell/workflow syntax and modes
pass. Actual ARM Linux/native/full KPA results follow this push. The unchanged
83-file upstream closure and every other core remain in the build. No ROM,
BIOS, disc or recorded audio is supplied.

## Actual interpreter cache capture and component restore

The source-pinned `prepare_interpreter.py` retains the actual fetch/execute,
load-delay and notification code. It only appends access to the private
`ICache[256]` in that same translation unit, with a compile-time 5,120-byte size
check. Unpinned source rejects before producing a backend. The cache's actual
tag and four instruction words per slot are copied; no host function pointers,
replacement cache, fake fetch provider or CPU execution during capture is used.
All 83 existing upstream hashes and the exact revision remain unchanged.

The CPU snapshot section now appends this actual cache through the production
SaveFuncs token. Framing version 2 rejects the earlier incomplete version-1
layout. The nonmutating inspector requires the exact CPU-section extent and
validates every cache tag even if an altered payload has correctly recomputed
section/header CRCs. Valid entries require an aligned cached PC below
`0xa0000000` and the matching 16-byte/256-slot cache index. The engine's
`0xffffffff` invalid sentinel is preserved; instruction words are raw emulated
opcodes, never native pointers. Unaligned source bytes are supported by copies.
This is one typed participant validator, not validation of all nine payloads.

`pcsx_pico_cache_restore` is a same-build component participant for the future
complete loader. It checks the whole cache before its one copy, requires an
owned parked interpreter, uses existing source-region/metadata alias admission,
and rejects active state transactions, runtime/CD/device callbacks and stale
fetch-mode configuration. It changes no CPU registers, RAM, Config or stop.
The eventual coordinator must restore Config and run AFTER_LOAD_STATE before
copying the cache: the pinned notification invalidates it. A later notification
still really clears the restored cache. This API never restores the remaining
machine and does not permit loading arbitrary external files.

The original MIPS regression fills cache with one `addiu` opcode, changes RAM
to a different opcode, and proves cached execution still returns the old value.
After normal notification it observes the new RAM opcode. Guarded capture,
unaligned restore and real execution then recover the saved old opcode despite
unchanged new RAM. Invalid high, unaligned and wrong-slot tags leave the actual
cache/CPU untouched; wrong sizes, owned-source aliases, callback admission,
active transactions, unapplied fetch-mode changes and short capture writes
reject. FAT16 and FAT32 each run this actual stale-code replay. All eight
NTSC/PAL raw/cooked multi-file coordinated captures also validate the new cache
payload and reject a malformed tag with valid CRCs. Existing tests remain active.

Local strict host, LK-header/loader, production-only link/import, foreign-source
rejection, syntax, whitespace and file modes pass. Native inventory now requires
all five actual cache APIs and uploads `cache-imports.txt`; heap, file or thread
imports in the participant reject. ARM/native/full KPA results follow the push.
No ROM, BIOS, disc or recorded audio is supplied.

## Typed GPU state participant and real renderer replay

The production GPU binding now captures/checks/restores its own native section:
the actual 1,032-byte GPUFreeze header, four-byte GPUREAD (`gpu.gp0`) latch and
1 MiB of real VRAM. The legacy plugin freeze omitted the latch, so its header
and pixels alone could not reproduce a subsequent GPU information/data read.
Snapshot framing version 3 now includes it and rejects the earlier incomplete
layout. The coordinator uses the production participant instead of open-coded
VRAM writes. Caller scratch requirements stay unchanged at 50,816 bytes.

The nonmutating GPU check requires the exact 1,049,612-byte native payload,
freeze version 1, no active-image-read flag, canonical unused header words and
matching GP1/drawing-register command slots. Native register values and VRAM
are emulated data, never serialized backend pointers. Source alignment is not
required. The complete container's inspector now calls this check as well as
the CPU-cache validator; a malformed GPU header rejects even with correctly
recomputed section/header CRCs. Other participant/CPU cross-field validators,
complete load orchestration and arbitrary external-file safety remain pending.

Restore is a same-build component participant for that future coordinator.
It requires an owned parked interpreter and open fault-free GPU, admits the
whole disjoint source through existing ownership/metadata checks, and validates
all header fields before changing GPU state. Runtime/CD/device callbacks and
active state transactions reject. Current pending primitive commands and image
transfers also reject; this still does not support saves/loads at arbitrary
GPU pipeline phases. Invalid admissions/headers preserve the current GPU/CPU.
A backend ENGINE failure after mutation requires discard/cold reopen.

A successful restore resets the quiescent GPU, clears its bound overdraw/front
guards, copies actual VRAM, replays the real freeze/control/renderer path and
restores the complete raw GP1 array and GPUREAD latch. Reset's unwritten GP1
range sentinels must reconstruct the actual 256x240 defaults; replaying them as
explicit zero ranges would lose the display. The wrapper reconstructs those
defaults while preserving the original raw sentinels. Derived output caches
are invalidated so the next explicit present delivers restored dimensions,
format or blanking. No frame is emitted during restore and CPU/Config are not
changed. The production path has no heap, file or render-thread dependency.

The original MIPS graphics/sound regression retains its primitive, texture,
DMA2, clipping, readback and original trusted plugin replay checks. It now also
round-trips through production state transport and the new GPU participant:
full 16-bit pixel comparison after changing VRAM/mode, exact 24-bit sample bytes,
GPUREAD information value 2 after changing it to 0, and a cold-default 256x240
round-trip. Unaligned guarded records, malformed version/transfer/unused-word/
GP1/drawing-register fields, source aliases, short records/writes, active state
transactions, output callbacks, partial commands and partial image uploads are
checked. Rejected headers leave an independently recaptured current device
byte-identical. Both FAT16 and FAT32 run all these checks. All eight NTSC/PAL
raw/cooked multi-file coordinated captures also validate the typed GPU section.

The production-only host link keeps 50 objects and 20 explicit pending imports
while resolving 216 required exports. Native inventory requires all four GPU
state APIs and checks/uploads `gpu-state-imports.txt`; heap/file/thread imports
in the binding reject. Local strict host, LK-header/loader, production-only link,
source pins, syntax, whitespace and modes pass. Actual ARM/native/full KPA
results follow the push. Existing cores and all 83 upstream hashes are retained.
No ROM, BIOS, disc or recorded audio is supplied.

## Typed SPU participant and complete native CD-audio continuation

`prepare_spu_state.py` independently verifies the pinned mixer and freeze
sources before generating either native unit. It retains the actual mixer,
ADSR, decoder and v5 voice/register/reverb implementation. The test layout is
extracted from those exact private structs; no replacement audio provider is
linked. All 83 upstream hashes remain unchanged. Native v5 load preserves
cycle zero and legal terminal ADPCM cursors at the owned RAM's end/mute guard.
The terminal one-past-guard cursor also requires the saved stop/loop flag.

The version-10 native SPU section is 811,432 bytes: the real 528-byte v5 header,
4-byte private-extra length, 44,600-byte private data, 512 KiB sound RAM,
56-byte `XAF1` native audio descriptor, 44,100 XA and 16,384 CDDA stereo frames,
and 20 bytes of native runtime flags. Those flags retain controller mixing
volumes, capture-buffer clearing count, dead-channel mask and per-channel
start/ignore-loop flags absent from legacy freeze. Container version 10 rejects
older incomplete records. Complete managed snapshots are now 4,926,424 bytes,
within the existing 6 MiB minimum record capacity.

Native capture mode 3 preserves the pinned voice/register state while clearing
the obsolete legacy XA packet and queue counts. It never dereferences the last
caller's XA decoder pointer, including the coordinator's initial audio/CPU
normalization capture. The wrapper serializes actual physical FIFO
samples, read/write indices, the process-global Gaussian position and all eight
history samples. Unused FIFO slots are canonical zero rather than stale audio.
The original raw v5 API remains available for its existing trusted fixtures.

Typed inspection checks the exact descriptor/size, private addresses and cursor
alignment, sample/pitch/interpolation bounds, ADSR state/rates/booleans, sample
buffer marker, native masks and saved-CPU clock. Audio inspection separately
checks the native tag, all four FIFO indices, Gaussian position and signed
16-bit history, canonical inactive slots and zero legacy packet fields. XA
repeat counts 0..3 and last sample remain in the private extra. Checks accept
unaligned input and never mutate the live engine. No host decoder pointer is
serialized or restored: XA sector-decoder history belongs to the CD controller.

Capture uses an active production write token and caller-owned 64-byte-aligned
scratch (49,728 bytes for this participant; the coordinator keeps 50,816 bytes).
FIFO output uses a fixed 512-byte stack block without additional heap or caller
scratch. Whole-stream/live-arena/scratch exclusions, callback and lifecycle
admission and sticky transfer errors remain enforced. Restore validates every
supported field before mutation, restores sound RAM/guard and real backend
voices/registers/reverb, then directly installs the FIFOs/cursors/history and
runtime flags. It does not re-feed or resample a legacy packet. Bindings remain
attached, restore emits no PCM and native SPU IRQ deadlines may be regenerated;
the future full-machine loader still owns final CPU/event reconciliation.
Backend failure after mutation requires cold reopen. Cold open clears the
process-global resampler, including after a prior session played XA.

Both FAT16 and FAT32 run the real production backend. Exact PCM replay covers
ADPCM, the CD-controller mixing matrix, two CDDA checkpoints larger than the old
8192-frame limit (including physical ring wrap), wrapped XA with two distinct
queued packets, a third packet supplied after restore, stereo 18.9 kHz and mono
37.8 kHz Gaussian continuation, and empty-XA repeat state. A capture after the
original synchronous feeder's caller buffer is freed verifies independence
from the obsolete decoder pointer. Malformed tag/cursors/history/inactive data,
legacy queue fields, header/private/ADSR/rate/clock/masks reject with identical
recapture of the current device. Aliases, alignment, short transfers, callback
reentry, terminal cursors, cycle zero, DMA4/6, RAM IRQ and all prior checks remain.
All eight managed-CD NTSC/PAL raw/cooked snapshots now contain both queued audio
sources; valid recomputed CRCs cannot conceal a malformed FIFO index or plugin
descriptor. The prior version also rejects with a recomputed header CRC.

The production-only host link retains 50 objects and 20 explicit pending imports,
resolving 276 required exports. Native inventory requires the real private SPU
validator/history persistence, owned scratch and participant APIs. It audits
`spu-state-imports.txt` and rejects state heap/file/thread imports. Local strict
host, LK-header/loader, production-only link/imports, foreign mixer/freeze
rejection, syntax, whitespace and modes pass. Actual ARM/native/full KPA results
follow the push. Existing cores remain built. No ROM, BIOS, disc or recorded
audio assets are supplied. CD XA Form-2 sector admission and full-machine state
restoration remain separate pending work; audio participant coverage alone does
not claim general XA disc or game compatibility.

The preceding SPU step's optional local AddressSanitizer run reached its device replay tests without
an address report; its final LeakSanitizer scan could not run under this host's
ptrace restrictions. This is not a successful leak scan. No CI test or sanitizer
check was suppressed to turn that environment failure into a pass.

## Typed HLE service state, bounded guest tokenizer and continuation

`prepare_bios.py` still verifies the exact pinned `psxbios.c` before any native
adaptation. Its generated `bios_state_layout.h` extracts the actual private
`FileDesc` declaration for tests; it does not introduce a replacement provider.
All 83 source/license hashes stay unchanged. `pcsx_pico_bios_capture` now writes
one checked 1,700-byte `HLE1` native record instead of the legacy 1,680-byte ROM
staging layout: 32 actual file descriptors, file-search pattern/cursor, current
CD directory, asynchronous card delay, diagnostic history, both real HLE branch
history words and a guest tokenizer continuation address. Container version 10
checks this section independently of its CRC and rejects the previous framing.
The complete host fixture is 4,926,424 bytes; caller scratch remains unchanged.

The native HLE `strtok` service now owns a guest address instead of libc's hidden
process pointer. It supports non-null starts and null continuation, leading and
repeated delimiters, and preserves the originating KUSEG/KSEG0/KSEG1 alias in
returned tokens. Both source and separator strings must terminate within their
first 2 MiB RAM window. A fixed 256-byte delimiter map and bounded scans replace
host parser state. Invalid aliases or unterminated strings return zero without
RAM or continuation writes. The initial caller buffer, kernel memory and token
text still belong to the RAM participant; component restore does not copy RAM.
The whole native object no longer imports libc `strtok`.

Pure inspection accepts unaligned bytes and checks the exact tag/length,
termination of every fixed string, directory cursor 0..16, card delay 0..2,
card block indices 0..15 and bounded descriptor offsets/card spans. The unused
legacy descriptor size must be zero; mode bits are retained unchanged. Token
continuation is either zero or one of the supported guest RAM aliases. Loop
history is copied as actual wrapping 32-bit engine state, not reconstructed
from current CPU time. These checks cover the supported native service domain;
they do not validate arbitrary guest kernel structures or confer external-file
loading permission.

`pcsx_pico_bios_snapshot_restore` admits a disjoint source through the existing
production read lease, checks it completely, releases that lease, then copies
the actual private globals under the HLE transition guard. It neither stages
through ROM nor initializes fonts, executes guest code, changes CPU/Config,
copies RAM/cards, emits output or rebuilds device events. The future complete
coordinator must restore those other participants first. Active state tokens,
frame/audio/video/CD callbacks and recursive HLE CPU calls reject admission;
there is no representation of a suspended host C/qsort call stack. Cold HLE
prepare also clears iterator, card-delay, tokenizer and branch globals so a new
session cannot inherit the prior one.

FAT16/FAT32 tests run actual RAM HLE trampolines on the real MIPS interpreter,
with instruction cache both enabled and disabled. Regressions create original
card files and prove exact file-offset reads, directory-search continuation and
restored CD directory; real asynchronous reads and two actual HLE VINT handler
calls prove delay replay. Three RAM aliases exercise multiple tokenizer calls,
checkpoint/perturb/restore/continue and invalid/end-of-RAM inputs. Real branch
instructions prove captured timing history and an actual loop-skip replay.
Malformed tags, strings, indices, delays, spans and guest addresses reject with
identical recapture and unchanged CPU/RAM/ROM; active/read-mode transactions,
short writes, live-arena aliases, callback reentry and recursive CPU admission
also reject. Cold reopen checks stale-state clearing. Eight NTSC/PAL managed-CD
captures reject malformed HLE data even with valid recomputed checksums. Every
prior audio/cache/GPU/card/CD/media/loader regression remains active.

The production host link retains 50 objects, now resolves 276 required exports
and reduces explicit pending imports from 21 to 20 by removing host `strtok`.
Native inventory requires the real metadata codec and HLE service functions,
audits `bios-state-imports.txt` for lifecycle/transport bindings and rejects
state heap/file/thread imports or a host tokenizer dependency. The workflow
uploads this import evidence with the existing native inventory. Local strict
host, loader, source-rejection, production-link/import, syntax and mode checks
pass; actual ARM Linux, native ARM and full KPA results follow the push.

## Typed MDEC state and real pending/partial DMA continuation

`prepare_mdec.py` still verifies the exact source-pinned decoder before adapting
its bounded RAM accesses. The actual IDCT, RLE, YUV/RGB conversion, DMA and IRQ
code remains in production. A new private codec beside that real decoder
exposes its registers, RAM-relative input/end cursors, exact partial-output
cursor and full 768-byte pixel buffer, deferred DMA1 request and both actual
prescaled quantization tables. Its generated `mdec_state_layout.h` extracts the
real pending-request declaration for tests; it is not an alternate decoder.
All 83 upstream source/license hashes remain unchanged.

The 1,316-byte `MDC1` same-build payload adds a four-byte tag to the data covered
by the prior native freeze. It has no host pointers. Pure inspection accepts
unaligned input and checks native status bits, even ordered RAM cursors within
2 MiB (including a legal one-past-RAM end), aligned partial output within the
selected 15/24-bit block, BUSY/cursor coherence, and the complete deferred DMA
request. A request at physical address zero is valid; inactive requests must
have zero metadata. Active requests require the exact native channel-control
word, nonzero bounded BCR word count and an aligned, mapped RAM destination span.
DMA aliases follow the real pinned `getDmaRam` mapping rather than inventing a
different address decoder. Both quantization tables must be exact products of
a byte upload and the pinned AAN prescale lattice. Invalid values reject before
any decoder field, RAM byte, hardware register or deadline changes.

`pcsx_mdec.c` binds this codec to the production state transaction. Capture
requires a parked exclusively owned initialized interpreter and active write
token; callback/recursive-HLE admission and short-transfer failures remain
checked. Restore preflights a disjoint source through the existing read lease,
validates it completely, then copies the actual decoder globals and rebinds
pointers to the current owned RAM/buffer. It does not initialize/reset a machine,
execute guest code, copy RAM/HW, emit output, complete DMA or reschedule events.
CPU/RAM/HW and event state belong to the future complete restore coordinator and
must already match. The legacy trusted `mdecFreeze` remains covered separately.

Version-10 coordinated capture now uses this participant and checks its typed
payload independently of its CRC. Complete host fixtures occupy 4,926,424 bytes;
the caller record minimum and 50,816-byte coordinator scratch remain unchanged.
FAT16/FAT32 tests run the real decoder in four phases per filesystem: 15/24-bit
partial output with an actual pending completion IRQ and 15/24-bit deferred
output at RAM address zero. Restoring CPU/HW test context and the native payload
reproduces exact pixel bytes and DMA flags. A subsequent coloured AC macroblock
also reproduces exact pixels after live quantization/format/buffer state was
perturbed, proving cached-table continuation rather than reloading changed
source RAM. Maximal real byte uploads and cold zero tables both remain valid.

Malformed tags, status combinations, RAM/buffer cursors, pending controls and
spans, and nonrepresentable quantization values reject with byte-identical
recapture of the different live decoder. Tests retain CPU/Config/RAM/HW/ROM
nonmutation, unaligned record guards, live-arena aliases, active/read-mode
transactions, short writes, recursive CPU and frame/audio/video callback
rejection. Eight managed-CD NTSC/PAL snapshots reject an invalid MDEC RAM end
with recomputed section/header checksums. Every existing device, loader,
ADPCM/XA/CDDA, HLE, MDEC legacy replay and original MIPS picture fixture remains.

The production-only host link now has 50 objects, 276 required exports and the
same 20 explicit pending host imports. Native inventory audits and uploads
`mdec-state-imports.txt` and requires actual codec, transport and lifecycle
bindings while rejecting state heap/file/thread imports. Local strict host,
loader, production-link/import, foreign-source rejection, syntax, whitespace and
modes pass. Native ARM, ARM Linux and complete KPA results follow the push. These
checks cover supported native decoder phases, not arbitrary external files or
general game/movie compatibility; full-machine loading still requires the
remaining participant and cross-field checks.

## Typed SIO, digital-pad and raw-card continuation

`prepare_pad.py` verifies the pinned real pad engine before appending its native
codec. The 908-byte `PAD1` record contains all eight actual 112-byte pad slots,
the shared request position and replug frame. Legacy `padFreeze` omitted the
last two and could lose an unfinished poll. The new capture canonicalizes
saveSize in a local copy; restore assigns the actual private state without
resetting the pad, rereading input or manufacturing a new replug delay.
Analog, lightgun and multitap layouts remain outside this digital-only binding.

`prepare_sio.py` retains the real serial engine, 535-cycle scheduling and card
checksum path. Its 292-byte `SIO1` payload includes the actual 256-byte response,
cursors, phases, address and four SIO hardware words. Pure inspection checks
register masks, cursor/phase-specific bounds, enabled card port and card-sector
limits. Excess clocks before the final read now abort the transaction instead
of advancing outside the native buffer. Normal pad/card read/write fixtures
retain their serial responses and IRQs.

`pcsx_pico_io_capture` combines a 64-byte `NIO1` frontend prefix, two 128 KiB raw
cards, actual SIO and pad records: 263,408 bytes. The pointer-free prefix records
input/connection, slot mask, new-card flags, dirty/exhausted bits and 64-bit save
revisions. Disabled cards have zero payload. Inspection accepts unaligned
records and validates all parts before the component loader can mutate them.
No filesystem/card-format parser interprets game-controlled raw card contents.

`pcsx_pico_io_snapshot_restore` requires parked owned interpreter memory, live
IO with the same enabled slots/native card tokens, no state transaction,
callback or recursive HLE execution, and already restored matching SIO hardware
registers. The component never writes CPU, Config, RAM, HW or event deadlines,
executes emulation, invokes input/output callbacks, or accesses SD. The future
machine coordinator must restore and cross-check those other participants.
Whole source/scratch leases now exclude frontend/card metadata and actual
private SIO/pad arenas as well as existing CPU/GPU/SPU arenas.

Loading a card image always marks every enabled card dirty: its on-disk contents
may differ even when the saved dirty bit was clear. Each new save revision is
max(live,saved)+1 with saturation; an exhausted revision remains dirty and cannot
be acknowledged. Old pending SD completions therefore cannot clear restored or
newer guest writes. Guest-visible new-card flags retain the saved value.
Only persistence of a freshly copied current revision can acknowledge a card.

Version-10 nine-section capture uses this combined participant and its pure
checker, replacing raw sioFreeze/padFreeze for coordinated capture. It rejects
version 7 even with recomputed header CRC. Managed snapshots now occupy
4,926,424 bytes. Legacy trusted freeze entry points remain available; this is
not a full-machine or external-file loader.

Original FAT16/32 tests pause both digital ports and card reads/writes before a
pending IRQ/read. They perturb the real shared pad cursor and card images,
restore CPU/HW separately, then compare every remaining serial byte, exact
card contents, flags and revision behavior. Valid/bad checksums, restored clean
cards, stale acknowledgements, genuine subsequent guest writes and real replug
delay replay are covered. Malformed typed fields, phase/cursor bounds, disabled
slots, hardware mismatch, owned aliases, short/read-mode transactions and
callback/recursive admission reject without replacing the different live
state. Both excess-clock paths run beyond 256 clocks. Eight managed-CD captures
also reject malformed IO fields with valid section/header CRCs. All earlier
core/device/media regressions remain active; fixtures supply no ROM or BIOS.

The production host link retains 50 objects, 276 required exports and 20 pending
host imports. Native inventory audits the real codecs and ownership/lifecycle
bindings and uploads `io-state-imports.txt`; heap/file/thread imports reject.
The 83 source/license hashes and pinned upstream revision are unchanged.
The fully green fallback is
[4481a29](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/4481a29f7efc768eccc320c3c01bfefd07b477a1),
including [firmware/SD and ARM/native checks](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47176444066).
Local strict host, loader, production-link/import, source rejection and syntax/
mode checks pass; new ARM-QEMU/native and full KPA results follow the push.
Neo Geo, PCE, Lynx and the other firmware cores remain in their existing build.

## Typed CD controller, cache and pending device continuation

`prepare_cdrom.py` now extracts the exact source-pinned, pointer-free private
controller layout and appends its native state codec. It retains the actual
command, parameter/response/sector FIFOs, drive state, sub-Q, track position,
attenuators and retry/timing fields. The 35,308-byte `CDR1` payload consists of a
20-byte tag/status header and the actual 35,288-byte controller. `cdr_stat` is
restored from its numeric fields. The synchronous CDDA read buffer is scratch:
each next event fills it completely or stops before using it. It is protected
as a live arena but never persisted as extra device continuation.

Pure inspection accepts unaligned bytes and checks exact sizes/tags, FIFO
sizes/cursors, command/parameter/response bounds, drive/boolean fields, track
counts/lead-out, binary positions and the inactive XA decoder. Current FAT raw
admission still excludes XA audio/Form-2 sectors, so active XA/history records
reject. CDDA and its queued SPU audio retain their real paths. Guest-controlled
parameter/result/data bytes are opaque rather than interpreted as host data.
ResultP retains its actual modulo cursor; it need not be below ResultC after
extra result reads. A consumed FIFO may have an offset above its readable size
while still inside the fixed native transfer array.

`pcsx_pico_cd_capture` combines the tagged 120-byte `NCD1` prefix, 2,352-byte raw
sector cache and actual controller: 37,780 bytes. The prefix contains boot and
identity metadata, cache-valid/LBA, selected data geometry, track/file counts,
a numeric geometry/TOC checksum and a monotonic selection counter. No FAT
handle, host pointer, callback, media filename or ROM staging is serialized.
The checksum includes normalized file spans, clusters and all track/gap geometry;
it does not hash disc contents or authenticate a state file. An invalid cache
contains only zero bytes; a valid cache must satisfy the exact current raw
Mode-1/data-Form-1 header/MSF/subheader contract.

`pcsx_pico_cd_snapshot_restore` admits a disjoint source through the production
state lease, validates the entire participant and requires the same still-open
read-only medium selection and geometry/TOC. A close/reopen, even of the same
file, rejects. Explicit full-machine media-identity validation and rebinding
remain future coordinator work before suspend/resume across sessions or boots.
The component is useful inside the currently owned selection and does not
authorize arbitrary external files. The selection counter saturates instead of
wrapping; no old selection can become current again.

Restore directly assigns the real private controller, cache and adapter
metadata. It never calls legacy cdrFreeze, rereads sectors, normalizes FIFO
geometry, invokes callbacks, reapplies SPU volume, executes a command, or changes
CPU/Config/RAM/HW/event deadlines. Those participants must already match the
saved context. Parked CPU-stage and HLE machines are supported with open GPU/SPU;
transitions, active frame/audio/video/disk callbacks, recursive HLE execution
and any active state transaction reject. State source/scratch leases now also
exclude adapter/cache/status/private CD arenas and the bound FAT volume.

The native pause helper had a concrete minute-borrow error: backing up from
01:00:00 produced 00:60:74. The pinned adaptation changes that second to 59.
An original tiny-disc fixture seeks outside its readable range, observes the
real controller read error, then pauses and verifies 00:59:74. No large disc,
commercial data or test-only CD provider is needed to exercise the boundary.

Version-10 coordinated capture uses this participant and its pure checker,
replacing raw cdrFreeze in the ninth section. It rejects version 8 with a valid
recomputed header CRC. Managed snapshots now occupy 4,926,424 bytes; caller
scratch stays unchanged. Legacy trusted freeze remains covered separately.

Twelve FAT16/32 data cases cover raw Mode-1, raw Mode-2 and cooked Mode-1 in
2048-/2340-byte FIFO modes. They pause a pending GetTN, partially consumed
response, partial PIO/DMA and pending DMA completion, delayed GetID response,
and unacknowledged sector delivery with a newer cached sector. After perturbing
actual controller/cache state, they restore CPU/HW separately and compare real
remaining result/data bytes, RAM output, IRQs and DMA registers. Restore and
cache-based continuation execute with every SD read blocked. Cache-miss restore,
wrong selection/TOC/reopen, malformed fields, owned aliases, short/read-mode
transactions and recursive/callback admission are covered without replacing a
different live controller. Existing CDDA tests also perturb and restore active
Play continuation before the next real event across all seven single/split-file
and stored/virtual-gap layouts, retaining actual PCM/autopause/lead-out checks.
Eight managed-CD captures reject bad typed CD metadata even with valid CRCs.
All prior device/media/core regressions and the 83 source/license hashes remain.

The production host link retains 50 real objects, now 276 required exports and
20 explicit pending host imports. Native inventory audits the real codecs,
lease and lifecycle bindings and uploads `cd-state-imports.txt`; heap/file/thread
imports reject. Strict local host, loader, production-link/import, foreign-source
rejection, syntax, whitespace and modes pass. Actual ARM-QEMU/native and full
firmware/SD results follow this push. The fully green fallback is
[4481a29](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/4481a29f7efc768eccc320c3c01bfefd07b477a1),
including [all core checks and firmware/SD packaging](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47176444066).
Neo Geo, PCE, Lynx and the other firmware cores retain their existing code/builds.

## Typed root counters, raster progress and timer IRQ continuation

`prepare_counters.py` checks the pinned `psxcounters.c` hash and each adaptation
anchor before binding its real engine. The exact native frame/line calculations
now have parameterized helpers, allowing pure saved-context inspection without
reading or temporarily changing live Config. Native approximate pixel/HSync
rates and existing raster behavior are otherwise retained; this does not add
hardware-accurate synchronization modes or general game compatibility.

The 160-byte `TMR1` record contains the actual four 28-byte Rcnt objects, public
HSync count, previously omitted private HSync step, and an independent 32-byte
CPU/Config/frame/deadline context. It preserves target/overflow phases,
interrupt masks, one-shot latches, native rates, cycle starts and periods.
Reserved words and exact native sizes are checked. The CPU section still owns
frame_counter, event bits and deadlines; their duplicate timer context is
cross-checked rather than used to overwrite CPU state.

`pcsx_pico_timing_snapshot_check` is unaligned-safe and pure. It validates the
saved region and effective explicit/inherited fractional setting, native rates,
IRQ masks, counter/latch flags, exact target/overflow periods, both reachable
raster phases and their HSync step/base period. It checks the root event against
saved CPU scheduling, accepts 32-bit wrap and already due work, and rejects
artificial catch-up more than one quarter second late. A native sync-mode
Rcount0 query may move its cycle start forward without rescheduling; the saved
CPU deadline is allowed to be conservatively early, but never later than the
earliest represented counter. Stopped counter arithmetic retains its native
modular representation and does not participate in active scheduling.

`pcsx_pico_timing_snapshot_restore` leases a disjoint source, checks it against
the already restored live CPU/Config/frame context, then assigns only real
counters, HSync count and private raster progress. It does not call legacy
psxRcntFreeze, recalculate deadlines, dispatch events or produce frame/audio
output. CPU/Config/frame, RAM/HW and event state remain owned by the caller.
Frame/audio/video/CD callbacks, transitions, recursive HLE execution and an
active state transaction reject. State source/scratch leases now also exclude
actual counters, HSync statics and frame_counter. External-file and complete
machine loading remain unavailable until CPU/Config, cross-field and media
identity/rebind validation and the restore coordinator are complete.

The native stopped-counter sentinel UINT32_MAX previously made its wrapped
period appear signed-overdue, repeatedly scheduling the current instant. The
adapter excludes stopped timer 2 from active deadline selection and counter
updates. Tests show both stop modes keep a future root deadline, remain unchanged
while another timer fires, then resume correctly under the eighth-clock mode.
A separate local mutant using the exact former scheduling fails that regression;
the actual source and all positive tests retain the correction.

FAT16/32 tests replay 56 timer traces across NTSC/PAL and both fractional choices:
one-shot/repeated IRQs, target/overflow, pixel/HSync/eighth-clock rates, pending
work, 32-bit wrap and conservative sync-query deadlines. After changing real
counter and private raster state through MMIO and the retained trusted legacy
loader, they restore CPU/HW separately and compare exact subsequent counter,
IRQ, CPU and HW results. Latched one-shot state suppresses the next IRQ while
repeated mode still generates it. Sixteen stopped-timer cases and sixteen raster
configurations exercise explicit/inherited frame timing, both raster phases,
actual frame/video/silent-PCM callbacks and frame advancement. Malformed fields,
wrong contexts, unsafe old epochs, aliases, short/read-mode transactions and
callback/recursive admission reject without replacing a different live state.

Version-10 coordinated capture replaces raw psxRcntFreeze in section three with
this participant and compares it to the independently saved CPU/Config/frame
prefix. It rejects version 9 even with valid framing CRC. Eight managed-CD
captures reject a zero period or changed timer frame despite recomputed section
and header CRCs. Complete fixtures occupy 4,926,424 bytes; caller scratch is
unchanged. All earlier core/device/media tests and 83 upstream hashes remain.

The production host link retains 50 real objects, now 276 required exports and
20 explicit pending host imports. Native inventory audits the real codec,
transport and lifecycle bindings and uploads `timer-state-imports.txt`; heap/
file/thread imports reject. Strict local host, loader, production-link/import,
source rejection, syntax, whitespace and modes pass. Actual ARM-QEMU/native and
full firmware/SD results follow this push. The fully green fallback is
[4481a29](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/4481a29f7efc768eccc320c3c01bfefd07b477a1),
including [all core checks and firmware/SD packaging](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47176444066).
Neo Geo, PCE, Lynx and the other firmware cores retain their existing code/builds.

## Typed CPU/Config checkpoint admission

`pcsx_cpu.c` now owns section one's actual serialized CPU prefix up to (but not
including) `psxRegisters.ptrs`, followed by the real `PcsxConfig` and frame counter.
It uses the source-pinned types directly, with no substitute CPU or copied host
pointers. The version-10 wire layout and 4,926,424-byte fixture are unchanged.
The coordinated capture calls the real BEFORE_SAVE notification first, then
this bounded participant and the existing actual cache participant. Whole-record
inspection now invokes its pure typed check before deriving the independent
CPU/Config/frame context for timer and SPU validation.

The unaligned-safe checker rejects nonzero r0, misaligned instruction PC,
unsupported stop/branch states, HLE recursion or desktop BIOS hooks, invalid delay
selectors and any unflushed delayed load. It checks reserved native fields,
fractional instruction-cycle residue, exact Config-derived cycle step, supported
native exception Cause bits/codes and the actual RAM hook address mask. Writable
CP0 registers including SR/PRid, unaligned exception EPC/BadVAddr, GPR/GTE words
and the last opcode remain guest data. It does not impose invented host enum or
address restrictions on them.

Config validation checks every boolean and tri-state setting, region/CPU/boot
selectors and all eleven bounded text fields. HLE/interpreter is required;
desktop terminal I/O and CHD precache are unsupported in this native profile.
Both cycle multiplier choices must be 100..32767, preventing the pinned signed
0x10000 multiplication from overflowing and satisfying its minimum-cycle
assertion. The exact override rule is retained. GPU timing overrides are bounded
to 0..two PSX seconds for this checkpoint profile.

Active event bits must fit the actual dispatch table. Every active deadline must
match its native start/duration record, with nonnegative signed durations and no
more than a quarter-second of overdue work. The root event also matches both
CPU root-counter fields. The next timeslice may be conservatively early or due,
but cannot skip a future pending event or exceed the real one-second scheduler
horizon. Two-second CD lid delays are valid. Arithmetic preserves 32-bit wrap;
inactive event slots and completed GTE/mul/div/GPU busy stamps may be ancient.
Unused event slots outside the real dispatch table must stay zero. Device/HW
compatibility of these CPU fields is still a coordinator responsibility.

The source-pinned interpreter adapter additionally exposes a read-only native
binding predicate over its private fetch, execute, breakpoint, stall and COP
dispatch. Capture rejects a valid-but-unapplied Config or SR, recursive HLE,
callbacks, wrong/read-only/short leases and detached memory before publishing a
prefix. It does not call ApplyConfig, execute guest code, rebuild events, open
files or allocate memory. Pure inspection reads only the supplied bytes and
works independently of a different live CPU/Config. CPU component restoration
is described below; this does not authorize an external-file or complete machine
load.

The existing original FAT16/32 managed-CD boot fixtures now test this participant,
including every boolean, unterminated/maximal text fields, signed multiplication
bounds, writable guest fields, exception states, wrapped/overdue/two-second
scheduling and eight actually applied cache/precise/stall profiles. Unapplied
live Config/SR rejects without writes; all CPU, Config, frame and cache state is
preserved after the tests. Each of eight managed captures runs 153 pure checks
and eight applied native profiles. Short capacities at all three transfer
boundaries retain the transport's sticky failure without a successful extent;
recursive whole capture rejects before even normalizing the CPU.
Twelve whole-container corruptions recompute the
section and header CRCs and still reject before touching live state. A local
negative-control coordinator with CPU typed admission removed accepts those
corrupt bytes and fails the new regression, proving the production integration
is exercised. All earlier
timer, GPU/SPU/HLE/SIO/MDEC/CD/media/loader regressions and 83 upstream hashes remain.

The production host link now contains 51 real objects and requires 280 exports,
with the same 20 explicit pending host imports. Native inventory requires the
real CPU participant/binding exports and coordinated snapshot imports, audits
`cpu-state-imports.txt` for forbidden execution/configuration/heap/file/thread
providers, and uploads that evidence alongside the existing device audits.
The fully green fallback is
[b706605](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/b706605a1482eec7526c90085d0a2bd22dfb0658),
including [ARM-QEMU, native ARM, Neo Geo and firmware/SD packaging](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47190133032).
Actual ARM and full-image results for this change are checked after the push.

## Checked native CPU/cache component restoration

`pcsx_pico_cpu_restore` accepts section one only: the existing CPU/Config/frame
prefix immediately followed by the actual 5,120-byte interpreter cache. The
version-10 framing, nine sections and 4,926,424-byte complete fixture do not
change. Callers must already have checked the build/media identity, keep the
bytes stable under the parked exclusive owner, and restore matching RAM/HW,
timers and all other participants before executing again. This remains a
component operation, with no machine/file load entry point.

The complete span first passes transport ownership/alias admission and both
pure typed CPU and cache validators. Wrong lengths, wrapping spans, core-owned
sources, malformed fields/cache tags, HLE recursion, active transactions and
runtime/video/audio callbacks reject before any CPU/Config/cache/frame change.
`pcsx_pico_memory_bound` additionally verifies that RAM/PIO/HW/ROM and both LUT
pointers still match this owner's original arena plan. Foreign current maps do
not reach interpreter configuration or LUT writes.

The source-pinned interpreter participant checks its fixed notification/config
binding and legal current stall-table alternatives before its first write.
It copies only the pointer-free CPU prefix and real Config, applies the actual
interpreter configuration, issues AFTER_LOAD_STATE and restores the actual RAM
write isolation from saved SR. Native notifications clear subcycle/load-delay
fields and can invalidate cache. A final exact prefix copy and cache installation
after all notifications retain the saved subcycle residue, delay selector,
exception/branch state, deadlines and cached instructions. The wrapper restores
the saved frame counter. Every current owned host pointer survives; native fetch,
execute, breakpoint, stall and COP dispatch are rebuilt from the validated saved
settings. No guest instruction, event dispatch/rebuilding, I/O, allocation or
frame/audio callback runs during this component operation.

The private cache, dispatch tables, psxInt table/pointer and wrapper transition
flag now participate in every bounded SaveFuncs source/destination lease. This
also prevents a source from being overwritten by configuration or cache rebuild
during the native copy. All previous CPU capture/inspection and device arena
protection remains in place.

Original MIPS fixtures exercise eight cache/precise/stall profiles, both actual
RAM write-isolation states and both ordinary/wrapped clocks: 32 exact continuations
on each of FAT16 and FAT32. They execute real GTE NCLIP, stalled/nonstalled MFLO,
delayed loads, stores, pending root-counter IRQs, SYSCALL exceptions, a bounded
original guest exception handler and RFE. The handler resumes EPC for interrupts
and EPC+4 for SYSCALL. For cached cases the RAM opcode intentionally differs from
the actual cached opcode. After changing live CPU, Config, dispatch, cache,
clock/frame and LUT isolation, matching RAM/HW are restored by the caller before
CPU restoration and the separate typed timer restore. Subsequent CPU/cache/timer
bytes, guest data and HW must exactly match the control trace. Restore itself
preserves RAM/HW/counters and emits no frame. Bad fixed bindings/maps and invalid
CPU/cache/alias/transaction/recursive/callback cases preserve different live state.
A local negative control that omits the final post-notification cache installation
fails the unchanged regression; the production participant retains the copy.
All existing original CPU/device/media/managed-CD capture tests remain enabled.

The production host link still contains 51 real objects, now with 285 required
exports and the same 20 explicit pending host imports. Native inventory requires
the new checked rebind, private overlap and owned-map participants, and audits
the wrapper/transport imports through the existing uploaded evidence.
The fully green fallback is
[c74a481](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/c74a481a27397c2d2f78184278e192a26b9c7696),
including [ARM-QEMU, native ARM, Neo Geo and firmware/SD packaging](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47200990881).
Actual ARM and full-image validation of this change follows its push.

## Joint CPU/cache/memory admission and Neo Geo build dependencies

`pcsx_pico_cpu_section_check` now validates the complete CPU/Config/frame/cache
section as one pure participant, used by both coordinated inspection and CPU
restoration. It retains all existing typed prefix/tag checks and also requires
the actual all-ones cache image when saved Config disables instruction caching.
A correctly slotted tag or hidden data under an invalid tag is individually
well formed, but incompatible with that applied native mode. The check reads
saved Config only and accepts unaligned input; it never consults/rebinds the
live CPU or cache.

The coordinated checker now requires the exact 0x2a0000-byte RAM/PIO/HW/ROM
section, before reading its hardware context. CRC-valid shorter/longer memory
images with all later offsets repaired no longer pass. Saved CPU Cause.IP2 is
checked against saved I_STAT/I_MASK: an asserted CPU bit needs masked hardware
or the native HLE-return phase. Device IRQ assertion can precede irq_test, and
HLE StopRCnt clears I_MASK directly without irq_test; both legitimate lazy
latch phases remain accepted. No IRQ test, normalization, guest code, output
or state mutation runs during inspection. These checks are partial cross-field
validation, not complete DMA/device/ROM compatibility or file-load permission.

Eight original managed-CD captures across FAT16/32 now reject repaired-CRC memory
extent, cache-mode and impossible IRQ pairs. They accept matching hardware,
lazy assertion and HLE-return lazy clear, even with different live hardware.
Both original CPU prefix and cache tag validators are shown to accept the
individually valid fields of the rejected pair. The checked CPU restore uses
the same joint validator and preserves different live state on rejection.
All prior 64 MIPS continuations, 153-check CPU suites, device/media fixtures and
83 pinned source/license hashes remain. The production link retains 51 real
objects and 20 pending host imports, now requiring 286 exports. Version 10,
section count, whole fixture size and scratch requirements stay unchanged.

The [80fc948 integration run](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47212390749)
passed host, ARM-QEMU and native PS1 checks. Its Neo Geo dependency was cancelled
in the 20-minute toolchain installation, while fetching recommended
libstdc++-arm-none-eabi-newlib (347 MB); the firmware job therefore did not run.
The reusable Neo Geo workflow now installs only requested dependencies, keeps
newlib and ARM Linux development headers explicit, and uses three APT retries
with 30-second idle/connection timeouts. Its native and runtime builds are C;
all build/QEMU/FAT/SD/newlib tests, job limits and packaging gates are retained.
The main firmware's explicitly requested C++ dependencies remain unchanged.
The last fully green firmware fallback is
[c74a481](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/c74a481a27397c2d2f78184278e192a26b9c7696),
with [its complete firmware/SD build](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47200990881).
Actual pipeline results for this repair and integration follow the new push.

## Trusted same-selection machine restore

`pcsx_pico_snapshot_restore` now connects all nine version-10 sections to their
real backend restoration paths. This first complete in-memory coordinator accepts
only trusted records produced by this backend/build while the selected CD is
still open. The caller parks the interpreter and retains exclusive ownership of
the machine, record, identity and scratch throughout the call. It does not open
files, allocate memory, execute guest instructions, produce video/audio/frame
callbacks or rebind media.

Before the first destructive write it admits the whole source and expected
identity through the existing owned-span transport, checks disjoint 64-byte-aligned
scratch, validates every section and framing/build/media CRC/identity, then checks
live memory/CPU dispatch, GPU quiescence, SPU readiness, card-slot mask and exact
CD selection epoch plus geometry/TOC. The pure inspector also now binds saved
Config card tokens to the saved mask, and the saved SIO registers to saved HW.
Unaligned source records remain supported. Bad CRCs, identity/context mismatches,
foreign source/scratch aliases and pending GPU image transfers preserve the live
CPU/Config, memory, output and transport state.

The mutation order is RAM/PIO/HW/generated ROM, CPU/Config/clock/cache, GPU, SPU,
HLE services, MDEC, SIO/pad/cards and CD. It reapplies the exact saved CPU/cache
following native device notifications, then installs the checked root-counter
and raster continuation. No host pointers or callbacks come from the record.
Enabled cards become dirty with monotonic revisions, invalidating stale
persistence acknowledgements. A backend failure after mutation stops execution
and closes runtime, CD, IO, GPU, SPU, HLE and owned memory. `PCSX_SNAPSHOT_COLD`
reports successful cold cleanup; `PCSX_SNAPSHOT_ENGINE` requires the caller to
finish closing and never resume a mixed machine. Cleanup discards only in-memory
card buffers; it never writes storage, so callers must persist outstanding card
changes before starting a load if those changes must be retained.

Eight original fixtures cover FAT16/32, PAL/NTSC and split-file raw/cooked CUE
media. They retain a pending SIO IRQ/partial digital-pad request, original green
VRAM pixels and nonzero generated queued XA/CDDA PCM. Immediate recapture matches
all guest bytes; two frame wraps, actual digital-pad MMIO continuation, video
pixels/metadata, PCM samples, frame notices and all nine recaptured sections
replay exactly, excluding only documented monotonic card bookkeeping. Rejection
cases exercise real preflight, including CRC-valid saved Config/SIO-HW conflicts,
a different media epoch and live card-slot/GPU-transfer mismatches. A probe-only
GNU linker wrapper injects a GPU load failure after RAM/CPU installation and
verifies every device and memory closes; a cold reopen permits later fixtures.
The production object contains neither that wrapper nor test fault hooks.

Version 10, nine sections, the 4,926,424-byte fixture and scratch requirements stay
unchanged. The production inventory requires 294 exports from the same 51 real
objects; host providers remain the same 20 imports. No external-state-file,
reopened-media, pending-GPU or general game compatibility is claimed. Full
CPU/HW DMA-device agreement and generated-ROM semantic checks still need more
work before accepting external state bytes.

Both workflows for the parent
[01dd160](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/01dd16033e3daa559c2cd616c8ed800524a2fff6)
are successful, including the complete
[firmware/SD build](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47221170493)
and [Neo Geo probes](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47221170281).
That parent is the fully green fallback for this machine-load integration.
Its actual ARM/QEMU/native/firmware results follow the new development push.

## Bind machine loads to the prepared HLE ROM

The same-selection coordinator now additionally compares the entire saved 512 KiB
generated ROM against the current prepared HLE ROM before the first destructive
copy. A CRC-valid foreign ROM, or a different live ROM, returns IDENTITY while
preserving CPU/Config, RAM/PIO/HW/ROM, callbacks and transport. In the pinned backend
only cold HLE preparation creates that ROM; the desktop legacy freeze code stages
state in ROM, but our typed participants deliberately never call that path. This
binds a trusted same-session load to its actual prepared HLE context. It does not
claim canonical semantic validation of externally supplied ROM/state bytes.

All eight original FAT16/32 PAL/NTSC raw/cooked CUE machine fixtures now reject both
saved-ROM and live-ROM mismatches, including a saved image with repaired CRCs that
passes the nonmutating inspector. The full two-frame/pad/visible-pixel/nonzero-PCM
replay, cold-failure cleanup and prior component suites remain enabled. The native
ABI inventory, section layout, version, sizes and pending providers are unchanged.

[02b7174](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/02b7174f3d98c7cde02732e200bd1c2247554ada)
published the coordinator and passed the full local host/loader and production-link
checks. GitHub had not created a run/check suite for that push when this follow-up
was prepared, despite the active workflow and matching cores/** push filter. The
fully green fallback remains 01dd160 and its linked firmware/Neo Geo runs above.
First verify the actual new push runs and fix any concrete CI failure; then extend
pending CD/MDEC/card-write replay and cross-device event validation as below.

## Bind CD machine loads to saved CPU command and DMA events

The version-10 inspector and therefore the machine restore preflight now call
`pcsx_pico_cd_snapshot_context_check`. It retains the full typed CD inspection and
adds a pure check of the actual native controller against the saved CPU event
mask and DMA3 delay, rather than consulting the different live CPU. A command or
busy controller without an outstanding result IRQ needs its saved CDR event.
Pending DMA3 completions must have 1..65536 words at the pinned 24 cycles per word.
The generator verifies the native DMA clock anchor in addition to its source hash.
Neither the record format nor any serialized payload changes.

This check deliberately accepts the native IRQ-blocked phase: cdrInterrupt can
consume a pending command/second-response event while an earlier result IRQ is
held, and guest ACK then re-arms it. It also retains inactive timestamp history
and a pending completion after the guest clears DMA CHCR. There is no invented
CHCR/event equivalence, device reset, event reconstruction, output or disk read
in this inspection. The guarded component CD restore contract is unchanged;
the complete machine coordinator adds the saved-CPU context before mutation.

Five original CD checkpoints per existing FAT16/32 PAL/NTSC raw/cooked CUE fixture
now pass through the real whole-machine capture/load path: pending two-part GetID,
its expired second-response event while the first IRQ is held, a partially consumed
second response, a partially drained data FIFO with DMA3 completion pending, and
a guest-cancelled DMA with its real event still pending. All 40 checkpoints use
unaligned source records, forbid every SD read during load, and compare the actual
reply bytes, DMA/IRQ results, all nine recaptured sections and synchronous output
traces after continuation. Only the documented monotonic card bookkeeping differs.
They execute the actual MIPS interpreter, rather than editing the live clock or
hand-calling device interrupts. The DMA fixture explicitly acknowledges old DICR
flags before enabling the channel/master IRQ, so retained flags cannot impersonate
a new completion in the cancelled-transfer case.

Repaired-CRC records with independently valid CPU and CD payloads now reject if a
runnable command lacks its CPU event, an unscheduled held command loses its result
IRQ, or an active completion has zero, fractional-word or excessive delay. Rejection
preserves live CPU/Config/RAM/HW/ROM, callbacks and transport. Inactive arbitrary
completion stamps and real held-IRQ/cancelled-DMA checkpoints remain accepted.
The prior frame/pad/visible-pixel/nonzero-PCM replay, ROM binding, cold-failure
cleanup and device suites remain enabled. The native inventory requires 296
exports from the same 51 real objects; host providers remain the same 20 imports.
This is bounded trusted same-selection loading, not arbitrary external state-file
validation or a claim that every cross-device DMA/IRQ relationship is covered.

The parent
[a9bde55](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/a9bde55b197bd86e2acb9666979bf839faddd8a3)
is now the fully green fallback: its
[complete integration run](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47242377193)
passed host, ARM-QEMU, native ARM, Neo Geo and firmware/SD packaging, including the
42,047,102-byte package. Its initial CI start delay resolved without changing any
workflow gates. Actual native/ARM-QEMU/firmware results for this CD integration
follow the new push.

## Bind MDEC machine loads to saved CPU completion events

`pcsx_pico_mdec_snapshot_context_check` now joins the complete machine inspector
before any destructive load. It keeps the existing typed decoder/quantizer check
and checks saved CPU MDEC input/output event delays through a bounded pure native
helper. Input table DMA uses 1..524288 words/cycles; output uses the actual pinned
formula, 1024 + 14 cycles per word, within the same 2 MiB maximum. An output event
requires a busy decoder. The source hash and both actual scheduler anchors are
verified, and the helper uses the native delay/rate macros. Neither version 10
nor the nine payload layouts change.

This retains genuine native phases: output deferred until input arrives, BUSY
with buffered pixels after a completion, a completion still pending after the
guest cancels CHCR, and arbitrary inactive timestamps. It does not derive new
events from HW, run the guest, normalize the clock, or inspect a different live
decoder/CPU. Component restoration still copies only decoder state after the
coordinator restores CPU/RAM/HW; no new arbitrary-file restore permission exists.

Four checkpoints per FAT16/32 PAL/NTSC raw/cooked CUE fixture now pass through
the real nine-section capture/load path: a deferred output at physical RAM zero
while quantization-upload completion is pending, a four-byte partial output with
completion pending, that buffered output after completion, and guest-cancelled
output with its completion still pending. All 32 use unaligned records and forbid
every SD read and output callback during load. Real MMIO and the MIPS interpreter
complete DMA and latch channel IRQs; the tests never edit live clocks or directly
call completion handlers. Input ends legally one past 2 MiB RAM. Original grayscale
and later coloured RLE vectors prove exact 15-/24-bit pixels, destination guards,
and restored cached quantization tables even when saved RAM holds different table
bytes and the live decoder has another format/quantizer/partial stream.

Both continuations then cross actual frame/audio events and finish the saved pad
transaction. All nine recaptured sections, visible output and nonzero PCM traces
match, except the already documented monotonic card bookkeeping. Repaired-CRC
CPU records with individually valid CPU and decoder payloads reject zero/overlong
input delays, zero/too-short/fractional-word/overlong output delays, and output
completion on a non-busy deferred decoder. Rejections preserve live CPU/Config,
RAM/HW/ROM, output and transport. Inactive stamps and native cancelled CHCR still
pass; boundary clock checks include the largest legal DMA.

The complete host suite passes with all prior component, 40 CD, frame/PCM,
ownership and cold-failure checks enabled. The production-only host link retains
51 real objects and the same 20 external imports; inventory now requires 298
exports. Actual ARM-QEMU, native ARM and firmware/SD results follow this push.
The fully green fallback and its complete build are linked at the top.

## Bind SIO machine loads to saved byte events and pending card writes

The nine-section preflight now calls `pcsx_pico_io_snapshot_event_check` before
installing any saved RAM/CPU state. Alongside the existing Config/slot/HW and typed
SIO checks, it validates a pending SIO event against the actual fixed native byte
clock. `prepare_sio.py` verifies all nine scheduling anchors and exports a pure
helper using the pinned `SIO_CYCLES` macro (535). Guest baud and mode are retained
but this engine does not derive its byte clock from them. A serial transaction
can legitimately outlive its consumed event; inactive timestamps and separately
acknowledged SIO-status/I_STAT IRQ latches remain accepted. No event is rebuilt,
and neither version 10 nor any payload layout changes.

Typed write-state admission now also checks the actual 5c/5d/final reply tail.
Only success 47 or checksum failure 4e is possible, and failure cannot precede
the received checksum. These are native reply invariants, not a reconstruction
of card data, a speculative card commit, or permission to load external files.
The component restore still leaves CPU/HW/event installation to the coordinator.

Four checkpoints per FAT16/32 PAL/NTSC raw/cooked CUE fixture now go through the
real coordinated loader: a partial card write with a pending byte event, that
partial transfer after event consumption and I_STAT acknowledgement, a successful
write just before reading its final commit status, and a checksum-rejected write
at the same boundary. All 32 use unaligned records and cover both card slots.
Real MMIO and the interpreter advance each byte/IRQ; the fixtures never change
live CPU clocks or directly call SIO interrupt handlers. Different guest baud
values still produce the pinned fixed event delay.

Before each checkpoint both cards are actually persisted through the FAT adapter
and acknowledged, so the first continuation proves that only a successful final
status read creates a new revision. A different live write is then completed and
persisted with its acknowledgement held across the load. Loading restores the
saved card/serial/input bytes, marks both enabled cards dirty with newer revisions,
and rejects both saved and formerly current persistence acknowledgements. Valid
continuation creates exactly one further revision; checksum failure creates none.
No SD read, SD write or output callback is permitted during the load itself.
Replies, both raw cards, all nine recaptured sections and subsequent real pad,
visible-frame and nonzero-PCM continuation match; only monotonic card bookkeeping
is normalized for the comparison.

Repaired-CRC records with independently valid CPU and IO payloads reject wrong
pending byte delays. Impossible write replies and pre-checksum rejection also
fail. Rejection preserves CPU/Config/RAM/HW/ROM, card bytes/revisions/dirty flags,
output and transport. Inactive arbitrary SIO clocks and the real split-ACK state
remain valid. The prior 40 CD, 32 MDEC and all component/ownership/cold-failure
suites stay enabled. Host regression and production-link checks cover 300 required
exports in the same 51 host production objects and the same 20 external imports;
actual ARM-QEMU/native ARM/firmware results follow the new push.

## Own the native CPU lifecycle before linking an overlay

`prepare_r3000a.py` verifies the same pinned CPU source hash and function boundaries
before binding its legacy lifecycle entries to production services. CPU init,
exception/GTE and IRQ code are retained. The no-argument `psxReset` cannot provide
font scratch, region, device arenas or selected media: it now latches a lifecycle
fault and stops without running a desktop/real-BIOS bootstrap or mutating guest
registers/memory. Explicit cold HLE preparation remains the supported reset path.
`psxShutdown` now uses `pcsx_pico_machine_close(0)` and latches the same fault if
that checked close rejects; neither entry silently succeeds through a stub.

The new production close coordinator preflights parked exclusive CPU ownership,
the exact owned map, every callback/device transition, CPU recursion and active
state transactions before the first detach. Normal close rejects dirty cards
without changing any participant. Only explicit discard/fatal recovery can skip
that persistence requirement. Successful close detaches runtime, CD, cards, GPU,
SPU and HLE in dependency order, then clears/releases the owned CPU arena. It does
not allocate, execute the guest, access disk or deliver callbacks. Unexpected
cleanup failure reports ENGINE and stops; callers must retain arenas until cleanup
finishes. Complete close is idempotent and a later cold open remains explicit.
The snapshot coordinator's existing fatal-load cleanup now calls this same path.

Production legacy reset is tested for exact guest CPU/Config/RAM/HW/ROM preservation
apart from the documented stop/fault latch; rebinding clears the latch but never
resumes the CPU. All eight complete-machine fixtures reject invalid discard,
unparked/recursive CPU, a foreign CPU binding, dirty cards and an active state
transaction without changing the nine-section record. Dirty legacy shutdown
leaves every device and card attached, reports its fault, and preserves that
record after explicit rebind while still parked. Actual frame, video, audio and
CD-read callbacks also reject close. The shared FAT test reader additionally sees
ordinary parked card persistence, so callback-close assertions apply specifically
inside actual owned CD work.

Four PAL/NTSC FAT16/32 full-machine exits persist and acknowledge both cards,
then execute the production `psxShutdown` entry with all devices live. No disk read,
write or output callback occurs during teardown; every participant closes, the
owned CPU arena is zeroed, repeated close succeeds and cold memory reopen works.
The existing eight injected post-mutation snapshot failures use the new explicit
discard coordinator and still cold-close correctly. All 40 CD, 32 MDEC, 32 SIO/card
and previous component/ownership suites stay enabled.

The production link now includes 52 host objects and 304 required exports.
`BiosBootBypass` and `MiscShutdown` are no longer unresolved imports or aborting
probe providers. Host external providers drop from 20 to 18; the native ARM result
is verified by CI after this push. Inventory additionally checks actual CPU and
machine-close import bindings and rejects those desktop lifecycle symbols.
The new generator rejects an altered CPU source before producing output.

## Link and execute the actual freestanding PS1 overlay

ABI 5 (`ps1_blob_abi.h`) exposes fixed-width ARM32 soft-float requirements,
private-runtime initialization, direct EXE or selected CD/HLE/AV open, bounded
frames, optional raw cards, checked persistence, one trusted snapshot, cold reset
and close. The caller retains
four distinct aligned CPU/SPU/GPU/font arenas, optional card staging storage, the
FAT volume and synchronous callback contexts. Heap, image, live arenas and input
metadata are excluded from conflicting spans before mutation. Reentry rejects;
execution failure parks until close. Initialization binds a bounded private newlib
heap; no process heap or host filesystem fallback exists. Optional FAT writes go
through the host's synchronized writer rather than creating a second LK writer.

`build_blob.py` links all production machine objects, real FAT/exFAT readers,
private runtime, newlib/libm/libgcc and the ABI entry as one fixed-address image.
It requires zero unresolved symbols, the actual interpreter/state/lifecycle and
FAT definitions, and no probe/wrapped device providers. `blob.ld` retains static
initializers, emits the exact 20-byte header and bounds load/BSS span to the
shared 16 MiB overlay slot. The build records layout and SHA-256 alongside ELF,
map, exports and empty import inventory. This artifact is not flashable firmware.

`ps1_core_loader.c` uses the real firmware `core_file_load` after exact file/header,
entry, span and ABI checks, then validates the returned export table and every
function pointer inside loaded code. Its current SD path is `/cores/pcsx-rearmed-pico.blob`.
It does not add PS1 menus, reserve hardware memory or automatically package an
unfinished core into the user firmware.

The host and ARM-Linux linked-boundary tests open original generated EXEs on
FAT16/FAT32 and run PAL/NTSC HLE, actual MIPS MMIO, green VRAM output and a looping
ADPCM voice. Frame completion follows the actual EmuUpdate notice, not an early
raster wrap; otherwise startup can stop before valid SPU delivery. The checks
cover alignment/overlap, private-heap protection, missing/malformed files, failed
open cleanup, duplicate initialization/open, callback reentry, no guest SD writes
when cards are disabled, clean close, cleared CPU arena and reopen. All earlier production suites remain.

The native job additionally compiles a separate ARM-Linux host without the PS1
engine, loads the exact freestanding file from FAT through the firmware loader,
and executes that same ABI under QEMU. The Linux host must contain no interpreter
or production CPU-memory definitions. Thus the intended native test cannot pass
by accidentally linking the engine into its runner. The green fallback above
proved actual native flat execution for selected-CD/cards/snapshot ABI 4. ABI 5
repeats that gate with checked cold reset; local linked-boundary coverage
does not substitute for the new native ARM-QEMU result.

The existing trusted same-selection state coordinator is now exposed through a
leased snapshot below, alongside checked cold reset. External/reopened-media
state loading still needs its separate validation and rebind coordinator. KPA ownership, worker/audio/video hardware and both menu themes are
also still pending, as is Saturn. No commercial ROM or BIOS is included.

## Selected CD boot through the executable overlay

ABI 2 introduced `open_cd` in a 36-byte ARM32 export table. ABI 3 preserves this
entry with the extended memory descriptor below. The on-disk header, linker,
export table and firmware loader now require version 5; old images reject before
execution. The loader validates every function pointer. `open_exe` remains
available alongside selected CD boot.

Both entries use the same arena/metadata/heap/volume admission and exclusive
synchronous open/close state. `open_cd` binds the selected FAT `.iso`, `.bin` or
`.cue` using the production CD/TOC parser, opens the real runtime/devices and
arms the immutable HLE ROM reset-vector trap. The actual interpreter executes
the trap to inspect SYSTEM.CNF, load its EXE and publish guest PC/GP/SP. Frames
are admitted only after `PCSX_CD_BOOT_COMPLETE`, no boot/runtime error and an
unstopped CPU. The CPU then parks until a frame is requested. PAL/NTSC and
fractional timing are explicit cold-open arguments; no live automatic retiming
or new game compatibility is claimed.

The API remains busy throughout all FAT reads and AV callbacks. Malformed media,
missing CUE sources and partial executable body reads close the complete owned
machine cold before another open is accepted. Failed cleanup retains a parked,
failed session requiring close; it never exposes partially loaded RAM to frames.
Normal close uses the coordinator's dirty-card policy. CD execution with cards
disabled requires no guest SD write; enabled cards use the checked path below.

`blob_test.c` now creates an original ISO primary tree, SYSTEM.CNF and the same
original graphics/ADPCM MIPS program in cooked ISO, cooked CUE, raw Mode-1 CUE and
raw Mode-2 BIN forms. All four selected paths boot and deliver real pixels and
PCM for PAL and NTSC on FAT16 and FAT32. A reader fault at the second text block
proves the first block reached RAM, then checks full cold cleanup and successful
reopen. Invalid ISO, missing CUE file, bad arguments, duplicate open and EXE/CD
exclusion are also exercised. The native test loads the exact new blob; it does
not link an alternate machine into its Linux runner. All earlier production
state/device/boot tests and their limits remain enabled. No real ROM or BIOS
asset is present.

## Optional memory cards through the executable overlay

ABI 3 adds `card_work` to requirements and four fields to the open-memory
argument: `card_work`, `card_work_bytes`, `card_enabled` and `card_create`.
The two masks address slots 1/2 as bits 0/1; create must be a subset of enabled.
All fields stay zero for disabled cards. Enabling either slot requires a separate
16-byte aligned 256 KiB staging arena, protected against the CPU/SPU/GPU/font
arenas, image, private heap, volume and argument metadata. Retain all arenas and
the FAT volume until close; a cleanup failure retains ownership. Requirements
cannot overwrite live card staging or the retained volume. ARM32 descriptor and
export sizes are checked at compile time; the current header/linker/loader agree
on ABI 5 and its extended requirements/exports.

Every enabled non-create slot must load exactly 128 KiB from
`/saves/ps1/CARD1.MCD` or `CARD2.MCD` before CPU/device mutation. A missing file or
read error returns `PS1_BLOB_IO`; wrong size returns `PS1_BLOB_CARD_FORMAT`.
Either clears staging and leaves the machine closed, with no disk write. A
failed read never becomes a null image passed to the formatter. Only explicit
`card_create` bits ask the existing IO engine to format a new RAM card; formatting
marks it dirty and does not immediately overwrite a file. Disabled slots do not
read or format their on-disk images.

`card_dirty()` returns the pending two-bit mask. `card_save(slot)` copies the
parked internal card and its monotonic revision into that slot's owned staging,
persists through the existing raw-card SD helper and synchronized host FAT
writer, then acknowledges only that revision on success. A write failure returns
`PS1_BLOB_IO` and preserves dirty RAM for retry; no caller-visible acknowledgement
API can incorrectly claim a failed save. Clean enabled saves perform no disk IO.
Normal `close(0)` returns `PS1_BLOB_DIRTY` before detaching anything until all
changes are saved; explicit `close(1)` discards without writing. Synchronous
read/write/AV callbacks cannot reenter frames, save, status, open or close.

The original new MIPS programs in `blob_test.c` send complete timed SIO write
transactions to both cards and publish the actual final 0x47 serial replies in
owned guest RAM. PAL/NTSC tests format and persist blank cards, execute guest
writes, reject normal dirty close, retry absent-writer and partial-data-write
failures, compare every saved byte, reopen clean, execute different guest writes
and compare again. The partial writer accepts one real sector before failure;
the old complete on-disk cards and dirty RAM remain intact before retry. They also
boot a selected CD with loaded cards, reject missing/wrong-size cards before CPU
mutation, fail a second-slot read, accept a disabled malformed slot and verify
explicit discard leaves the persisted images intact. Native tests forward saves
from the exact loaded blob into the Linux host's real synchronized FAT writer;
its runner still contains no PS1 engine. Host/ARM-Linux/native tests run on both
FAT16 and FAT32, with all earlier device/state/CD gates unchanged. Actual ABI 3
native execution and firmware results passed at the green fallback above.

## Leased same-selection snapshots in the actual overlay

ABI 4 appends `snapshot_capture`, `snapshot_restore` and `snapshot_drop`, and
reports the existing coordinator's record capacity and 64-byte-aligned work size
in requirements. Capture requires a healthy parked machine with completed CD HLE
boot. EXE-only sessions reject. Both disjoint caller buffers are leased until
explicit drop or successful close; a second capture returns BUSY. Requirements
and other exported writable spans cannot overlap the live snapshot, work,
card staging, retained FAT volume or machine arenas. Failed admission leaves
the published length untouched. Capture may normalize interpreter delay loads
and flush audio through the existing coordinator; callbacks reject reentry.

The caller cannot supply a state record or identity to restore. The wrapper
records the exact successful capture, its used length and a private SHA-256
digest. Restore verifies that digest before invoking the real nine-section
preflight/restore coordinator. Even CRC-repaired changed RAM data is rejected
without guest writes, AV callbacks or disk access. Dropped, closed, successfully
reset and reopened sessions cannot restore an earlier buffer. Successful restore makes enabled
cards dirty with the existing monotonic revision rules; normal close still
requires persistence. Backend COLD clears the session only after completed cold
cleanup. Failed cleanup keeps a failed main-arena lease requiring close.

`blob_identity.py` fingerprints the actual ordered production objects and overlay
sources into a build identity and an auditable artifact inventory. The private
selected-session identity hashes that build, a nonwrapping successful-open
sequence, selected path, file/volume geometry and cold timing selection. It is
an ephemeral same-open selection identity, not a portable content digest of a
whole disc. The existing CD coordinator independently binds the live selection,
TOC, generated ROM and card slots. No cross-session or external-file load is
therefore authorized by the presence of container CRCs or a session identity.

The hash adapter compiles the repository's unchanged BSD-licensed AVB SHA-256
implementation with only portable types and memory services. Empty, split `abc`
and one-million-byte split-update known-answer tests run on host and ARM; the
original source and AOSP header notices accompany native binary artifacts.
The native snapshot runner still contains no PS1 engine. Original MIPS guest
code now advances a RAM counter while generating the existing green pixels and
ADPCM sound. Tests compare complete owned RAM and exact subsequent pixel/PCM
streams after restore. The overlay consumes video views synchronously only during
its explicit parked frame present; native vblank cache-refresh callbacks during
guest execution are not duplicate frontend frames after restore. Tests retain
the strict callback-stream comparison, reject SHA-changed CRC-valid RAM, check length/alias
admission and no-I/O restore, preserve dirty-card persistence, and invalidate
snapshots on drop/close/reopen. PAL/NTSC, cards enabled/disabled, cooked CUE/raw
BIN and FAT16/FAT32 are exercised. Snapshot/crypto cases have their own new
120-second gate; all existing 30/60-second device/overlay gates remain unchanged.
Actual ABI 4 native execution and complete firmware results passed at the green
fallback above; ABI 5 repeats those gates.

## Checked cold reset through the executable overlay

ABI 5 appends `reset()` to the 60-byte ARM32 export table. The image header,
linker, build assertion and firmware loader require the new version and validate
its function pointer. Successful open retains a bounded copy of the selected
path, EXE/CD entry type, region and fractional timing, plus the already-owned
memory/AV descriptors and FAT volume. Reset uses these private copies, so later
caller edits to a path buffer cannot redirect a reset.

Only healthy parked sessions can reset. Pending card changes return
`PS1_BLOB_DIRTY` before any CPU/device mutation, SD access or snapshot release;
the old machine and its snapshot remain usable. The caller must explicitly save
cards first or choose a separate close/discard path. Reset itself never saves
or discards them. Admission, teardown and reopen stay under one continuous busy
interval, so SD/AV callbacks cannot enter another exported operation between
closing the old machine and opening the new one.

After checked normal teardown, the original selection cold-opens with the same
owned arenas and timing. Card create bits are cleared in the reset descriptor:
enabled cards must read their existing exact files, even if they were initially
formatted by this session. This prevents a repeated create request from silently
formatting saved data. The private newlib heap is not initialized again. EXE
load or the real selected-CD HLE bootstrap prepares the new guest entry; reset
itself does not execute game frames or publish AV output.

Successful teardown releases snapshots before any new SD read. A missing volume,
source/card read error or partial CD executable load cannot resume the old guest.
Successful failure cleanup leaves the CPU arena cleared and exported frame/reset
calls reject until a new explicit open. Unexpected incomplete teardown/cleanup
keeps a failed owned lease requiring close; unclassified close errors also latch
that failure rather than allowing frames on partially detached devices. Only a
successful new open receives another private session identity.

The original new reset cases run through the same public ABI and real FAT readers
on host, ARM-Linux and the exact native blob. Repeated PAL/NTSC EXE/cooked-CUE/raw
BIN resets compare cold and subsequent complete CPU arenas plus exact pixel/PCM
streams. Cases mutate the caller's path buffer, reject dirty formatted and
MIPS-written cards without I/O, verify exact saved-card reload without reformat,
preserve a snapshot on rejected reset and invalidate it on successful reset.
Block-read, second-card-read and partial CD body failures prove cold cleanup and
later recovery. Reentry checks cover reset during actual SD reads/writes and AV.
The new reset cases have an independent 90-second limit; existing 30/60/120-second
gates remain unchanged. Actual ABI 5 native execution and firmware results follow
this push.

## KPA shared arena, common admission and owned overlay session

`EMU_CORE_PS1` extends the existing core IDs without renumbering them. The real
KPA owner acquires that common admission before requesting the boot-reserved
256 MiB arena. Neo Geo's existing reservation API remains an alias of the same
mapping: no second reservation or live rewind allocation is taken. Boot requests
the reservation when either compatible overlay is present, before the first
rewind map. Old cards without either overlay keep their ordinary rewind memory;
late/unavailable reservations still fail without stealing a ring.

`ps1_session_begin_owned` checks the whole arena and shared image against the
owner's live firmware/menu/worker/scratch and radio DMA ranges before any SD
access or image write. Retained volume, callback/owner contexts, session metadata
and live-range metadata must also survive loading. The actual firmware loader
admits the ABI 5 image, then its runtime requirements partition disjoint aligned
CPU, SPU, GPU, font, bounded private heap, two-card staging, snapshot and snapshot
work buffers. All sizes are checked against the reserved arena with no fallback
address or allocation. The partition helper does not modify the arena or publish
partial output on failure.

EXE/CD selection, PAL/NTSC, fractional timing and card enable/create masks are
explicit. Session calls route frames, reset, dirty/save operations and the
trusted same-open-media capsule through the real overlay. Reentry rejects through
owner acquisition, filesystem/AV callbacks, startup, reset and teardown. Clean
close releases admission exactly once; dirty cards retain the overlay and all
buffers for save/retry or explicit discard. Failed launch cleanup or later
unclassified execution/close failure keeps admission and parks frame execution
until successful close. No automatic dirty-card discard is introduced.

The loader, session and owner now build in KPA's real `emu/pico.mk`; the firmware
workflow requires all three objects. The new host/ARM contract test injects API
and reservation failures while linking the production owner, session and common
admission. It checks every competing core, overflow/alias/live-range rejection,
no-write partitioning, dirty-close retention, failed-cleanup retry and callback
reentry. The existing real platform mapper regression now checks both reservation
entry points and their identical non-overlapping mapping; Neo Geo's existing
owner regression remains intact.

An additional native-only FAT16/32 test loads the exact freestanding PS1 blob
through the production KPA owner/session and FAT firmware loader. Only scheduler
critical sections and the physical mapping provider are hosted. It requires
pre-load competitor/arena rejection without image writes, failed-read and partial
CD-boot cleanup, repeated PAL/NTSC EXE/CD/reset sessions, real card dirty/save
retention, exact RAM/pixel/PCM capsule replay, no-I/O restore and final lease
release. Its separate 90-second limit leaves all earlier 30/60/90/120-second gates
unchanged. Local full host, LK-header syntax, owner/mapper and mode checks pass;
actual ARM/native and complete KPA results passed in the green fallback above.
The worker/output bridge below now connects these APIs to KPA hardware services;
menu launches remain pending.

## Reusable PS1 worker and owned hardware output

`ps1_worker.c` creates one `ps1_emu` thread on `EMU_STACK_PS1`, the eighth and
last 256 KiB slot in the existing 2 MiB fixed stack window. Existing slots keep
their IDs and addresses; the import window still begins at `0x60000000`. There
is no inline or LK-heap fallback. Stack/thread creation failures reject; a failed
resume never reuses a possibly allocated suspended thread's stack. The real
platform mapper regression checks all eight addresses and rejects slot/size
overflow, while the worker tests guard both ends of the actual 256 KiB stack.

Each public worker call serializes a request with Kick/Done auto-unsignal events.
Done acknowledges that command, not release of the emulator: common admission
remains held across idle, paused/menu and state commands until successful end.
The selected path is copied before Kick. Start, native frame/pad input, reset,
card dirty/save, trusted capsule capture/restore/drop, pause, cached present and
close all execute on the worker. Callback or concurrent request reentry returns
BUSY without replacing the pending command. Failed/dirty close keeps the arena
and permits save/retry or explicit discard. A menu can repaint the cached frame
without advancing the guest; paused frame requests reject.

The KPA bridge forwards native stereo PCM to `ayaneo_snes_audio_submit` at
44100 Hz and presents through `ayaneo_genesis_show_frame`. A disjoint 1 MiB
RGB565 canvas now comes from the same checked reserved arena. Conversion accepts
native little-endian BGR555/BGR888, output placement, black borders and blanking,
and rejects malformed bounds/capacity/spans or aliases before any write. Native
VRAM pointers never outlive the callback. Libretro/PJ bits map explicitly to
the PS1 digital-controller bit order. Display refresh follows the pinned counter
profile: 60000/50000 milli-Hz or fractional 59817/49747, without runtime floats.

Writer flush/pending checks run after complete arena/context preflight and common
admission, before any overlay load. Remaining writes abort startup. Successful
core teardown invokes platform cleanup before releasing common admission: audio
is silenced, aspect/filter/ratio, display scaler and default refresh are restored,
then the cached canvas pointer is cleared. Dirty/failed close does not release
those resources. Lifecycle callbacks and canvas-query output pointers are guarded
against reentry/arena/image/metadata aliases as appropriate.

Local strict/UBSan tests cover all 32768 native 15-bit colours, original 24-bit
vectors, placement/blanking/span rejection, every controller bit and four refresh
profiles, plus reusable-thread/stack/create/resume failures and command reentry.
The display bridge selects `ayaneo_dsi_vfp_for_fps` before applying its porch,
so the board updates its actual pacer/PLL and PAL 2x refresh divider. The older
porch-only `ayaneo_dsi_set_fps_milli` does not update that pacing state. A separate
regression compiles the real shared KPA timing helpers and board constants,
checking all four profiles and restoration to the default 59727/1x cadence.
The native workflow adds a separate 90-second worker gate on both FAT16/32 images,
using the exact blob, FAT loader, KPA owner, session, worker and hardware bridge.
Only scheduler/physical mapping and hardware services are hosted; real pthreads
enforce the guarded 256 KiB budget and every FAT/AV service checks worker context.
Cases retain the original admission/partial-read/EXE/CD/card/reset/snapshot replay
checks, add pending-writer rejection, paused cached presentation without guest
execution, one-thread reuse and output restoration before lease release. Existing
owner, state, reset and device gates/timeouts remain intact. Actual ARM/native and
complete firmware results for the worker passed at the green fallback above.
The frontend/SD stage is described at the start; hardware compatibility and
external-file state persistence remain unclaimed.

## Remaining integration and next executable step

The EXE loader still requires `file_size == 2048 + text_size`, word-aligned text,
an entry inside that text and first-window 2 MiB KUSEG/KSEG0/KSEG1 RAM. Nonzero
separate data/BSS sizes are rejected. Explicit raw Mode-1 and Mode-2/Form-1 and a bounded primary
ISO executable boot, cooked Mode-1 reconstruction, bounded multi-file mixed
CUE/CDDA selection, declared later-audio pregaps and managed ROM bootstrap now
work. Initial/combined gaps, XA Form-2 and other sector formats
remain unsupported; general game/homebrew compatibility is unclaimed.
Version-10 typed state files now have checked same-build import/rebind and
restore after reopened media, with full media identity and matching clean card
images. Native host/ARM/QEMU tests cover successful replay and rejected damaged,
wrong-media/build/options/cards, dirty-card and partial-read candidates. General
cross-emulator or cross-build savestate compatibility is not provided. The KPA
frontend now exposes manual slots and separate automatic CD suspend/resume
through the reusable worker, with the persistence ordering described above.

Next: inspect this push's full native/firmware jobs and address its first concrete
failure. Once green, begin the Saturn port with pinned source/licences, bounded
caller-owned memory and executable host/ARM fixtures, then its KPA worker,
scanner/menu/input/video/audio and separate persistence. Preserve the existing
PCE/Lynx/Neo Geo integration and original cores. After every agreed system has
software integration, assemble a single test candidate with download hashes and
recovery instructions, then pause automation for the deferred hardware tests.
No device has been flashed and general game/hardware compatibility is unclaimed.

Reproduce on Linux with the exact source revision from `upstream.json`:

```sh
bash cores/pcsx-rearmed-pico/test_loader.sh /tmp/ps1-loader
bash cores/pcsx-rearmed-pico/test_frontend.sh
bash cores/pcsx-rearmed-pico/test_media_identity.sh
bash cores/pcsx-rearmed-pico/test_state_file.sh
bash cores/pcsx-rearmed-pico/test_worker.sh /tmp/ps1-worker host
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-host host
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-arm arm-linux
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-native native
```
