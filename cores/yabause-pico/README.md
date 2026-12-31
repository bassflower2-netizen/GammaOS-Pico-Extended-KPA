# Saturn: pinned native interpreter and owned engine lifecycle

This is the first executable Saturn port stage. It builds the actual Yabause
interpreter, both SH-2 CPUs, software VDP1/VDP2/Titan, Musashi 68000, SCSP, SMPC,
SCU and CD controller from `libretro/yabause` commit
`8926b0c6c347f8c5c755911ddb0ac695420ffbf8`. `upstream.json` pins every tracked engine
source blob and mode; the builder verifies all 1,226 engine files and copies only those
files into a fresh build tree. Existing objects or untracked sources cannot
enter the native build. Threads, JIT, CHD and compression are not selected in
this initial interpreter profile. Existing PS1/Neo/PCE/Lynx and original-core
checks remain unchanged and required by the complete firmware job.

The engine adapter in `engine.c` owns begin/bootstrap/frame/read/end and guards
callback reentry. All direct engine allocation calls are linked to `arena.c`:
an aligned caller-provided 64..256 MiB lifetime span, with no system-heap
fallback. Allocation metadata, alignment, overflow, zeroing, bounded realloc,
old-data retention on failed realloc, free ownership and double-free checks are
explicit. Individual frees do not recycle space; checked close releases the
whole lifetime. The dynamic import inventory rejects unwrapped direct allocator
symbols. Native OS/file/time services remain explicit imports in the unused POSIX
frontend and current time implementation. Selected CD and BIOS data now
use the read-only FAT callbacks below. This is not yet a freestanding LK image
or final overlay ABI.

The native test executes original big-endian SH-2 instruction loops on master
and slave through real high-WRAM mapping and the full machine scheduler. Each
CPU updates a distinct RAM counter every frame. Software-rendered RGB565 frames
and actual 44.1 kHz SCSP PCM callbacks must reach the host from inside the owned
span, callback reentry must refuse, and guards around the arena must remain
intact. Four consecutive NTSC/PAL opens and closes exercise reused memory.
Only original instruction bytes are embedded in C; no BIOS, commercial ROM,
disc or upstream unit-test binary is packaged.

Those reopen tests found a real upstream lifecycle fault. `VIDSoftDeInit` did
not release Titan, and Titan retained its `inited` flag and backscreen. Reusing
the arena left stale renderer pointers aliasing newly allocated devices; the
second frame run crashed in `Cs2Exec` after a renderer write cleared its CD
interface. The checked source preparer now calls Titan cleanup, releases every
allocated Titan plane/backscreen and resets its pointers/initialized flag.
It fixes the embedded source-version string without invoking Git from a
prepared source tree, and makes the private `SH2BreakNow` header helper inline so the adapter can
compile with `-Wall -Wextra -Werror` without relaxing warnings. The reopen
regression fails before the renderer fix and passes after it.

The host baseline executes both CPUs, 50 PAL / 60 NTSC frames per open, with actual stereo PCM
and SMPC clock progression. The actual engine's lifetime allocation is about
23.4 MB, including all normal initialization allocation/replacement overhead,
inside the tested minimum 64 MiB span. This measures the synthetic bring-up
fixture, not general game memory needs, performance or compatibility.

The Extended workflow now requires Saturn host and ARM-Linux/QEMU execution
before it builds the unchanged complete KPA firmware. Each Saturn native
artifact is explicitly **NOT-FOR-FLASHING** and includes its binary, import
inventory, hashes, pinned manifest, GPL notice and corresponding engine/adapter
source with component notices. The source archive includes the original verified
engine tree, complete adapter/build scripts and the exact twelve unchanged FAT/CD
platform source/header files it reuses, not upstream `yabauseut` disc/boot binaries. Extract it
and run `bash cores/yabause-pico/build_native.sh upstream /tmp/saturn host` to
reapply the checked port fixes and rebuild without downloading source. The existing SD
packager and console menus deliberately remain at their current supported
roster until a real checked LK loader/worker is ready.

## Recoverable failed-start cleanup

The adapter now tears down an attempted bootstrap when initialization fails and
releases its lifetime arena, so the caller can retry in the same process.
Backend destructor preparation also clears the renderer's two frame-buffer
handles and the SMPC register alias, and releases/clears SCSP internal state and
all three SH1 memory blocks. This prevents a partial retry from treating stale
pointers as allocations of the new machine. Existing Titan teardown remains.

Allocator faults distinguish exhausted capacity from invalid allocation
ownership. OOM can roll back; a bad/double/interior free parks the instance and
retains admission without running another guest frame or attempting unsafe
teardown. Handles are checked for the allocator's actual 32-byte alignment
before metadata access, including ARM32, and read32 rejects unaligned caller
outputs before writing them. Reentrant callbacks still refuse commands.

A native-only allocation-failure hook is enabled by SATURN_ARENA_TESTING in the
probe builds and refuses changes while memory is admitted. Production allocator
source has no hook unless explicitly compiled for these native regressions.
The added failure gate forces every initialization allocation boundary in both
NTSC and PAL. Each failure must emit no AV, release admission and arena state,
then allow an immediate real SH-2 frame and checked close in the same process.
The host baseline passes 54 failure positions per region (108 combined), plus
the deliberately quarantined ownership-fault case. Existing dual-CPU/render/
audio and guarded-span tests remain intact. Both probes now stop on any UBSan
error; the original checks/timeouts remain and a separate 120-second failure
matrix is added. These gates passed host/ARM/QEMU and complete firmware at the
670690a fallback below; they remain required alongside the new media/BIOS tests.

## Read-only FAT CD controller integration

`fat_cd.c` now registers `SaturnFatCD` in the actual pinned CD-core roster. The
optional `engine_config.cd` selects a checked cooked Mode-1 `.iso` on FAT16/32.
Canonical absolute paths, exact 2048-byte file geometry, bounded MSF/lead-out and
the Saturn IP signature are checked before selection publishes. The engine
copies that selection, while the caller keeps its volume/card and block callback
context stable through checked close. A failed initialization releases this
borrow; an allocation-ownership fault still quarantines it with the arena.
No Linux filename is passed to the CD backend, and no writer is called.

The bridge reuses the existing PS1-named, format-level `ps1_disc` codec unchanged:
its cooked Mode-1 reconstruction provides sync, MSF, EDC and P/Q parity. It does
not include a PS1 emulator or change any PS1 source. The Yabause callback supplies
its actual 2448-byte frame, including 96 zeroed subchannel bytes. Both TOC forms,
logical tray states and invalid FADs have explicit behavior. Bad source reads or
changed IP signatures latch a fault: further frames/reads stop until checked
close instead of silently falling back to DummyCD. The adapter's bootstrap-only
`cd_read` routes through `Cs2ReadUnFilteredSector` and releases each temporary
controller block. Its failed-read allocation is also returned by a checked
upstream fix. Four formerly unbounded IP-token sscanf conversions now respect
their actual destination widths.

The native CD gate creates original, fragmented FAT16 and FAT32 media entirely
in memory. For each PAL/NTSC profile it verifies both TOCs, 2448-byte guards,
raw-sector reconstruction, every user-data byte, no retained CD blocks, copied
selection metadata, argument/alias rejection, bounded long IP fields, partial
I/O failure, fault parking and immediate retry. An original SH-2 loop is read
from the ISO through real CS2, then bootstrapped into high WRAM and executed;
new RGB565 and stereo PCM callbacks must arrive. A digest verifies that the whole
card image stays unchanged. All 54 initialization allocation failures per
profile also allow immediate CD/CS2/CPU/AV reuse: 216 additional media-backed
cases, alongside the prior 108 no-disc cases. The new bridge and reused platform
code are built with fatal UBSan and strict compiler warnings. Both native
architectures run the same gate; no existing test or timeout is disabled.

## CUE/BIN and real CDDA integration

The same owned drive now accepts cooked Mode-1 ISO, explicitly single-track raw
Mode-1 BIN, and the existing bounded BINARY CUE grammar: one Mode-1 data track
followed by AUDIO tracks, up to 99 tracks/4096 CUE bytes. MODE1/2048 and
MODE1/2352 are explicit; Mode-2, archives and unsupported CUE commands reject.
Relative FILE names stay beneath the selection's directory. Separate files,
skipped source prefixes, stored INDEX 00 and virtual PREGAP silence retain their
actual geometry. Binding validates every file/track span before copying the
selection; no file/TOC metadata remains borrowed. Both TOC forms carry the real
track control bits, INDEX 01 starts and lead-out, including 99-track bounds.

Data goes through the unchanged sector codec; AUDIO/gaps go through the
unchanged `ps1_media_read_cdda` physical reader. No PS1 emulation is linked.
The read-only media module's ISO/EXE inspection dependencies are included
unchanged in the native build and source archive. Declared track type selects
CS2's data versus SCSP path for this owned drive: valid PCM may begin with the
same 12-byte sync pattern as a data sector. The checked source preparation
preserves legacy detection for other Yabause interfaces. The bootstrap-only
`engine_cd_audio` queues one declared AUDIO/gap sector through the real CS2 and
SCSP route, refusing data/lead-out before I/O. Source failure clears the whole
2448-byte controller frame and parks further frames until checked close.

Original in-memory fixtures exercise single-file raw CUE with stored pregap,
cooked data plus a separate audio file with skipped prefix/virtual gap, 99-track
raw CUE, and explicit data-only BIN on both FAT16/32 and PAL/NTSC (16 new
profiles). They verify both guarded TOCs, exact raw bytes and no-I/O virtual
silence, metadata rejection/output preservation, original SH-2 execution, every
signed stereo sample of actual SCSP output, partial audio read failure and retry.
The PCM deliberately starts with data-like sync bytes, so payload-based routing
fails this regression. Three audio sectors are queued before one frame; reopening
without a disc must then emit silence. That found the old SCSP reset's retained
CDDA FIFO: preparation now clears its cursor, pending bytes and ring on reset.
The whole extended card image remains unchanged. Prior ISO, allocator, engine,
PS1/Neo/PCE/Lynx and complete firmware gates remain required without relaxation.

These media bring-up helpers require `bootstrap=1`; NULL `disc`/`bios` filenames
remain required in every profile. The fixtures prove physical media/SCSP
integration, not general game compatibility or hardware performance.

## FAT BIOS loading and actual SH-2 reset vectors

`bios.c` selects an exactly 512 KiB user-provided image from a canonical absolute
FAT16/32 path. Empty, short, oversized and unsupported selections reject without
publishing metadata. The engine copies that selection and borrows its FAT volume
only during `begin`. The prepared engine's real `LoadBios` calls the one-shot
owned loader instead of `T123Load`/stdio. It reads into the engine's existing
512 KiB arena allocation and converts the complete image to the pinned T2 bus
layout in place, with no second image allocation or system-heap fallback.
An internal token selects this route; it is never opened as a Linux filename.
The caller can withdraw the BIOS selection and volume after successful begin.
The separate CD volume/card remains borrowed through checked close as before.

`engine_config.boot_rom` now enables `bootstrap=0`: initialization loads the
actual master SH-2 PC and stack from the supplied ROM's reset vectors, without
manual high-WRAM bootstrap or automatic ISO quickload. The old `bootstrap=1`
no-BIOS CPU/device profile and all its tests remain. Manual bootstrap and CD
bring-up helpers refuse the ROM boot profile. Bad metadata and arena aliases
reject before core I/O. A short BIOS read clears the entire ROM allocation,
emits no AV, tears down partial initialization and releases admission for retry.

The existing required CD gate also creates a completely original 512 KiB byte
pattern with reset vectors and a 20-byte SH-2 loop; no real BIOS is included.
Sixteen profiles cover FAT16/32, PAL/NTSC, both initialization paths and optional
CUE media. They check all ROM bytes through the real bus before/after execution,
PC/SP from the actual reset, cached/uncached ROM addresses, a guest RAM counter,
the guest-recorded reset stack, RGB565/SCSP output and withdrawal of the source
volume. Fragmented reads, exact-size/path rejection, unchanged card data,
partial-ROM zeroing and immediate retry are checked. Every allocation boundary
also fails once in each FAT/region ROM-boot profile: 216 additional recoveries
on the local host, for 540 including the prior 324 cases. Strict warnings and
fatal UBSan remain enabled; host and ARM/QEMU run the same required test and
existing timeouts. Successful original-fixture execution does not establish
commercial BIOS/game compatibility. LK services, the executable overlay and
the Saturn launcher remain outstanding.

## Owned UTC SMPC clock

The caller now seeds `engine_config.rtc_unix_seconds` with an unsigned UTC Unix
second from 1970-01-01 through 9999-12-31 (zero means the Unix epoch). Oversized
values reject before admission. `rtc.c` performs Gregorian calendar and seven-byte
SMPC BCD encoding without `time_t`, libc timezone, DST, allocation or host-clock
reads. The checked SMPC patch routes the actual INTBACK status command to this
owned state and removes its `time`/`localtime_r` path. It preserves unrelated
status/peripheral behavior and the unused native movie override.

Each successful full-machine frame advances the clock by 1/50 second for PAL
or 1001/60000 second for NTSC, using the actual video format. A common fractional
unit retains the remainder across format changes; paused/rejected/failed calls
add no time. The last second of 9999 saturates. Checked close and failed-start
cleanup clear this state; each open receives its own seed. The scheduler snapshot service below replaces native `YabauseGetTicks`; other
frontend OS services still need LK replacements.
This does not implement a battery-backed RTC writer or the final overlay ABI.

The mandatory native engine gate verifies fixed calendar bytes for epoch,
2000 leap day, the non-leap 2100 century and the last representable second,
output preservation, 60,000 NTSC frames equaling 1001 seconds, fractional PAL/NTSC
switching and saturation. Real SMPC INTBACK commands verify the response register
bytes before and after each of 50 PAL / 60 NTSC executed frames at leap/century
rollovers, while both SH-2 loops, software video, audio, arena guards and callback
reentry remain required. Reopens must reset the seed and release clears the RTC.
The existing BIOS, CDDA and all 540 allocation-failure cases remain required.

## Guarded monotonic scheduler service

`engine_config.monotonic_us` optionally supplies microseconds through the engine
context. It returns zero and writes a full unsigned 64-bit sample. The engine
samples once at guarded begin and once before each requested frame. Reentrant
frame/end commands refuse while the callback runs. The real `YabauseGetTicks`
now reads the cached owned sample without invoking the host, and the prepared
scheduler uses an explicit 1,000,000 Hz frequency on host and ARM32. Object-level
import checks require this binding and reject native clock imports in the actual
scheduler object, alongside the prior SMPC calendar import gate.

Equal samples are valid; callback errors and backward samples latch a fault.
A failed first sample releases services before backend initialization. A failed
frame-entry sample executes no guest instructions and emits no AV; further
frames park until checked close. Close drops the callback/context and a fresh
open may start at an unrelated lower timestamp. The callback remains borrowed
only through checked close, including any ownership-fault quarantine.

NULL selects virtual microseconds starting at zero. Successful machine frames
advance by exactly 20,000 us PAL or 1001000/60 us NTSC; thirds of a microsecond
retain the fraction across format changes and addition saturates. This clock is
separate from the guest UTC RTC. Caller pacing owns the execution cadence:
engine admission and frame entry disable native automatic frame skipping and
speed-throttle flags so those backend spin loops cannot wait on a cached sample.
This changes the native Saturn port only; no existing KPA core gate is disabled.

The required engine gate checks the actual scheduler getter/frequency through
50 PAL/60 NTSC full-machine frames. Additional real-engine profiles exercise
callback reentry, first-sample failure, values above 32 bits through UINT64_MAX,
equal samples, pure getters, failed/backward frame samples with unchanged guest
RAM and AV counts, fault parking, deliberate stale pacing flags and immediate
reopen at a lower epoch. All previous SMPC/BIOS/CDDA and 540 allocation-failure
cases remain required. Native frontend file services still require removal
before a freestanding LK overlay and KPA worker can be integrated.

## Owned digital controller ports

`engine_config.pad_ports` bits 0/1 explicitly connect digital pads to Saturn
ports 1/2. Zero keeps both disconnected. The optional
`digital_input(context, uint16_t masks[2])` callback supplies positive pressed
bits for Up/Down/Left/Right, Start, A/B/C, X/Y/Z and L/R; it returns zero on
success. NULL releases every button on connected pads. Analog devices and
multitaps are outside this stage. KPA physical button assignment remains a
frontend/worker task rather than leaking libretro button numbers into this API.

The engine explicitly selects a new allocation-free peripheral core registered
beside the preserved native cores. It publishes the actual standard digital-pad
wire records (`F1 02` plus two active-low bytes, or `F0` disconnected) in the
pinned peripheral ports. Reserved bits stay high. The real SMPC INTBACK path
copies and consumes those records, including independent connected/disconnected
port lengths. The native libretro input frontend is not selected.

Input is sampled once at guarded frame entry after the monotonic sample and
before guest execution. Both masks validate before either port publishes;
unknown bits, pressed buttons on disconnected ports or callback errors preserve
the previous records and park frames until checked close. Callback reentry
refuses commands. Close and failed-start cleanup clear the callback/context,
connection state and private port records; reopening starts released. No pad
metadata or callback output storage is borrowed after a sample.

The required engine gate exercises all 13 individual buttons on each port,
chords including opposing directions, both PAL/NTSC formats, all four connection
combinations, callback storage withdrawal, repeated real SMPC INTBACK reads,
released defaults and immediate reopen. Failed/invalid callbacks must publish
neither port, execute no guest instruction, emit no AV and advance no guest RTC.
Input-only sampling must leave arena usage/live counts unchanged; renderer and
SMPC interrupt activity are measured separately. Previous scheduler/UTC/BIOS/CDDA
and all 540 allocation-failure cases remain required. This is native core input
integration; the final LK overlay, KPA worker, menu and hardware mapping are still
outstanding.

## Owned internal backup RAM and checked publication

`engine_config.backup_ram`/`backup_bytes` optionally supply an exact raw 64 KiB
T1 backup image, matching the pinned core's full internal RAM layout including
both byte lanes. NULL/zero requests the original blank format. Bad lengths,
span overflow and arena aliases reject before engine initialization. The real
`LoadBackupRam` copies the selected image once into the existing owned allocation
and drops the borrowed source. The token is internal and never opened as a native
filename. No allocation or file access is needed for this load.

The prepared native `YabFlushBackups` and destructor no longer invoke `T123Save`
for internal backup RAM. The scheduler-object gate rejects that import. Export
and publication belong to the checked engine API: `backup_copy` copies exact
bytes into disjoint caller storage, preserving dirty state. `backup_dirty`
reports the core's real dirty flag. `backup_flush` calls optional
`save_backup(context, bytes, size)` while commands are guarded; only a zero
return acknowledges successful publication and clears that flag. The callback
borrows the image only for the call. Atomic on-card replacement and failure
preservation are the frontend's responsibility, not an implicit stdio fallback.

Normal `end` flushes dirty RAM before teardown. With no writer it returns
`SATURN_DIRTY`; writer failure returns `SATURN_IO`. Both retain the machine,
backup bytes and admission for retry or continued execution. A successful manual
flush followed by new guest writes becomes dirty again. Explicit
`end_discard_backup` permits a deliberate discard; allocator ownership faults
still quarantine memory as before. Failed initialization does not publish an
unstarted machine's backup. Export/flush remain available after an ordinary
parked input/media fault when ownership is healthy. This internal backup is
separate from later manual save-state slots and automatic suspend snapshots.

The mandatory native engine gate covers PAL/NTSC, supplied/blank RAM and
writer/no-writer profiles. It checks every loaded/exported byte, the original
blank-format header, source withdrawal, argument/alias rejection and output
guards. Original SH-2 instructions write through the real backup bus and verify
its odd-byte-lane/dirty semantics. Tests then exercise native flush suppression,
callback reentry, failed manual save/close retention, continued execution,
retry, later writes after acknowledgement, successful dirty close, explicit
discard and exact image reopen. Existing controller/clock/BIOS/CDDA and all 540
allocation-failure cases remain required. No real backup, BIOS or ROM is bundled.

## Closed native link profile

The native builder now emits function/data sections and links with section
collection plus an explicit `native_exports.map`. The map exposes only the 88
engine/owned-service symbols needed by the adapter and current regression
probes. Native filename loading, libretro run/serialization entry points and
other frontend APIs are local/unreachable and collected. This map is a native
bring-up surface, not a versioned or final LK overlay ABI. The source bundle
includes it, and both native artifacts include `exports.txt` with `imports.txt`.

The prepared core rosters keep DummyCD plus the owned FAT drive, Dummy input
plus the owned digital pads, and the selected SH-2 interpreter. Native ISO/file
CD, libretro input and debug-interpreter entries are removed from this profile.
The unused filename disk-control registration and movie recording/playback call
are removed as well. Existing owned media, input, BIOS, backup and clock routes
remain selected. Other KPA emulator cores and their gates are unchanged.

Required link gates check exact public exports, absence of the removed backend
and frontend symbols from the full linked symbol table, and absence of native
process/directory/descriptor/clock imports. Unwrapped heap imports remain
forbidden. The host baseline reduces public exports from 3,717 to 88, dynamic
imports from 86 to 38, and the native shared object from 2,677,216 to 1,923,672
bytes (same compiler/source pin, including the current native instrumentation).
This is a linked-code/capability reduction, not a game-speed or hardware-memory
measurement. All engine/backup/input/clock/BIOS/CDDA and 540 allocation-failure
regressions still execute against the reduced object with the original timeouts.

## Owned volatile RAM cartridges

`cart_ram_mib` selects none (0), 1 MiB or 4 MiB before initialization. Other
values reject before arena admission. Cartridge RAM is zeroed on every begin,
allocated inside the same lifetime arena and released at checked close; it is
volatile and independent of internal backup RAM publication. The selected native
factory rejects filename, flash, ROM, backup and modem cartridges. It retains
only the pinned RAM handlers and default unmapped bus handlers; flush and
teardown perform no cartridge file I/O. A required cartridge-object import gate
rejects native stdio, ROM load/save and modem dependencies.

The original CS1 ID reads expose 0xff, 0x5a and 0x5c for none, 1 MiB and 4 MiB.
The 1 MiB card maps two 512 KiB banks at 0x02400000 and 0x02600000, each mirrored
in the following 512 KiB; the intervening 1 MiB windows are holes. The 4 MiB
card maps four independent contiguous banks at 0x02400000..0x027fffff. Required
PAL/NTSC tests exercise byte/word/long bus accesses, zeroed repeated opens,
mirrors/holes, bank independence and an original SH-2 fixture that writes the
cartridge and publishes its readback to WRAM. No game or BIOS data is included.

Each new RAM profile adds one allocation. All 55 failed allocation boundaries
are followed by a successful actual frame and checked close for both sizes and
both video standards: 220 additional cases, alongside all original 540 cases.
The 88-symbol native probe export surface is unchanged. The next stage below
closes the remaining native ROM/trace file dependencies.

## HLE-only CD block and closed native file services

The selected engine explicitly rejects null native initialization, CD-block LLE,
SH1-ROM filenames and MPEG-ROM filenames before any global mutation, allocation
or AV callback. The original LLE initialization branch and its native ROM loader
definitions are removed from the prepared source. The verified upstream archive
remains unchanged. The owned BIOS reset-vector and FAT CD/CDDA routes remain
selected; no SH1 firmware or MPEG card is admitted by this profile.

The CD block MPEG boot-ROM command retains the original absent-ROM response:
filter selection, authentication bits, CD report and CMOK/MPED completion, with
no sector allocation or filename access. PAL/NTSC regressions send command 0xe2
through actual SH-2 mapped CD registers, assert the IRQ/sector result and use an
invalid private filename pointer to detect any attempted native access. Native
configuration rejection is checked before and after the full lifecycle tests.
The SH1 trace logger's hardcoded host file is also removed from this profile;
future diagnostics must use an explicit LK service rather than native logging.

A required link gate now rejects stdio file primitives in addition to the prior
native process/directory/descriptor/clock services. The linked symbol inventory
must exclude generic T123Load/T123Save and the SH1/MPEG file loaders. Exact 88
exports, arena ownership and all previous 760 allocation-failure cases remain
mandatory with unchanged timeouts. Formatting/output, math, pseudo-random and
native sanitizer/runtime imports still require LK integration; this is not yet
a freestanding or flashable Saturn overlay.

## Owned deterministic SCSP initialization noise

`noise_seed` selects a session-owned xorshift32 stream for SCSP modulation-table
initialization. Zero selects the fixed nonzero seed 0x53435350. Every successful
begin attempt seeds the service immediately before actual core initialization;
checked teardown releases its state, including partial-init allocation failure.
Busy admission, dirty backup retention and frame execution do not reseed it.
The service has no heap allocation, callback, native PRNG, clock or entropy
source. It is emulator initialization noise, not cryptographic entropy or a
claim to match physical SCSP noise. Separate manual/automatic savestate support
must later define table/stream restoration explicitly.

All three original SCSP random call sites and the alternative scsp2 site in the
prepared source consume the owned generator. A required actual SCSP-object gate
asserts the owned import and rejects native PRNG/entropy imports. The linked
profile also bans rand/srand/random and related services. Other emulator cores
are unaffected; the original vendor archive remains pinned and unchanged.

Native regressions check fixed xorshift vectors, default/released state and the
actual core's table fingerprint for seeds 0, 1, 0xffffffff and 0x80000000:
0526666f, de23cdd9, 55e177c3, 4a816f03. Numeric hashing is independent of host
byte order. Both PAL/NTSC repeatedly open, execute actual SH-2 frames and close,
while unrelated host libc PRNG calls vary between sessions. Identical seeds
must reproduce identical tables across architectures; different seeds differ.
Four internal noise-service/table probes extend the native bring-up exports
from 88 to 92, without defining the final LK ABI. All prior 760 allocation-failure,
BIOS, CDDA, input, clock, backup and cartridge gates remain mandatory.

## Guarded bounded core diagnostics

The optional `diagnostic(context, record)` callback receives a borrowed snapshot
of the first native core error captured since the prior publication. Its record
includes a size, byte length, NUL-terminated 256-byte text buffer, truncation flag
and saturating count of later messages discarded before publication. Source text
is copied immediately; no pointer to native transient storage is retained. The
service performs no allocation, formatting or native output. NULL disables the
channel. Empty strings are valid; null strings are ignored. Recursive messages
and flush attempts during the callback are ignored.

Actual YuiErrorMsg consumes this owned service, replacing its dependency on the
frontend log callback. Publication occurs after native initialization, frame,
media/register work and teardown, with the engine still busy. Callback attempts
to execute, close, save or read the machine receive BUSY. Diagnostic delivery is
observational and does not change existing return codes or park healthy frames.
Failed initialization supplies a fixed fallback error without allocation, so
native error formatting failure during OOM cannot silently hide that failure.
Checked close releases the context, callback and queued bytes. Retained faulty
ownership does not authorize releasing the machine or its borrowed services.

Tests exercise the actual YabSetError/YuiErrorMsg path during real PAL/NTSC
frames, deferred publication outside the video callback, immediate source
withdrawal, exact-boundary/nonterminated input, truncation/drop counts, NULL
sink, callback recursion, BUSY reentry and clean reopen. The partial-init fault
matrix requires guarded diagnostic publication as well as successful retry.
All existing 760 allocation-failure cases and native core gates remain required.
Five internal service/error probes extend the native bring-up exports from 92
to 97; this does not establish a final LK ABI. Native error-message construction
still uses formatting/temporary allocation and requires the next integration
step. This callback is the host-facing service for the later LK adapter, not yet
a linked LK overlay or a playable Saturn menu entry.

## Allocation-free bounded native error construction

Actual YabSetError and YabErrorMsg now delegate to owned construction. The
prepared source retains the upstream copyright/header while replacing the
complete error implementation. No error construction uses heap allocation,
strlen over transient input, or native printf/sprintf/vsprintf. A required
object-level import gate checks both the actual native error entry object and
the owned builder. Formatting/output primitives elsewhere in the engine remain
separate work; this does not claim a fully freestanding core.

All original error categories retain their text/prefix meaning. Filename and
initialization extras are copied literally, including percent signs, and NULL
extras receive a fixed placeholder. SH-2 opcode diagnostics snapshot only the
known master/slave contexts, prioritize fixed-width PC/SR and include all sixteen
general registers without modifying CPU state. Foreign or missing contexts
produce a fixed error instead of dereferencing an arbitrary pointer. The compact
register text replaces the previous oversized host-long-format dump.

The variadic diagnostic subset supports literal text, %%, %s, %c, signed d/i,
unsigned u/x/X, l/ll/z integer lengths and numeric widths up to 32 with optional
zero fill. It handles signed 64-bit minimum without signed negation overflow.
Unsupported conversions (including %n), flags/precision and oversized widths
emit an explicit unsupported-format diagnostic; they never execute writes.
Format strings of 256 bytes or more receive a fixed too-long diagnostic. All
current pinned YabErrorMsg call sites use supported literal messages. This is a
bounded diagnostic subset, not a general printf replacement.

Construction retains a 256th content byte before its terminator so the existing
255-byte diagnostic snapshot can truthfully report truncation. Source reads and
output work are bounded; first-error retention, deferred guarded publication and
callback recursion policy remain unchanged. Actual-entry regressions cover all
categories, literal percent paths, NULL/long text, integer limits, rejected writes,
exact master/slave register snapshots under PAL/NTSC and zero arena allocations
with the first allocation configured to fail. All 760 prior allocation failures
and the BIOS/CDDA/input/clock/backup/cartridge/noise gates remain required.
YabErrorMsg adds one native test probe, bringing the temporary export set to 98;
this is not the final LK ABI.

## Owned status delivery and closed native output formatting

Actual OSDPushMessage now uses the bounded owned formatter and diagnostic sink.
It validates message type and positive lifetime before touching format arguments,
and honors the existing FPS/debug/status visibility controls. Hidden and expired
messages never reach the formatter. Visible status is delivered at the guarded
engine boundary with the existing first/drop/truncation policy and copied source
text. NULL sinks remain optional. The native heap-backed OSD text/raster queue
is replaced by caller-owned presentation; native OSDDisplayMessages returns no
raster updates. A later LK UI decides how to present status and its lifetime.
This does not remove any emulator execution, input or firmware validation gate.

The CD drive sector-head diagnostic also consumes the owned formatter. The
actual FAT CD IP date is assembled byte-for-byte as MM/DD/YYYY with a fixed NUL
terminator rather than sprintf. Its original layout is preserved. Synthetic
fragmented FAT16/32 ISO regressions check the exact date through real Cs2GetIP;
no real game/BIOS data is added. The remaining bounded IP token parser still uses
sscanf and is the next explicit native formatted-input dependency to replace.

A required OSD-object import gate rejects heap text and native format primitives.
The full linked engine now rejects printf/putchar/puts, the sprintf/snprintf and
variadic families, and native fprintf/vfprintf output alongside all earlier
file/process/clock/PRNG bans. Native sanitizer/runtime and math/string support
still remain; this is not yet a freestanding LK artifact. Three OSD probes bring
the temporary native export set from 98 to 101 without defining the final ABI.

Real-entry tests cover visibility/type/lifetime guards before argument access,
formatted status and percent-containing source withdrawal, first/drop metadata,
long input/truncation, unchanged arena usage, no native raster writes, repeated
PAL/NTSC frames, NULL sinks and close/reopen. All prior 760 allocation-failure
cases, BIOS/CDDA/backup/input/clocks/noise/error and original core gates remain
mandatory with unchanged timeouts.

## Field-bounded owned IP tokens

Actual Cs2GetIP now consumes a strict owned token helper instead of native
sscanf. Source windows are 10 bytes for item number (0x20), 8 for CD info
(0x38), 16 for region (0x40) and 16 for peripherals (0x50). Existing destination
capacities remain 11, 9, 11 and 17 bytes. Leading ASCII whitespace is skipped
only inside that field; copying stops at NUL, ASCII whitespace, source-window
end or destination capacity minus one. The complete destination is zeroed first,
so empty/short fields cannot retain stale text or consume neighboring version,
region, peripheral or game-name data. High bytes are copied literally, without
locale or ctype dependencies. Internal source/destination windows are disjoint.

A required actual CS2-object gate verifies the owned helper and bans formatted
input. The full linked engine also bans scanf/sscanf/fscanf, variadic families
and libc aliases, alongside all prior native output/file/clock/PRNG bans. The
helper is hidden inside the native profile; the existing 101-probe export set
is unchanged. Math/string and native instrumentation/runtime imports remain;
this is not yet a freestanding LK overlay.

A strict helper regression tests every source span 0..32 and destination capacity
1..32 with canaries, no source terminator, clipping, six ASCII whitespace bytes,
high bytes, cleared tails and empty arguments. The real fragmented FAT16/32
CD/CS2 regression repeatedly parses adversarial headers under PAL/NTSC: blank
fields beside nonblank guard data, whitespace tokens, maximum/high-byte fields,
region selection, exact date, zeroed stale tails and controller block release.
The synthetic backing image is restored and its existing hash/write checks remain
required. All previous 760 allocation-failure cases and original core/firmware
gates still run with their existing timeouts. No real ROM/BIOS data is added.

## Immutable SCSP initialization math

The selected SCSP engine now obtains its attack and total-level initialization
values from reproducible immutable integer tables. The attack result is derived
with exact integer arithmetic from the pinned rational seventh-power equation;
the total-level results are generated with 80-digit Decimal arithmetic and a
checked margin from half-integer rounding boundaries. The linear decay curve is
assigned directly. The generator's mandatory --check gate verifies the checked-in
source on every build. These are mathematical coefficients, not game/BIOS data.

Actual SCSP initialization consumes both owned table providers. Required native
entry regressions compare all 2048 envelope and 256 total-level entries against
the original libm equations on each target, including repeated PAL/NTSC lifetimes
and actual frames. Reference libm is linked only to the comparison executable;
the engine itself links without -lm and its direct dependency inventory rejects
libm. Existing exact SCSP/CDDA PCM regressions remain required. This preserves
the pinned integer audio coefficients and does not claim hardware accuracy or
performance measurements.

Three-bit timer-divisor diagnostics use exact bounded integer shifts instead of
pow(2, divisor). The complete SCSP-object gate rejects pow, and the linked engine
rejects native pow/exp/log families alongside all earlier native service bans.
Other floating arithmetic still uses compiler/runtime support. Native sanitizer
and string/memory support remain; this is not yet a freestanding LK artifact.
One read-only native table probe extends the temporary export set from 101 to
102 without establishing the final overlay ABI. All prior 760 allocation-failure
cases, source/mode checks and original emulator/firmware gates remain mandatory.

## Owned memory/string runtime with fortified failure semantics

The selected engine now routes memcpy/memmove/memset/memcmp and
strlen/strcmp/strcpy/strncpy to an explicit owned runtime module. Link wrapping
covers original core objects and the shared adapter/service objects. Providers
use bounded byte operations and naturally aligned 32-bit GNU alias words, with
no read beyond the requested count; memmove chooses the safe overlap direction.
String ordering uses unsigned bytes and strncpy retains its normal padding and
nontermination-on-clipping semantics. No heap, callbacks or native libc provider
is used. The runtime has a separate compilation boundary with builtin/loop-call
lowering disabled, so the compiler cannot silently turn it into recursive libc
calls. Compiler arithmetic and native instrumentation remain separate work.

Freshly downloaded ARM artifact 16585699726 from the prior 5390500 baseline was verified
against its exact 5,347,602-byte size and SHA-256
1ef8355dd8cb9ff009eabe39189b8c1fac87d45b8a2f7181e3ae6bb16c9b96de.
Its real import list also contains compiler-generated __memcpy_chk and
__strcpy_chk. These now consume the same owned providers only after capacity
validation. Overflow is a nonreturning target trap; it never becomes a normal
return or a partial copy. Three separate host/ARM process tests require SIGILL
for copy overflow, string overflow and zero-capacity rejection before source
access. Existing stack guards, sanitizer checks and their runtime dependencies
are not disabled or replaced by success stubs. The later LK exception/recovery
provider must preserve this fail-stop policy.

A required object gate rejects native memory/string/heap provider imports from
the owned runtime itself. The full linked engine also rejects all eight native
primitives and their two fortified variants. Portable regression compares with
host libc for alignments, lengths, overlap directions, unsigned ordering,
termination/padding, guards and valid fortified capacities. Full actual engine,
BIOS/CDDA, field parsing, SCSP tables and all 760 allocation-failure cases remain
required with unchanged existing timeouts. Wrappers are hidden inside the native
profile; the public 102-probe surface is unchanged. This is native core runtime
integration, not yet a playable LK overlay or a performance/hardware result.

## Module-lifetime stack guard and fail-stop compiler faults

The owned module now provides its private stack guard and routes native
__stack_chk_fail and compiler raise calls to a self-contained, nonreturning
fault provider. Stack corruption and arithmetic-failure dispatch record a local
fault code and execute a target trap. They do not return success, allocate,
format, call native POSIX signal handlers or attempt callbacks on an unsafe
stack. LK exception presentation/recovery remains a later integration stage.
The checked 5c01318 ARM artifact 16590063518 exposes exactly these remaining
native stack/signal imports; its 5,358,239-byte ZIP and SHA-256
24ca4d02c047483401194018f3ebe585fadf604d4dcc5ac988a25c473a93d452
were verified along with exact runtime source/mode correspondence.

The loader must call saturn_stack_seed with a nonzero boot value once, before
any protected module API call. Zero values and every reseeding attempt reject;
the guard remains stable across initialization failures, games, callbacks and
checked close. The engine refuses unseeded admission. No per-game rekey can
invalidate a live protected stack frame. Test fixture seeds are not a production
entropy source; supplying the boot value belongs to the future LK loader.
Guard visibility is hidden so the module/test provider cannot interpose on the
host C library's independent stack guard. Two bootstrap probes extend the native
bring-up surface from 102 to 104, without defining the final LK ABI.

Only this guard-initialization/fatal provider is built without self-protection:
a guard setter cannot protect itself against the value it initializes. Original
core protection flags and sanitizer gates remain unchanged. The separate test
driver is also unprotected while seeding, and a dedicated probe is explicitly
compiled with -fstack-protector-all (global guard on host; the observed global
ARM ABI on ARM). An object gate requires the compiler's guard/failure references.
Changing the probe's comparison value must trigger that actual generated check;
separate direct-failure and compiler-signal tests also require SIGILL. The provider
object must have no runtime imports, and the linked module rejects native
stack/raise imports. Existing fortified overflow traps remain mandatory.

Regressions also check unseeded/zero-seed rejection, immutable reseeding policy,
callback-time reseed rejection with live core frames, all prior 760 allocation
failures and the full host/ARM engine suite. This closes native stack/signal
services in the bring-up profile, not compiler instrumentation or a playable
hardware overlay. The next step is a separate freestanding production build and
checked LK ABI while retaining these native sanitizer/reference gates.

## Versioned LK caller boundary (native module stage)

`lk_api.h` now exposes a version-1 checked C function table without private
Yabause headers. The caller queries `saturn_lk_get_api(1, sizeof(struct
saturn_lk_api))`, verifies magic/version/table and config sizes, pointer width,
capabilities, arena limits/alignment and shared FAT/CD/BIOS selection sizes,
then calls `seed(nonzero_boot_value)` exactly once before protected entry.
The scalar-only query and seed provider alone are unprotected bootstrap code;
core protection and actual compiler-generated stack-failure probes remain.
This native ABI is architecture-specific: 32/64-bit layouts must never mix.

`begin` validates exact config size/version/width, flags and four zero reserved
words before translating to the private engine config. It refuses overlapping
arena/config storage, wraparound, bad alignment, unseeded admission and unknown
options. Active admission returns busy before inspecting a replacement config.
Typed checked media, BIOS, UTC, clock, two pads, AV, backup, RAM-cart, noise and
diagnostic callbacks use the existing owned engine lifetimes. Config metadata
is copied; callback context and selected CD volume/card remain borrowed through
successful checked close. BIOS and initial backup bytes are copied at begin.
The table preserves engine results: success 0, argument -1, busy -2, engine -3,
dirty -4, I/O -5. Failed saves retain dirty RAM/admission for retry; discarding
is an explicit separate call. Retained admission forbids unloading the module.

Session control (`engine.c`) now lives inside the shared core, rather than
being compiled into each test executable. The native inventory has 117 closed
exports, including the table query and engine probes; this is not yet a flat
production image/export policy. No complete savestate/reset, KPA worker or menu
capability is advertised. The public-only-header executable drives the actual
table through exact descriptor/unknown option rejection, unseeded/one-time
seeding, copied config/backup source withdrawal, callback reentry refusal,
PAL/NTSC SH-2 progress, AV/pads/clocks, 0/1/4 MiB carts and backup write failure,
retention, retry and close. Existing host and ARM/QEMU sanitizer/reference,
all 760 allocation-failure cases and BIOS/CD/CDDA gates remain mandatory.

## Closed freestanding production module (ELF execution stage)

`build_production.sh` compiles the actual pinned core and owned session into a
separate `-ffreestanding -fno-builtin -nostdlib` shared ELF. It uses no sanitizer,
native CRT, libc, libm or dynamic compiler runtime; compiler arithmetic comes
from the selected toolchain's explicit static libgcc. All core/service code
retains strong private global stack protection; only the one-time seed/fatal
provider and scalar bootstrap query are exempt. Production exports only
`saturn_lk_get_api`; engine internals and native test probes are private.

Mandatory checks reject any undefined symbol, DT_NEEDED/startup hook, native
interpreter/TLS segment, text relocation, search path, unexpected export or
non-relative dynamic fixup. The public-only-header API test links exclusively
to this closed module and executes original SH-2 programs through its function
table: PAL/NTSC, AV, pads, clocks, RAM expansion, copied backup, reentry refusal
and persistence error/retention/retry. Both host and ARM/QEMU native jobs must
also build and execute this production module before firmware can build; their
existing sanitizer/reference and all 760 partial-init fault cases still run.
The checked driver may use its host runtime; the module has zero such imports.
The artifact includes the module, sole-export policy, executable API driver,
link map, ELF/fixup/import/stack inventory, checksum and corresponding sources.

Freestanding compilation exposed `abs`, core-option `strcat`, and two literal
Netlink `sprintf` defaults previously folded into instructions/copies by GCC.
Owned concatenation and integer absolute providers close the first two; INT_MIN
traps before unrepresentable signed negation. Native tests compare boundaries,
alignments, empty/nonempty prefixes, guards and return pointers with libc and
require SIGILL for INT_MIN as well as all previous fortified failures. Pinned
Netlink default strings now use exact NUL-inclusive copies, without introducing
stdio formatting. Existing selected-device behavior is unchanged.

This ELF still uses the native loader for segment mapping, zero-filled BSS
and relative relocation. It is not a flat KPA overlay and is not packaged as
playable Saturn firmware. No KPA worker/menu or complete savestate/reset is
advertised. The next step is a checked fixed-layout ARM image and real flat
loader execution of this sole-entry table, preserving all native gates.

## Checked flat image and real loader execution

`pack_image.py` extracts the closed production ELF into a deterministic relative
layout. The ARM target must be little-endian ARM32 EABI5 soft-float; host proof
uses x86-64. It accepts only disjoint bounded PT_LOAD segments, a sole executable
LK query, initialized writable relative fixup targets and in-image addends. It
rejects native imports/startup/TLS/interpreter requirements, W+X segments,
symbolic/unsupported/duplicate fixups, truncated records and mismatched ABI.
The output has no dependency on an ELF or dynamic-symbol loader.

The 64-byte little-endian `SATFLAT1` header contains format/header sizes,
machine/pointer width, image/data extents, query offset, fixup count/table/data
offsets, CRC32 build identity, LK ABI version and zero reserved words. Sorted
8-byte records contain a 32-bit target offset and a 32-bit relative addend;
the pointer-width-specific load writes `base + addend`. File size is exact:
header + records + initialized data. Image extent includes zero-filled BSS.
Limits are 16 MiB image, 65,536 fixups and 4 KiB destination alignment.
`flat-layout.json` records extents, segments, counts, CRC and ELF/image SHA-256;
`flat-identity.h` binds the execution fixture to this exact build. CRC detects
wrong builds/corruption and does not authenticate executable code.

`image.c` is a portable allocation-free loader. It checks all byte counts,
target/width/ABI, identity, ordered aligned fixup spans, overflow and destination/
source/output disjointness before any write. Rejection preserves storage and
output. Success clears the complete image including BSS, copies data, applies
relative pointers and returns the query address. Source bytes remain immutable
during load. The caller supplies separate executable image storage, synchronizes
instruction/data caches before entry, then queries/validates the public table
and seeds once. Storage must remain live until checked end releases admission;
it is distinct from the aligned 64..256 MiB machine arena.

Both production jobs now execute the same original public-API fixture through
this loader at two different bases and again at the first base. The driver
links no Saturn shared object and uses no dlopen: only the returned flat query
can supply the real core. It proves BSS/guard/seed reset, PAL/NTSC SH-2 frames,
AV/input/clocks, RAM carts and backup failure/retention/retry. Negative image
fixtures cover identity/data corruption, target/ABI/format/reserved metadata,
truncation/trailing bytes, overflow, aliasing, capacity, bad/duplicate/unsorted
fixups and unchanged output/storage. Separate malformed real ELF cases reject
before the packer publishes files. Existing native/production ELF execution,
all sanitizer/reference and all 760 partial-init fault cases remain required.
The artifact includes the flat image, executable fixture, layout/identity,
module inventories and exact corresponding source. No media assets are added.

This completes in-memory flat loading under host and ARM/QEMU software tests;
KPA FAT selection, executable-slot ownership/cache wiring, persistent worker,
menu, reset and complete savestate integration remain subsequent steps. Saturn
is not yet selectable/playable in KPA firmware and no device is flashed.

## Guarded read-only FAT image lifetime

`image_fat.c` connects the checked flat loader to the real FAT16/32 reader.
A zero-initialized `saturn_image_fat` object holds the image/API lifetime;
`load` accepts a canonical absolute file path, an exact build identity, a
separate staging span and caller-owned executable storage. It snapshots request
and path before I/O, checks overflow/alignment/disjointness against the object,
request, volume and callback contexts, and rejects exFAT or invalid file geometry.
There is no heap, stdio, OS loader, archive or FAT write operation in the wrapper.

The complete bounded file is read through `fat_open`/`fat_read`; partial reads
and identity/layout failures publish no API and leave executable bytes unchanged.
After any attempted payload read the complete selected staging extent is cleared,
including unread tails. After verified copying, `sync(context, base, bytes)` must
synchronize data and instruction caches before the query runs. Cache failure or
an invalid descriptor clears the written executable image and publishes no API.
The descriptor must reside inside the image, match all public sizes/target/
capabilities/limits, and contain nonnull in-image operation pointers. Query does
not seed the private guard; the caller still seeds once before machine entry.

A busy/ready object rejects reload before reading another request. Callback-time
reentry/release is refused during I/O/cache work. After loading, release refuses
while `api->retained()` reports a live machine, including dirty save retention.
Successful release retires metadata; executable storage remains the caller's
until it is freed/reused. Source volume/card/staging/request are not borrowed
after load returns. The caller serializes threads: this phase guard is not yet
common KPA admission or a physical executable-slot allocator.

The mandatory production host/ARM/QEMU fixture stores the actual built flat image
in fragmented FAT16 and FAT32 cluster chains. It verifies no card writes, request/
path withdrawal during block callbacks, source volume withdrawal before real
SH-2 execution, staging cleanup, sync-before-query, live-session release refusal
from real core callbacks, and exact API execution without linking a Saturn shared
object. Negative cases cover aliases, canonical paths, unsupported exFAT, short
reads after a copied prefix, oversized file metadata, wrong build identity,
cache failure, null and escaped descriptor operations, and ready/loading reentry.
Existing native/closed ELF/flat runs, sanitizer/reference checks and all 760
partial-init failure cases remain mandatory. No original timeout is relaxed.

This completes FAT image loading in software. The KPA layer below binds common
admission, physical windows and cache synchronization. Real BIOS/CD sessions
through the flat API, worker/AV/menu/reset and complete savestate integration
remain. Saturn is not yet a playable KPA menu system.

## KPA shared admission, reserved windows and real cache service

`emu/saturn/saturn_kpa_owner.c` now binds the FAT loader to actual KPA services.
`EMU_CORE_SATURN` extends the existing common critical-section arbiter without
renumbering older cores. Admission is acquired before the boot reservation,
FAT access, executable writes or cache maintenance. Loading/ready owners refuse
reentry. Every failed load releases admission; a successfully loaded image holds
it before machine begin and until checked release after the core is no longer
retained. Failed/dirty core close keeps the image, memory and common lease.

The existing boot-only `ayaneo_extended_arena_reserve` supplies exactly the same
256 MiB reservation already shared by Neo/PS1 and excluded from rewind. There
is no new physical address or fallback allocation. The aligned partition is:

| Span | Offset | Capacity |
| --- | ---: | ---: |
| Executable flat image/BSS | 0 | 16 MiB |
| Temporary input staging | 16 MiB | 20 MiB |
| Owned machine arena | 36 MiB | 220 MiB |

Preflight rejects unavailable, smaller, unaligned or wrapping reservations,
output aliases, overlap with fixed LK/menu/heap/stack/library/archive windows
`[0x40000000, 0x63600000)`, radio/Wi-Fi/RA DMA, owner metadata, the FAT volume or
its context. All spans come from the already mapped boot reservation; the
allocator's existing usable-island/rewind exclusions remain unchanged.
The image path is fixed to `/cores/saturn.img`. The expected CRC must come from
the matching build manifest; it is not read back from the selected file.

`core_file_sync_code` exposes the existing LK D-cache clean, I-cache/branch
predictor invalidation and DSB/ISB sequence after null/empty/wrap checks. Saturn
uses it before querying the image, with the complete initialized/BSS extent.
Existing core loaders keep their previous behavior. Only test builds use the
existing Linux cache primitive instead of privileged instructions; the firmware
build compiles the real LK path. The high-DRAM reservation already uses the
allocator's Normal-WriteBack mapping; no new MMU mapping is introduced.

The API is deliberately image ownership first: load, obtain the checked API and
machine view, seed once, begin on the returned machine span, then end and
release. The future worker serializes all transitions on one thread. Image
loading does not start a game, seed an arbitrary production value, choose a
BIOS or discard dirty data automatically. `emu/pico.mk` builds the real KPA
owner plus flat/FAT loaders only for KPA; no Saturn UI entry is enabled yet.

Mandatory host/ARM/QEMU tests compile the actual KPA owner, common arbiter and
cache helper. Platform reservation/critical-section primitives are deterministic
fixture providers. Tests prove every competing core is excluded before I/O,
wrong-owner release cannot unlock Saturn, reserve/read/cache callbacks refuse
reentry, invalid spans/contexts fail before I/O, and I/O/identity/cache failures
return the lease. Real fragmented FAT16/FAT32 loading then executes SH-2/AV and
backup writes in the owned 220 MiB machine arena. Failed backup save retains
admission and retry/end releases it. Pool-edge guards remain intact. Existing
FAT and owner tests share original synthetic FAT helpers, without media assets.

The integrated files also compile against the actual LK `include/stdint.h`,
which supplies fixed-width typedefs but no ISO limit/literal macros. Pointer
bounds and CRC constants use explicitly typed equivalents, preserving every
check. A mandatory host/ARM syntax probe isolates that exact header before the
owner fixture; a negative probe of the earlier form failed at `UINTPTR_MAX`.
The header and all owner/platform dependencies are in corresponding source.
The first ARM owner run also caught the legacy hand-written `memset` length
prototype (`unsigned long` versus ARM libc `size_t`). The cache source now
uses the platform string header instead of redeclaring it; strict warnings
and all cache/range checks remain enabled.

## Owned BIOS/CD session over the real flat module

`emu/saturn/saturn_session.c` now connects image ownership to actual machine
admission. A request explicitly supplies a direct `/bios/` .bin, an optional
direct `/roms/saturn/` ISO/BIN/CUE, the exact image identity, a nonzero stack
seed and the public AV/input/clock/backup/diagnostic configuration. Caller
selected typed media pointers and manual CPU bootstrap are rejected. The session
copies request/path metadata, validates scalar options and loads only after
all still-live spans have passed whole-pool exclusion checks.

`saturn_kpa_load_checked` adds bounded caller ranges and synchronized writer
preparation before any image/FAT/cache access. Requests, copied metadata, path
buffers, callback addresses, contexts and initial backup bytes must exclude the
complete reserved pool. Callback code cannot point into an image about to be
overwritten. Preparation runs under common admission after preflight; failure
releases the lease without SD reads. Existing simple image-load callers retain
their original entry point.

`saturn_kpa_call` holds the owner's transition guard for an entire synchronous
module operation, including media selection before a machine is admitted.
Read/cache/clock/AV/save callbacks cannot release/reload the image or obtain a
new API while an operation is in progress. This closes the lifetime interval
between loading an unseeded image and starting the actual core.

The session seeds once, opens checked BIOS/CD metadata through the loaded
public table, then calls begin on the owner's 220 MiB machine span with BIOS
reset vectors (no manual bootstrap). Source selection metadata is forgotten
after begin; BIOS and initial backup bytes are copied into owned memory.
Attached CD retains the volume/card through close. Request/path buffers may be
withdrawn during writer preparation because their snapshots are already live.
BIOS-only sessions may withdraw the source volume after begin.

Frame, backup dirty/copy/flush and bounded WRAM diagnostics go through the same
guarded call path. Caller outputs exclude the entire pool, session metadata
and live contexts. A failed frame parks further frames while backup recovery
and close remain available. Normal close retries dirty persistence and retains
admission on failure; discard requires an explicit request. Incomplete failed
initialization also keeps admission if the core cannot prove cleanup. A worker
must serialize calls on a dedicated stack outside this reusable pool.

Mandatory host/ARM/QEMU tests boot original generated 512 KiB reset fixtures
from fragmented FAT16/FAT32 through the real KPA owner and flat image. Twelve
PAL/NTSC BIOS-only/ISO/mixed CUE sessions verify reset PC/SP via SH-2 WRAM
counter/stack writes, owned backup bus writes and AV. The CUE contains generated
cooked data plus a separate mathematical AUDIO track; existing exact CDDA PCM
tests remain unchanged. No real BIOS, ROM or audio recording is supplied.

Negative cases cover pre-I/O caller aliases, blocked competitors, invalid
selection/options, writer failure, missing/short media, partial BIOS reads and
CD I/O failure injected after typed selection but before core initialization.
The latter proves the actual core's CS2 path uses the attached medium. Tests
also prove request/path withdrawal during preparation, BIOS source withdrawal,
callback reentry refusal, dirty-save retry, explicit discard, failed-clock frame
parking and byte-identical read-only card contents. Existing native/production/
flat/FAT/owner runs, LK-header probes, strict warnings and all 760 partial-init
failure cases remain mandatory, with all original timeouts retained.

`emu/pico.mk` now compiles this session into KPA alongside its owner. This is a
software session entry point, not yet the persistent worker, selectable UI,
reset/savestate implementation or a hardware-tested release.

## Exact ARM module in the SD template

The complete integration workflow downloads `Saturn-native-arm-linux-NOT-FOR-FLASHING`
from the same run after both Saturn gates pass. `SATURN_BUNDLE` opts the normal
`make_sdcard.sh` entry point into `build_sdcard.py --saturn-bundle`. The new
`package_sd.py` validates every input before replacing an existing output tree.
It accepts only ARM32 EABI5 soft-float production output, not the host probe.

The card receives the exact QEMU-tested flat bytes as `/cores/saturn.img`, with
`/cores/saturn.json` describing the matching CRC, SHA256, API version, layout and
corresponding-source identity. This is the path the existing KPA owner loads;
the future worker must pass this matching build CRC, never infer an identity
from an arbitrary image. CRC/SHA identify bytes and do not authenticate code.
The packager checks all ordered relative fixups, file/data/BSS bounds, the
production ELF identity, sole API export and empty imports, exact build sums,
pinned upstream inventory, all 1,226 original vendor blobs/modes, platform
session sources and the corresponding source archive before any card writes.

`/licences/yabause-pico` carries COPYING, the exact port README from that source
archive, upstream inventory, original flat layout and complete corresponding
source. Its SHA256SUMS can be checked from the card root. `/roms/saturn` is empty;
`/saves/saturn/README.txt` explains explicit 512 KiB BIOS selection, direct
ISO/BIN/CUE input, absent media and the current session-only integration.
No Saturn worker, scanner/menu entry, reset or savestate is enabled by packaging.
Omitting the bundle removes all Saturn-specific output on a clean template
build and preserves the existing optional core contracts.

`package_test.py` exercises the actual production SD entry point with the real
ARM artifact, legacy-core coexistence, matching identity/notices/source, empty
media, omitted-bundle removal and whole-output preservation across malformed
headers, CRC/fixups/layout, ELF exports/imports, missing files and source errors.
The ARM job additionally runs the actual `saturn-session-test` under QEMU on
`cores/saturn.img` extracted from the newly generated card. Thus the delivered
bytes execute the real FAT16/32 BIOS reset, mixed CUE, PAL/NTSC SH-2/AV and dirty
backup retry/discard fixtures, not a header-only packaging substitute. All prior
native/ARM and partial-initialization failure gates remain required. The source
artifact also includes these packaging helpers and the SD Python entry point.

## Boot-selected permanent Saturn stack

`emu/saturn/saturn_boot.c` is now called by the KPA frontend before rewind's
first map. It reads only the first 64 image bytes through real FAT16/FAT32,
checks the ARM32 flat ABI and bounded file/data/BSS/record layout, then explicitly
requests Saturn's stack. This structural boot probe does not execute or stage
the module and does not authenticate it; the owned launch loader still checks
full CRC, exact externally selected build identity, fixups and the API. Missing,
short, malformed, unsupported-target and exFAT inputs do not request memory.
A Saturn-only card can now reserve memory without a Geo/PS1 overlay being present.

The shared arena remains exactly 256 MiB at its original address. When Saturn
is requested early and the largest mapped usable island has another 2 MiB to
spare above the existing 128 MiB rewind floor, the mapper permanently excludes
one additional MMU section immediately after the pool. Its first 256 KiB are
`EMU_STACK_SATURN`; the remaining section tail also stays out of rewind for the
whole boot. The region is selected from the existing mapped usable mblock,
never a new hardcoded physical window, recovery/LK area or radio/RA DMA hole.
The eight parked-core slots at 0x5fe00000..0x60000000 keep their exact IDs and
addresses. The shared slot-ID header prevents the mapper and thread helper from
disagreeing on Saturn's appended ninth ID.

`ayaneo_saturn_stack_reserve` is a frontend boot-only request. A late request,
failed mapping or insufficient memory returns NULL/zero without stealing an
already live rewind ring. At the old exact memory threshold, Neo/PS1 still
receive their unchanged 256 MiB pool and rewind still keeps 128 MiB; only the
extra Saturn stack is unavailable. `ayaneo_emu_stack` subsequently returns the
stable reserved view without remapping, including after a rewind reset. The
thread helper creates Saturn on that stack and returns NULL if it is missing
or oversized; it cannot silently use the small LK heap. Existing cores keep
their historical fallback behavior. No Saturn thread is started by boot probing.

The real platform mapper and actual thread helper are exercised in twelve
fresh-boot scenarios on host and ARM QEMU: ordinary/old reservations, constrained
DRAM, failed/late mapping, Saturn, exact old/new size thresholds, fixed frontend
windows, network hole and the 4 GiB ceiling. Tests check the full 2 MiB exclusion,
unchanged old stack addresses, idempotent reservation, rewind reset survival and
absence of Saturn heap fallback. A separate bounded FAT boot probe test runs
on host and ARM with malformed/short/missing images, untouched media and failed
reservation results. The actual minimal LK stdint probe covers the new helper,
and the complete firmware checks that `saturn_boot.o` was compiled. These new
gates supplement the prior core, packaged-image and 760 partial-init checks.
Corresponding source includes the real mapper, caller, stack headers and tests.

## Persistent Saturn Kick/Done worker

`emu/saturn/saturn_worker.c` provides the frontend's serialized command entry
points for begin, frame, retained status, backup dirty/copy/flush, bounded WRAM
read and normal/explicit-discard close. The first begin creates `saturn_emu` on
the boot-reserved `EMU_STACK_SATURN` slot using `thread_create_on_stack`, then
reuses that same thread across sessions. No command runs inline or uses a heap
stack. Missing stack or failed thread creation can be retried; failed resume
poisons the allocated thread/stack until a fresh boot, without recreating it.
Boot probing itself still starts no thread.

Every request reserves the command gate under the real critical-section API,
snapshots launch metadata and bounded BIOS/media paths, signals Kick and waits
for Done (retrying interrupted event waits). The worker calls the existing
session/owner APIs. Core frames and digital input, clock, video/audio, writer
preparation and save callbacks therefore execute on that same dedicated stack.
Initial backup and request/path metadata may be withdrawn after begin returns;
volume/card and callback contexts/code retain the session's documented lifetime.
Output buffers stay live until their synchronous command returns. Once adopted
by the frontend, only this worker may call the session/owner APIs directly.

Callback reentry and concurrent requests return BUSY before touching command
state. Outputs and still-live launch contexts, volume, backup and callback code
cannot alias the worker's private control state or stack. The owner additionally
rejects a FAT read callback inside the shared pool before preparation or any
image I/O; loading cannot overwrite its own reader. Request/path/initial-backup
references are cleared after begin. Failed frame parking and failed/dirty close
preserve the existing lease and retry rules; only discard=1 abandons unsaved
backup. An already idle close is idempotent. Backup operations are not full
savestates; no unsupported reset or menu state operation is fabricated.

The existing real BIOS/CD test compiles a second time through the production
worker API. The only replacement boundary is LK scheduling/events/physical
stack reservation: pthreads provide a real 256 KiB stack with inaccessible guard
pages. All FAT16/32, image loading, actual owner/arbiter/cache, BIOS vectors,
PAL/NTSC SH-2 frames, two digital pads, AV, media/source withdrawal and backup
retry/discard paths stay real. Every callback verifies its thread and stack.
A separate concurrent caller checks BUSY behavior, and both threads receive an
interrupted event wait. Normal, absent-stack, failed-create/retry and failed-
resume/never-recreate scenarios run on host and ARM QEMU. The ARM packaging test
also executes this worker on the image extracted from the newly generated SD
card. Existing direct-session, boot/mapper, core and 760 partial-init gates are
retained. The complete KPA build must compile `saturn_worker.o`.

The corresponding source includes worker/dispatcher, scheduler test provider
and test headers. This completes the reusable worker entry point; hardware
video/audio/input presentation, frontend pacing/menu and full states remain
separate integration work. The native core's ABI and executable bytes need no
worker-specific imports or a new format.

## KPA hardware services around the persistent worker

`emu/saturn/saturn_lk_host.c` now binds the owned machine to actual KPA
RGB565 presentation, 44,100-Hz stereo output, PAL/NTSC display frequency,
positive digital-pad snapshots, watchdog service and wrap-extended GPT4 time.
Optional explicit clock/input callbacks still forward to their original context.
There is no new framebuffer, heap allocation, thread or physical memory window.
Frames continue to run on the permanent guarded 256-KiB worker stack. Pause
mutes audio and rejects frames; a failed frame or malformed AV parks subsequent
frames while backup access and checked close remain available.

The renderer copies RGB565 synchronously into its existing scratch buffers but
also borrows its last picture for menu glass. Successful core close therefore
runs the new synchronous session `finish` callback while common admission is
still held: silence audio, restore aspect/filter/ratio, forget that borrowed
picture through resizer restore, restore default display VFP, then forward caller
cleanup. Failed dirty close retains both display state and memory for retry or
explicit discard. This is not a menu repaint/snapshot implementation.

Original callback contexts/functions hidden behind the hardware adapter are
excluded from pool writes before writer preparation or image I/O. Eight bounded
inline extra live spans also remain protected from diagnostic/backup outputs
through close. Direct session and worker callers retain the same pre-I/O
validation, busy guards and dirty-close semantics; close callbacks run only on
successful engine cleanup. The hardware adapter flushes the card writer and
refuses pending writes before changing the display or starting BIOS/CD execution.

The mandatory production pipeline now runs independent service-contract tests
for GPT4 wrap, cached pads, invalid geometry/audio, pause, callback reentry and
restore-before-release. It then executes the exact real flat BIOS/CD machine
through the hardware adapter and guarded worker for normal, unavailable-stack,
thread-create retry and poisoned-resume scenarios. The original direct session,
worker, owner, mapper, 760 partial-init-failure and package gates remain required.
ARM packaging re-executes the hardware adapter on the image extracted from the
SD template. Full firmware must compile the new hardware adapter object as well
as the worker. At that stage corresponding source included 1,333 files: all 1,226 pinned
upstream files, the adapters/tests and actual KPA declarations/build sources.

## Descriptor-selected SD launch over the owned worker

The new menu-facing `saturn_lk_begin_card` carries the explicitly selected BIOS,
optional ISO/BIN/CUE, PAL/NTSC, RAM cartridge, RTC, pad ports and initial backup
through `saturn_worker_begin_card` and `saturn_session_begin_card`. Its request
requires `image_identity == 0`; identity comes from `/cores/saturn.json`, with no
fallback to a fixed compile-time CRC. The original explicit-CRC launch APIs and
all their regression tests remain available independently.

Descriptor and image-header reads occur on the actual worker, after common
admission, all live-span exclusions and synchronized card-writer preparation.
The descriptor temporarily uses the already reserved staging span; no new
allocation or physical window is introduced. Its input is bounded to 1,536
bytes and the closed fourteen-field package-v1 JSON schema. Unknown/duplicate
keys, missing fields, overflow, leading-zero/fractional/signed numbers, escapes,
invalid hash syntax and trailing input refuse. All target, API, layout, path and
CRC fields must match the selected flat image header before executable writes
or cache operations. The existing complete image loader then independently
checks the expected CRC, fixups, entry table and public API before BIOS/CD boot.
Hash strings are format-checked metadata here; the runtime CRC is build identity
and corruption detection, not executable authentication. Host packaging retains
its independent full SHA256 checks.

Failed descriptor reads clear any attempted staging payload and release the
lease without changing executable memory; missing/short I/O returns -5 and
malformed/mismatched profiles return -3. Callback reentry, writer failure,
source withdrawal, scheduler failure, dirty-backup retry and close cleanup keep
the original semantics. The direct session and real hardware-worker routes both
execute original SH-2 BIOS/CD fixtures on fragmented FAT16/32. Negative profile
cases assert no executable/cache writes and unchanged complete disk contents.
ARM package verification executes the card-selected hardware path with the
exact `saturn.json` and `saturn.img` extracted from the delivered SD template.

## Saturn scanner, both menu themes and selected SD session

`GBA_CONSOLE_SATURN` is appended without changing any prior system ID. Only KPA
lists direct unarchived ISO/BIN/CUE children of `/roms/saturn`; aliases, nested
folders, archives, oversized CUE files and exFAT are excluded. The selected file
is recovered by unique cluster/size/extent identity and reopened before use, so
the menu's shortened display name cannot pick a different long file. Both
Current and Classic arrays, order, names, logos and generated resources include
Saturn, and both cold/return launch sites dispatch to `saturn_sd_session`.
Procedural original Saturn artwork accompanies both generated menu packs.

The explicit prelaunch page lists up to sixteen owned, exactly 512-KiB `.bin`
BIOS files from `/bios`; Start requires a selection. The player chooses PAL/NTSC,
no/1/4-MiB RAM cartridge and backup Off/Load saved/New blank. Missing/short saved
backup refuses startup; formatting is never an implicit read-error fallback.
The current configured UTC clock and a nonzero stack seed accompany those
choices to `saturn_lk_begin_card`. Frames and all core calls stay on the owned
worker; the frontend never executes a core frame inline or obtains extra pool
memory. Rational GPT4 deadlines cap frame rate at 50/60 Hz and handle wrap/slow
frames without a catch-up burst, alongside the matching display VFP.

The Saturn input namespace supplies the six face buttons, Start, D-pad and L/R
without unsupported rewind/save/reset jobs. Default physical A/B/Y/X are Saturn
A/B/X/Y; R2/L2 are C/Z. Controls can rebind these through the existing map system.
The in-game menu pauses before drawing; it offers resume, controls, backup save,
brightness/volume, normal exit and explicit discard. Failed frames park resume;
failed save/close retains the lease and menu for retry or discard. Power-off is
requested only after successful close, with the same failure behavior.

Internal backup is independent of future manual/automatic savestates. Its path
uses the full selected media stem, not the shortened list label:
`/saves/saturn/<stem>.bkr`. Publication flushes the card writer, writes exactly
64 KiB and reads it back before the core can clear its dirty flag. New blank is
an explicit overwrite choice; Off does not authorize an implicit discard. The
owner also excludes a pool-aliased FAT writer callback before any I/O. No BIOS
or game file is written. FAT writes are not a transactional/power-loss-proof
filesystem operation; retained dirty RAM supports write/close retry while on.

The Linux frontend fixture explicitly selects the FAT writer's existing
`FAT_WR_LINUX_TEST` pthread-mutex provider (with `-pthread`) on host and ARM. This
keeps real write serialization in QEMU; the firmware retains its LK mutex path.

Mandatory host tests execute the real scanner and FAT16/32 selected-path logic
on both KPA and non-KPA profiles. The actual frontend state machine runs with
real FAT readers/writers on host and ARM QEMU, with deterministic hardware
services checking explicit options, pad conversion, timer wrap, pause/controls,
backup readback, dirty-close/discard, failed start, power cleanup and unchanged
media. Existing actual core/worker/descriptor tests and all prior core/input/menu
gates remain. The full LK build must compile the new runner/path objects and
verify Saturn assets in both packs. Corresponding source contains 1,365
files including all 1,226 pinned engine files and the new UI/build/test sources.

This is an experimental software-connected Saturn frontend, not a hardware
performance or compatibility result. At that stage reset and full manual/automatic savestates
remained pending. That frontend stage is green; the retained-reset integration below is the
next stage before full states and separate suspend/resume storage.

## Retained owned-BIOS CPU/device reset

The menu now dispatches a paused `saturn_lk_reset` through Kick/Done, session and
owner guards to the actual `YabauseResetNoLoad` implementation. It restarts CPUs
and device state from BIOS bytes already inside the admitted arena. No core
close/reopen, BIOS/image reload, stack re-seed, arena reacquire or implicit file
save occurs. Selected CD metadata, RAM cartridge and owned clocks stay bound.
The 64-KiB backup and dirty flag survive reset, including unpersisted data.

Reset requires a healthy owned-BIOS session; synthetic bootstrap and previously
faulted execution refuse. The hardware adapter requires pause, mutes audio and
stays paused after success. Arena used/live counts and the backup pointer/dirty
flag must remain unchanged across the operation. Any device/I/O/allocation fault
parks frames and further resets while preserving the admitted span and backup
copy/save/checked-close recovery. The frontend keeps the failure menu and never
resumes a failed reset. The original close/discard paths still govern release.

The reset capability extends the exact public LK table with a checked function
pointer. Protocol/config version 1 stays unchanged; table size and capability
mask must match exactly. Old table sizes refuse query, and old core/firmware
pairs must be recovered together. The flat build CRC/descriptor binds each new
pair; the image loader validates the reset pointer inside executable memory.
The native probe export map explicitly adds `saturn_engine_reset` (89 exports);
the production module still exports only the bootstrap query and imports no
native runtime services.

The real flat BIOS/CD fixture resets repeatedly in PAL/NTSC on fragmented
FAT16/32 through direct session, actual guarded worker and the KPA hardware
adapter. It asserts cleared high-WRAM counters, resumed execution from BIOS
PC/SP, byte-exact dirty backup, no BIOS reload/save/cache/arena reacquire and
continued exclusive ownership. A CD read failure during reset must park all
frames/resets while exact backup remains recoverable. Public callback reentry,
bootstrap refusal/old table size, hardware pause/failure guards and the actual
frontend's Reset row are covered. These gates also re-execute on the packaged
ARM module, alongside all original core, allocation, scanner and menu checks.

Full manual states and automatic suspend/resume remain the next integration
steps. Keep their storage/lifetimes separate; reset support does not imply a
serializable whole-machine state. Hardware/performance remains untested.

## Bounded native component capture (serialization bring-up)

The core now routes the pinned MemState primitives through `state_io.c`, one
synchronous caller-owned stream bounded to 16 MiB. Count/write/read modes check
multiplication, address wrap, cursor bounds, negative offsets, header lengths,
backpatch extents and overlapping buffers. Faults latch until end, suppress
further transfers and retire the borrowed pointer. There is no allocation or
native file provider. Upstream input is still verified against all 1,226 pinned
blobs/modes; preparation replaces the unsafe shared MemState implementation.

The exact LK descriptor appends `capture_size` and `capture`, with capture bit
`0x400` and the complete capability mask `0x7ff`. Old table sizes are rejected;
paired firmware/core recovery remains mandatory. The FAT image admission also
checks both function pointers inside the admitted executable image. Production
still exports only `saturn_lk_get_api`, with zero native runtime imports. The
native test profile has 120 explicitly enumerated exports.

Capture measures before writing and refuses short buffers without changing
output. It rejects the emulation arena, holds the engine busy guard and checks
that arena used/live counts remain unchanged. `SATCAP03` records format version 3
and native pointer width followed by the actual CART, CS2, master/slave SH2,
SCSP/68K, SCU, SMPC, VDP1/2, native cartridge RAM, owned-service state and
WRAM/backup serializers. It bypasses the upstream
whole-state screenshot/movie/temporary allocation path. All buffers must be
valid caller-owned allocations outside the module, callback state and arena.

This is **capture-only internal bring-up**, not a restorable whole-machine
state or portable interchange format. The explicit CRAM block below supplies
the RAM-cart contents omitted by upstream CART. Owned-service state is included
as described below; renderer/timing details,
media/build identity and a fully preflighted import still require integration.
The frontend therefore offers no state-slot Save/Load or automatic snapshots.
Capture now runs through the serialized session/worker/paused hardware route
below. Native layouts and pointers must not be persisted as an allegedly
reusable save file.

Host and ARM/QEMU gates exercise real native and closed production modules, plus
the relocated flat image: repeated exports must be byte-identical; all fifteen
chunk IDs, lengths and final extent match; the backup chunk is byte-exact;
short buffers and arena aliases refuse; callbacks cannot reenter capture;
CPU counter, callback counts and backup dirty/data remain unchanged; execution
continues afterward. The bounded stream unit independently covers overflow,
truncated headers/data, negative offsets, overlap, count limits and fault
retirement. All existing allocation, reset, owner, worker, FAT and packaging
gates remain enabled.

## Serialized capture through the permanent worker

`capture_size` and `capture` now pass through session -> owner -> exact core
API. New worker commands dispatch both operations on the reused, guarded
256-KiB Saturn thread with the existing Kick/Done protocol. No caller-thread or
heap-stack fallback is added. Only one outstanding command is admitted;
callbacks and concurrent callers receive busy status before dispatch. The
worker clears its output borrow on return, including errors and short buffers.
The shared public `SATURN_LK_CAPTURE_MAX` keeps every layer at the core's 16-MiB
limit without changing the existing table size, config or capability mask.

Session output validation excludes the whole 256-MiB owner pool (image,
staging and machine), session BSS, live context/volume and copied extra caller
ranges. Worker admission additionally excludes its private BSS and complete
stack, including spans that begin outside but overlap it. Hardware admission
also excludes its own state and requires a prepared, healthy **paused** session
for measurement and writing alike. Capture leaves it paused and keeps common
emulator ownership. A core capture failure parks later captures/frames while
backup copy/flush and checked close/discard remain available. Argument errors
such as short output leave a healthy session usable.

The original generated BIOS/CD fixture now captures the actual admitted flat
machine repeatedly in PAL/NTSC on fragmented FAT16/32, with BIOS-only, ISO and
mixed CUE/BIN selections. It runs through direct session, real worker, hardware
adapter and packaged-card-selected routes, including scheduler failure cases.
Identical exports, exact dirty backup, unchanged CPU counters, input/clock/AV
callbacks, no media reads/BIOS reload/cache sync/arena reacquire, rejected
pool/stack/live aliases, unchanged short buffers, retained all-core exclusion
and continued frame/reset/close behavior are mandatory. The hardware boundary
fixture separately checks running/idle refusal, paused measurement/writing,
reentrant exclusion and capture-failure parking with backup/close recovery.
All fixtures retain the existing checks and timeouts on host and ARM QEMU.

This completes command/lifetime routing for the capture-only bring-up format;
it still supplies no verified import, full-state completeness, user file slots
or automatic suspend. No new menu entry advertises Save/Load.

## Complete native RAM-cartridge capture

The bounded export now includes the actual admitted 1- or 4-MiB RAM cartridge.
Before either count or write, the engine verifies the cartridge object lies
inside its arena, its native type matches the copied selected mode, and its
entire RAM backing lies inside that same arena. Absent cartridge mode requires
no RAM backing. A mismatch fails capture and parks the core; it never substitutes
blank RAM or follows an unchecked pointer.

The CRAM block was introduced by `SATCAP02` (format 2) and is retained unchanged
in the current `SATCAP03` (format 3). After the
original nine component chunks and before the owned-service/WRAM chunks, `CRAM` version 1
contains two native uint32 fields: selected MiB (0/1/4) and RAM byte length
(0/1,048,576/4,194,304), followed by every byte of the selected native backing.
An absent cartridge still emits the two zero fields, with no RAM payload.
Upstream CART remains untouched and continues to record native type separately.
No allocation, native file, BIOS read, callback or arena reacquisition is added.
The shared 16-MiB bound, public API table/config/capability mask and serialized
worker/paused-hardware contracts are unchanged. Clients must check the envelope
version; version 1 lacks this payload, and version 2 lacks the service chunks below.
These versions are not interchangeable. None is an advertised restorable
whole-machine state.

Original generated SH-2 fixture code now writes distinct bytes through the real
bus into both 1-MiB banks, the last byte of the second bank, and the final address
of the 4-MiB cartridge. Export tests check the mode, exact metadata/chunk length,
all RAM bytes including untouched zeroes, missing-cartridge emptiness and the
format version. Native, closed production, relocated flat and real generated
BIOS/CD sessions run PAL/NTSC with no/1/4-MiB selections. The latter also run on
FAT16/32 through direct session, actual worker, paused hardware and packaged-card
routes after repeated retained resets. All existing deterministic-export,
short-buffer, alias, callback/time/AV/CPU/backup preservation and failure/close
recovery gates remain enabled, with their original timeouts.

## Read-only owned-service capture

Native capture format 3 (`SATCAP03`) adds four version-1 chunks after CRAM and
before WRAM. Fields are written individually with native fixed widths; no
structure padding or callback/context pointers are serialized.

| Chunk | Payload bytes | Fields in order |
| --- | ---: | --- |
| ORTC | 12 | uint64 UTC seconds; uint32 fraction in 1/60000-second units |
| OTIM | 20 | uint64 monotonic microseconds; uint32 thirds fraction; uint32 sampled flag; uint32 external-source flag |
| ONOI | 4 | uint32 current owned xorshift32 state |
| OPAD | 532 | uint32 connected-port mask; two records of int32 cursor, int32 size and all 256 wire bytes |

Internal RTC/tick/noise capture helpers only read their existing state while
the engine busy guard is held. They do not sample the host clock or input,
advance time, consume PRNG output, publish ports or invoke native services.
The current positive-pad wire/cursor/size records are copied directly from the
actual SMPC peripheral ports. Callback/context bindings remain process-owned;
they are not data that a future import may recreate from stored addresses.
Faulted sessions continue to refuse capture, so failure flags are not resumable
state in this bring-up format. The existing public API/capability/table,
16-MiB limit, lifetime guards and paused hardware admission remain unchanged.

The new mandatory host/ARM service fixture verifies exact PAL/NTSC fractions,
RTC saturation, virtual rational ticks, external samples, zero capture-time
callbacks, failure/release state and the exact non-consuming PRNG sequence.
Actual public native/closed/relocated-flat fixtures validate all four chunks for
both external and virtual clock modes and connected/unplugged ports. BIOS/CD
fixtures check exact values after four frames across retained resets through
direct session, persistent worker, paused hardware and packaged-card routes.
Existing repeated-export equality also proves capture leaves those newly
included bytes unchanged. No check or timeout is disabled.

This completes export of the owned RTC/tick/noise/pad state, not a verified
whole-machine import. Renderer/framebuffer and remaining device/timing state,
identity-bound structural validation, restore, checked manual file slots and
separate automatic suspend/resume remain pending. The menu still advertises
neither a full state slot nor loading an unvalidated snapshot.

## Checked fallback and next executable integration

The fully green fallback is
[`79f7f1c94b219807f7a33041a5c8b89a25c67dd7`](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/79f7f1c94b219807f7a33041a5c8b89a25c67dd7),
with [Extended run 49030190807](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/49030190807)
and [Neo run 49030190811](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/49030190811).
Fresh job logs verify complete native RAM-cartridge capture on host/ARM QEMU,
real guest bank/end writes, every byte/length/version, BIOS/CD worker/paused
routes, all earlier lifecycle checks and complete firmware.
Firmware artifact 16640932421 was independently downloaded: 48,056,052 bytes,
SHA256 `dd24c20be1aaddae23fec3cbf71d5da93504796b2f70a082e018babd116f11e6`.
Its nine Saturn files exactly match tested ARM artifact 16641040857 (8,486,273
bytes, SHA256 `2384c6f972301a423a49c9b5ef1a0ae935dd0c7d0423b8182384fe2bed580643`).
The production flat module SHA256 is
`1585805d11d4b3d93a2ab3b7d8aaa2c258a7493e65db8ae81cf11990da4a1ad9`.
The 1,369 corresponding-source files and pinned vendor modes match the commit;
the signed firmware retains all twelve prior blob cores and both menu packs.
Preserve this fallback while owned-service capture is checked.

Next: inspect service capture's host/ARM QEMU and full firmware results. Audit
and include remaining renderer/framebuffer/device/timing state; then implement
identity-bound structural validation before mutation and verified import.
Only then add checked file slots; automatic suspend/resume must remain
independent of manual slots. Hardware behavior/performance remains untested.
Hardware tests, the consolidated download/recovery package and pausing follow
all agreed software integration. No device flashing is added.

Reproduce with a complete checkout/archive of the pinned upstream tree. The host
frontend scanner also needs zlib development headers/library (`zlib1g-dev`); the
ARM lifecycle uses the existing cross GCC/libubsan/libatomic and QEMU toolchain:

```sh
# Includes production/flat/FAT, mapper/boot, direct session and guarded worker:
bash cores/yabause-pico/build_native.sh /path/to/yabause /tmp/saturn-host host
bash cores/yabause-pico/build_native.sh /path/to/yabause /tmp/saturn-arm arm-linux
# Production/flat/FAT/owner/session integration alone:
bash cores/yabause-pico/build_production.sh /path/to/yabause /tmp/saturn-production arm-linux
```

To check a complete tested ARM artifact locally (QEMU is optional for packaging):

```sh
python3 cores/yabause-pico/package_test.py /path/to/arm-artifact
python3 cores/yabause-pico/package_test.py /path/to/arm-artifact --execute-arm
SATURN_BUNDLE=/path/to/arm-artifact bash tools/ayaneo/gba/make_sdcard.sh
```

The mapper/stack integration also runs independently:

```sh
bash cores/geolith-pico/test_rewind_arena.sh host
bash cores/geolith-pico/test_rewind_arena.sh arm-linux
```


## SATCAP04 build 8 / LK ABI 2 (December 31, 2026)

The production module now exposes measured capture and checked restore through
ABI v2, not arbitrary external buffer import at the menu boundary. The owner
reserves the same 256 MiB pool (16 MiB image, 20 MiB private staging, 220 MiB
machine); maximum raw capture remains 16 MiB. Current state files are not
compatible with older development builds or different production image CRCs.
SATCAP04 stores prepared Titan layers (OTIT v1), dual SH-2 watchdog/sleep
state (MSH2/SSH2 v2), CS2 transfer/route/subcode/READ FILE state (OCD2 v2),
and all previously checked machine/service/RAM/audio chunks.

A paused Saturn game can save or load slots 0 through 9. Both menu themes
enter the same guarded Saturn in-game menu. The separate suspend slot is
written on normal exit or power-off, and the Classic suspend card, Current
Resume tab, and common Resume settings can select it. Hold B on launch for
a fresh start. The Classic card intentionally has no screenshot yet. The
suspend bank includes the original BIOS selection, region, cart size and
backup-enabled choice; checked restore still binds the exact BIOS/media
contents, image build, timing and connected pads before mutation.

Files use two alternating SATSLT02 banks per slot in /states/saturn with
a case-folded full media-path hash, exact image identity, monotonic generation,
header/payload CRCs, and full readback before success. Corrupt newest banks
fall back to the last verified copy. Unsafe or cross-linked bank chains are
not replaced. CRCs detect damage, not hostile authorship; boot candidates
are only hints until the independent live core preflight succeeds. The
internal 64 KiB battery backup remains separate. Writes and close are
synchronous on the owned worker; errors retain the paused lease until retry,
resume, or explicit discard. A suspend load reuses the one private staging
span, invalidating any earlier in-memory checkpoint.

Local native and closed production fixtures verify FAT16 and FAT32,
same-session and fresh-lease replay, pending CD and video transitions,
state-bank corruption/fallback, manual slot selection, suspend retry and
cold-resume routing. Full ARM/KPA CI and physical hardware results must be
checked for the exact release commit; no physical performance claim is made.
