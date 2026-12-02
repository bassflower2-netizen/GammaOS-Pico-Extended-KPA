# PCSX-ReARMed PS1 port: CPU, timers, DMA and SPU

The checked green fallback is `fbe3b1a322452237aefc201eb66caa1aa732e6a0`.
[Extended run 46865979902](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/46865979902)
passed host/ARM Linux runtime tests, native ARM inventory, Geolith's actual flat
overlay and state tests, every existing core build, KPA firmware and SD packaging.
Keep that commit until this change's complete CI passes. Hardware tests remain
pending; no device has been flashed.

## Production integration

The source stays pinned to [libretro/pcsx_rearmed](https://github.com/libretro/pcsx_rearmed/tree/921faa093e588c892d702b96419af2196f3d08dc)
revision `921faa093e588c892d702b96419af2196f3d08dc`, with its GPL-2.0-or-later
license and per-file notices. `upstream.json` now verifies 62 source/header/license
files, retaining the previous 44 hashes. The actual dfSound SPU, register, DMA
and freeze implementations are compiled alongside the real CPU/GTE/MMIO/timers,
core DMA engine and SPU IRQ/scheduling glue. The implementation is synchronous:
no SPU worker, semaphore, OS audio driver or dynarec is enabled.

`pcsx_pico_spu_open` binds the real register, DMA, asynchronous-clock and freeze
callbacks used by PCSX hardware and events. It opens the backend against a
caller-owned, 16-byte aligned workspace and a synchronous PCM sink. Output is
signed 16-bit stereo at 44100 Hz; the sink must consume/copy it before returning.
The output driver is a production callback adapter, not the probe sound stub.
GPU/CD/BIOS callbacks remain separate unfinished providers.

The pinned SPU init has seven unchecked allocation sites. The adapter computes
and validates their complete layout before entering init, using the actual
channel/reverb types and buffer constants. All SPU malloc/calloc/free calls are
redirected at compile time to these seven preallocated slots. Small/misaligned,
wrapping or CPU-map/LUT-overlapping workspaces are rejected before writes.
The source pin and allocation-sequence assertions enforce the fixed plan; the
native inventory additionally rejects any dfSound libc heap imports. On the
local 64-bit host the workspace is 808080 bytes; callers must request their
build's actual size with `pcsx_pico_spu_bytes`, not hardcode the host value.
CPU mapper/newlib allocation is not yet part of this SPU-only arena contract.

Open/close/output transitions reject reentry. Closing removes pending SPU/DMA4
callbacks, cancels DMA4 busy/completion state while preserving other DMA flags,
shuts down the real backend and detaches its function pointers. The workspace
can then be reused. Cold EXE boot and timer reset reject an attached SPU; close
it before resetting the CPU clock, then reopen it at that clock. Timer deadline
restoration permits an already restored open SPU but rejects output/transition
reentry. All calls still require a parked, exclusively owned CPU; KPA worker
and common overlay-lease binding remain future work.

## Existing startup and timing

The production FAT PS-X EXE loader streams a validated image into caller-owned
2 MiB emulated RAM. PC/GP/SP and CPU/clock startup are published only after the
payload is read. Invalid headers or I/O cannot publish a new CPU/clock context;
a failed body read clears its load range. The lower-level EXE loader remains
available without a cold timer reset. Image loading is not transactional for an
old RAM image: discard an incomplete load rather than resume that old image.

The actual hardware dispatcher, counters and IRQ scheduler handle MMIO,
masking/acknowledgement, EPC/SR/Cause and exception return. Cold timer startup
clears old modes, targets and one-shot latches. Relative event restoration keeps
due work immediately runnable, including across 32-bit clock wrap. It is not a
state-file parser. Integer and fractional NTSC/PAL timing remain covered.

## Regression and CI evidence

The Extended workflow requires host execution, ARM Linux soft-float execution
in QEMU and a freestanding ARMv7 soft-float production inventory before firmware
packaging. Existing compiler flags/checks and all other core paths are retained.
The native inventory now requires 34 actual CPU/MMIO/timer/DMA/SPU exports,
rejects unresolved SPU/DMA bindings, leaked test providers and OS/dynarec imports,
and records the remaining providers. `spu-imports.txt` proves the backend uses
the arena hooks rather than libc allocation. This is a relocatable inventory,
not a runnable overlay or PS1 SD blob.

The original MIPS arithmetic/load/store/branch-delay fixture and timer exception,
masked IRQ, acknowledge/RFE, one-shot/repeat and event-restore regressions still
run on synthetic FAT16 and FAT32 cards. Loader bounds, short reads, unchanged
failure context and the real LK integer-header compile are retained.

A new original 16-byte looping ADPCM block is transferred through actual DMA4
in both directions, with DMA completion and a real SPU RAM IRQ. Actual ordering-
table DMA6 is also checked. MMIO configures a voice with different left/right
volumes; the real decoder/mixer must emit nonzero stereo samples. A trusted
in-memory backend freeze plus SPU RAM copy must replay the next samples exactly
after mutation/restoration. This does not expose an untrusted save-file loader
or implement full-machine manual/suspend states.

The same regression checks undersized/misaligned/overlapping/wrapping workspace
rejection, callback reentry, cold-reset rejection while sound is open, close
with pending DMA, detached callbacks, clean reuse, clock wrap and surrounding
memory guards. Raster tests now consume real SPU silence at the expected sample
rate for PAL/NTSC and fractional modes; only GPU VBlank/status callbacks remain
test providers. No pixels are rendered yet. No ROM/BIOS/recorded audio is used.

Local strict host runtime and loader tests passed on FAT16 and FAT32. Production
sources were linked separately to verify required exports, resolved SPU/DMA and
arena hooks, with no probe providers. Shell/Python/workflow syntax, 62 source
hashes and modes are checked. Actual ARM/native/full firmware results for this
change are pending its push; the full green fallback is linked above.

## Remaining integration and next executable step

The EXE loader still requires `file_size == 2048 + text_size`, word-aligned text,
an entry inside that text and the first 2 MiB KUSEG/KSEG0/KSEG1 RAM windows. It
rejects separate nonzero data/BSS sizes. It is not a CD/CUE/BIN loader or a game
compatibility claim. SPU state replay here uses only state just produced by the
same backend; no external state validation, persistence or cross-build format is
claimed. The callback driver is not connected to the KPA hardware audio device.

Next: bind the actual pinned software GPU and BIOS HLE, then CD/controller/MDEC
providers, into a bounded native overlay ABI. Extend the original EXE fixture
to render verified pixels alongside the real samples and to round-trip complete
machine state on ARM. Then connect KPA memory ownership and its reusable worker,
CD I/O, input, memory cards/manual/suspend states and both menu themes. Preserve
the common emulator admission and all existing systems. Saturn follows PS1;
then deliver the consolidated software candidate with download/recovery notes.

Reproduce on Linux with the exact source revision from `upstream.json`:

```sh
bash cores/pcsx-rearmed-pico/test_loader.sh /tmp/ps1-loader
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-host host
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-arm arm-linux
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-native native
```
