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

## Checked fallback and next executable integration

The first Saturn push,
[`55bd43e`](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/55bd43e93ecf6cb918fe6b973de001f40e281f11),
passed its native host engine and all PS1/Neo jobs. Its ARM job in
[run 47496732302](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47496732302)
stopped at the allocator-test link: ARM32 `libubsan.so` requires
`__atomic_load_8`. Both ARM probe executables now link their explicit
`libatomic` provider with a scoped no-as-needed link state. UBSan, compiler
warnings and every original test remain active; the full engine has to pass
the new ARM/QEMU run before firmware can build.

The previous fully green integration is
[`d193f0287c23516f75334286e3a612fa1d41fcf8`](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/d193f0287c23516f75334286e3a612fa1d41fcf8),
with [Extended run 47481092020](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47481092020)
and [Neo run 47481092147](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/47481092147).
Its complete firmware artifact has 42,618,408 bytes and SHA-256
`391a6aeae61f48fb35a0c9e76445b21a7e019173731087aa3fb1ddb28870fa4e`.
That baseline already has PS1 manual slots and separate automatic CD suspend /
resume in both menus. Preserve it while the new Saturn gates finish fresh CI.

Next: inspect actual host/ARM/QEMU logs, fix the first concrete failure, then
replace native file/time services with bounded caller-owned FAT CD/BIOS inputs
and LK callbacks. Complete and fault-test partial-initialization cleanup before
connecting shared KPA admission and the persistent worker: a failed partial
initialization currently parks the native adapter and retains its span until
the host process restarts. It is not safe to wire that failure mode into the
handheld launcher yet. Subsequent steps are the checked executable overlay,
input/video/audio, scanner and both menu themes, reset and separate manual /
automatic persistence. Saturn is not yet a playable KPA menu system. Hardware
tests, a consolidated download/recovery package and pausing the task follow
completion of all agreed software integration. No device has been flashed.

Reproduce with a complete checkout/archive of the pinned upstream tree:

```sh
bash cores/yabause-pico/build_native.sh /path/to/yabause /tmp/saturn-host host
bash cores/yabause-pico/build_native.sh /path/to/yabause /tmp/saturn-arm arm-linux
```
