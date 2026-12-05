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
symbols. Native OS/file/time services are still explicit imports; this is not
yet a freestanding LK image or final overlay ABI.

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
source with component notices. The source archive includes the original verified engine tree and complete
adapter/build scripts, not upstream `yabauseut` disc/boot binaries. Extract it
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
matrix is added. ARM/QEMU and complete firmware results follow this push.

## Checked fallback and next executable integration

The fully green fallback is
[`4b971402ec1c4ffb9d0894ecf3796164306a1a58`](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/4b971402ec1c4ffb9d0894ecf3796164306a1a58),
with [Extended run 47497203279](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47497203279)
and [Neo run 47497203276](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47497203276).
It passed Saturn host/ARM/QEMU, PS1 host/ARM/native, Neo, original cores, both
menu packs and full KPA firmware. Its complete firmware artifact has 42,618,403
bytes and SHA-256
`ea4139918af1c47f67eac0f365925f19be1318542a212987f1b29d74ca3e6435`.
Preserve it while the new failed-initialization gates finish fresh CI.

The initial Saturn ARM link failure at
[run 47496732302](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47496732302)
was repaired by explicitly retaining libatomic for ARM32 libubsan's
__atomic_load_8 dependency. All sanitizer and warning checks remain active.

Next: inspect actual host/ARM/QEMU failure-matrix and firmware logs and fix the
first concrete failure. Then replace native file/time services with bounded
caller-owned read-only FAT CD/BIOS inputs and LK callbacks; connect the checked
executable overlay, common KPA admission and guarded persistent worker once
those service/lifecycle boundaries are verified. Input/video/audio, scanner,
both menu themes, reset and separate manual/automatic persistence follow.
Saturn is not yet a playable KPA menu system. Hardware tests, the consolidated
download/recovery package and pausing the task follow all agreed software
integration. No real ROM/BIOS or device flashing is added.

Reproduce with a complete checkout/archive of the pinned upstream tree:

```sh
bash cores/yabause-pico/build_native.sh /path/to/yabause /tmp/saturn-host host
bash cores/yabause-pico/build_native.sh /path/to/yabause /tmp/saturn-arm arm-linux
```
