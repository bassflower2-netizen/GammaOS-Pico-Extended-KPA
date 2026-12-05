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
frontend and the current BIOS/time implementation. Selected cooked-CD data now
uses the read-only FAT callback below. This is not yet a freestanding LK image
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

The host baseline executes both CPUs, three video frames and 2,205 NTSC / 2,646
PAL stereo frames per open. The actual engine's lifetime allocation is about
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
d29fc33 fallback below; they remain required alongside the new media tests.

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

This stage still requires `bootstrap=1` and NULL `disc`/`bios` filenames. The
fixtures prove physical media/SCSP integration, not general game boot, game
compatibility or hardware performance. External BIOS, LK services, the executable
overlay and a Saturn launcher entry are the next stages.

## Checked fallback and next executable integration

The fully green fallback is
[`d29fc336f972db7f771e697659e655b16f0ce855`](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/d29fc336f972db7f771e697659e655b16f0ce855),
with [Extended run 47532993154](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47532993154)
and [Neo run 47532993140](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47532993140).
The fresh logs passed Saturn host/ARM/QEMU FAT CD and 324 allocation failures,
PS1 host/ARM/native, Neo,
original cores, both menu packs and full KPA firmware. Its complete firmware
artifact has 42,618,404 bytes and SHA-256
`d54dea96d9215cf7e9a152606c74e641426fede757fae7ac46cbcce6284d22f8`.
Preserve it while the new CUE/CDDA gates finish fresh CI. The earlier 4b971402
ARM32 libubsan/libatomic repair and every original firmware gate are preserved.

Next: inspect actual host/ARM/QEMU CUE/PCM and firmware logs and fix the first
concrete failure. Supply an exact-size, bounded caller-owned BIOS reader with
original reset-vector/SH-2 fixtures and failure preservation. Replace native
file/time services with LK callbacks and verify a freestanding import allowlist. Only then connect the
executable overlay, common KPA admission and guarded persistent worker, hardware
input/AV, scanner, both menus, reset and separate manual/automatic persistence.
Saturn is not yet a playable KPA menu system. Hardware tests, the consolidated
download/recovery package and pausing the task follow all agreed software
integration. No real ROM/BIOS or device flashing is added.

Reproduce with a complete checkout/archive of the pinned upstream tree:

```sh
bash cores/yabause-pico/build_native.sh /path/to/yabause /tmp/saturn-host host
bash cores/yabause-pico/build_native.sh /path/to/yabause /tmp/saturn-arm arm-linux
```
