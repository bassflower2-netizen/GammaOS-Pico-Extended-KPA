# PCSX-ReARMed PS1 port: CPU, DMA, GPU and SPU

The checked green fallback is `dfa5545b45df4fbc8c5224f1555a3d20626b1b46`.
[Extended run 46877003211](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/46877003211)
passed host/ARM Linux runtime, native ARM inventory, Geolith's actual overlay and
state tests, every existing core build, KPA firmware and SD packaging. Preserve
it until this change's complete CI passes. Hardware tests remain pending.

## Production integration

The engine remains [libretro/pcsx_rearmed](https://github.com/libretro/pcsx_rearmed/tree/921faa093e588c892d702b96419af2196f3d08dc)
revision `921faa093e588c892d702b96419af2196f3d08dc`, with its GPL-2.0-or-later
license and per-file notices. `upstream.json` now verifies 73 source/header/license
files, preserving the previous 62 hashes. The actual gpulib command/VRAM/output
implementation, P.E.Op.S. software rasterizer and core GPU timing glue join the
existing real CPU/GTE/MMIO/timer/IRQ/DMA/SPU. There are no GPU or SPU test backend
replacements. The frontend frame notice and unbound CD/controller/MDEC/BIOS
providers remain test-only services.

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
packaging. The inventory now requires 48 actual CPU/GPU/SPU/DMA/timer exports,
rejects unresolved graphics/sound callbacks and leaked test providers, and lists
all remaining imports. Separate `gpu-imports.txt` and `spu-imports.txt` checks
reject device heap/OS-map bypasses and require the SPU arena allocator hooks.
The artifact is still a relocatable inventory, not a runnable/flashable overlay.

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

## Remaining integration and next executable step

The EXE loader still requires `file_size == 2048 + text_size`, word-aligned text,
an entry inside that text and first-window 2 MiB KUSEG/KSEG0/KSEG1 RAM. Nonzero
separate data/BSS sizes are rejected. There is no CD/CUE/BIN loader or general
game/homebrew compatibility claim. State replay here uses only state just
produced by the same backend; it is not external save-file validation, complete
machine persistence or a cross-build state format. Native callbacks are not
connected to the KPA hardware video/audio devices yet.

Next: bind the pinned BIOS HLE and real CD/controller/MDEC providers, supply
bounded allocation/file callbacks and link a complete machine behind a native
overlay ABI. Extend the original EXE probe to exercise BIOS services and a full
machine state round-trip with the actual pixels/samples on ARM. Then connect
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
