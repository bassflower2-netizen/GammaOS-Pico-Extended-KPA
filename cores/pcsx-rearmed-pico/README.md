# PCSX-ReARMed PS1 port: CPU, DMA, GPU, SPU and BIOS HLE

The checked green fallback is `9aa10b3e022900f86fdec87bb72c1f2b84a4d3c8`.
[Extended run 46887230238](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/46887230238)
passed host/ARM Linux runtime, native ARM inventory, Geolith's actual overlay and
state tests, every existing core build, KPA firmware and SD packaging. Preserve
it until this change's complete CI passes. Hardware tests remain pending.

## Production integration

The engine remains [libretro/pcsx_rearmed](https://github.com/libretro/pcsx_rearmed/tree/921faa093e588c892d702b96419af2196f3d08dc)
revision `921faa093e588c892d702b96419af2196f3d08dc`, with its GPL-2.0-or-later
license and per-file notices. `upstream.json` now verifies 75 source/header/license
files, preserving all previous 73 hashes. The actual gpulib command/VRAM/output
implementation, P.E.Op.S. software rasterizer and core GPU timing glue join the
existing real CPU/GTE/MMIO/timer/IRQ/DMA/SPU. The actual pinned `psxbios.c` and its
Shinonome font now supply BIOS HLE services, generated kernel trampolines and
boot defaults. GPU, SPU and BIOS services have no test backend replacements.
The frontend frame notice and unbound CD/controller/MDEC/card providers remain
test-only services; reaching an unbound device aborts the runtime probe.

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
KPA worker/common overlay admission is still a later integration stage.

The existing SPU binding uses a caller-owned 16-byte aligned workspace and a
synchronous signed 16-bit stereo sink at 44100 Hz. All seven allocations in the
pinned non-threaded init are preflighted and redirected to fixed arena slots.
Call `pcsx_pico_spu_bytes` for the actual build's requirement. Closing clears
pending sound/DMA4 work and preserves unrelated DMA state. No OS audio driver,
sound/render worker, semaphore or dynarec is enabled. CPU mapper/newlib
allocation is not yet part of these GPU/SPU-only workspace contracts.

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
packaging. The inventory now requires 68 actual CPU/GPU/SPU/DMA/timer/HLE/inflater/CRC exports,
rejects unresolved graphics/sound callbacks and leaked test providers, and lists
all remaining imports. Separate `gpu-imports.txt` and `spu-imports.txt` checks
reject device heap/OS-map bypasses and require the SPU arena allocator hooks.
Separate `bios-imports.txt` and `font-imports.txt` also require the real HLE
font bridge and reject font heap/OS/file bypasses. The artifact is still a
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
requires closed GPU/SPU and a disjoint, 16-byte aligned 64 KiB scratch arena.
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

Startup order is now: allocate CPU memory; prepare HLE; open actual SPU and
GPU; call `pcsx_pico_bios_boot_state`; load the selected EXE with
`pcsx_pico_load_exe`; then run the interpreter. Boot-state setup uses the
actual GPU/SPU callbacks. Loading the EXE afterward preserves HLE RAM tables
and gives the EXE its own PC/GP/SP. Cold `pcsx_pico_boot_exe` remains available
for BIOS-free programs when the HLE lifecycle is closed. To close HLE, park
the CPU and close GPU/SPU first; repeated startup and output reentry reject.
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
regression. A new push must pass the native inventory before firmware packaging.

## Remaining integration and next executable step

The EXE loader still requires `file_size == 2048 + text_size`, word-aligned text,
an entry inside that text and first-window 2 MiB KUSEG/KSEG0/KSEG1 RAM. Nonzero
separate data/BSS sizes are rejected. There is no CD/CUE/BIN loader or general
game/homebrew compatibility claim. State replay here uses only state just
produced by the same backend; it is not external save-file validation, complete
machine persistence or a cross-build state format. Native callbacks are not
connected to the KPA hardware video/audio devices yet.

Next: bind the pinned real SIO/controller and memory-card providers to bounded
input/card callbacks; extend the MIPS fixture to poll a controller and persist
original card data through FAT16/32. Then bind CD/MDEC, replace the remaining
CPU mapper/stdio allocation/file imports and link a complete machine behind a
native overlay ABI. Add full-machine state round-trips with actual pixels and
samples on ARM. Then connect
KPA memory ownership and its reusable worker, CD I/O, input, memory cards,
manual/suspend states and both menu themes. Preserve common emulator admission
and all existing cores. Saturn follows PS1; then deliver the consolidated
software test candidate with download/recovery notes. No device was flashed.

Reproduce on Linux with the exact source revision from `upstream.json`:

```sh
bash cores/pcsx-rearmed-pico/test_loader.sh /tmp/ps1-loader
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-host host
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-arm arm-linux
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-native native
```
