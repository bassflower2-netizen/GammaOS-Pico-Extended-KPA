# PCSX-ReARMed PS1 port: CPU, MMIO, timers and IRQs

The checked green fallback is `2144372d7c1cd18697a90f87650ee94c31da8d1d`.
[Extended run 46856167979](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/46856167979)
passed the PS1 host and ARM Linux soft-float runtime tests, native ARM inventory,
Geolith's actual flat-overlay/state tests, all existing core builds, the KPA
firmware and complete SD package. Preserve it until this change's complete CI
passes. No hardware testing has occurred.

## Implemented integration

The engine remains [libretro/pcsx_rearmed](https://github.com/libretro/pcsx_rearmed/tree/921faa093e588c892d702b96419af2196f3d08dc)
at `921faa093e588c892d702b96419af2196f3d08dc`, with its GPL-2.0-or-later license
and per-file notices. `upstream.json` now verifies 44 source/header/license files.
The original CPU, mapper and GTE build additionally compiles the real unmodified
`psxhw.c`, `psxcounters.c` and `psxevents.c`. MMIO reads/writes, root counters,
interrupt masking/acknowledgement and exception dispatch no longer use test
replacements. The build remains interpreter-only with no mmap or async workers.

`pcsx_pico_boot_exe` connects the existing production FAT loader to a cold CPU and
clock startup. It validates memory and PAL/NTSC/fractional arguments before card
reads, loads the full image, then resets CPU state while retaining its actual
mapper/LUT allocation. PC, GP, SP/FP, CP0 and interpreter notifications are set
only after a successful load. Invalid headers or I/O cannot publish a new CPU or
clock context. The lower-level `pcsx_pico_load_exe` remains available for loading
code into an already initialized, parked context without resetting its timers.

`pcsx_pico_timing_reset` starts the real timer/event domain for NTSC or PAL and
integer or fractional frame timing. It clears old modes, targets, one-shot IRQ
latches, pending IRQs and busy deadlines before upstream counter initialization.
The pinned upstream init alone retains mode/target/latch fields, which is not a
safe cold-session reset. `pcsx_pico_timing_restore` rebuilds deadlines from valid
restored CPU/counter state, discards invalid event bits through upstream restore,
and makes an already due event immediately runnable, including across 32-bit
clock wrap. This helper is not a state-file parser or a full machine save/load.
All entry points require the initialized interpreter to be parked and exclusively
owned by the caller; KPA worker/arena binding is still a later stage.

The native artifact contains these production adapters and actual machine
modules. Its inventory requires 20 CPU/loader/MMIO/timer/IRQ exports, rejects
OS/dynarec dependencies and any leaked `pcsx_probe_` provider, and lists every
unresolved backend/runtime import in `providers.json`. It is still a relocatable
object, not a runnable or flashable overlay. The existing firmware continues to
compile its FAT EXE loader; other core loaders, menus and ownership are retained.

## Runtime and regression evidence

The Extended build requires all three PS1 jobs before firmware packaging:

- Host execution on synthetic FAT16 and FAT32 cards.
- The same real interpreter/MMIO/timer execution on ARM Linux soft-float in QEMU.
- Freestanding ARMv7 soft-float CPU/MMIO/timer/GTE object and import inventory.

The original eleven-instruction arithmetic/load/store/branch-delay fixture still
runs from all three supported RAM segments. A second original MIPS program is
written to FAT through the real writer, cold-booted through the production EXE
entry, and programs timer 0 and I_MASK using real PS1 MMIO stores. It verifies a
timer exception, EPC/SR/Cause, an original RAM handler, IRQ acknowledgement and
RFE return. A masked pending IRQ must remain pending and enter after unmasking.
Further checks cover 16-bit MMIO, one-shot versus repeated target IRQs,
read-to-clear flags, warm-session cleanup, relative event deadline restoration,
overdue events, invalid event bits and clock wrap.

Raster tests exercise two frame intervals for PAL/NTSC with fractional timing
off/on. They verify the real counter's VBlank, frame-boundary and SPU-tick
notification schedule. Test-only GPU/SPU callback providers count these events;
they do not render pixels or produce samples. All other unsupported backend
calls abort. These providers are excluded from the native inventory/firmware.
No BIOS file is opened, and no commercial game/BIOS data is used.

The separate FAT loader regression retains malformed/truncated/oversized header,
alignment, segment/RAM/BIOS/MMIO bounds, stack overflow, short-read cleanup,
unchanged failure context and surrounding-memory checks. The production loader
also compiles against the actual LK integer header. New port/test code uses
`-Wall -Wextra -Werror`; upstream implementation files keep `-Wall` and their
unmodified headers are system headers while compiling our adapter/tests.
Linux FAT tests use the real pthread mutex via `FAT_WR_LINUX_TEST`.

Local host runtime and loader tests passed on FAT16 and FAT32, along with shell,
Python/workflow syntax, 44 source hashes and file modes. This environment has no
ARM compiler/QEMU; this change's actual ARM/native/full firmware CI is pending.
The previous complete green result above remains the fallback.

## Limits and next executable step

The EXE loader requires `file_size == 2048 + text_size`, word-aligned text and an
entry inside that text. It restricts KUSEG/KSEG0/KSEG1 to the first 2 MiB RAM
window and explicitly rejects nonzero separate data/BSS sizes. Failed body reads
clear the load range without publishing the descriptor. This is not a general
CD/CUE/BIN loader or a homebrew/game compatibility claim.

CPU/clock boot does not initialize BIOS services, GPU/SPU, CD, DMA backends,
controllers or memory cards. Video/audio callbacks are still unresolved in the
native inventory. There is no PS1 KPA worker, playable menu entry or packaged
PS1 blob yet. IRQ/timer state restoration here is an in-memory scheduling
contract, not manual/suspend state persistence.

Next: bind the actual pinned GPU/SPU, DMA and BIOS HLE providers, with bounded
allocation/file callbacks, into a native overlay ABI. Extend the original EXE
fixture to produce verified pixels/samples and a complete machine state
round-trip on ARM. Then connect KPA memory ownership and its reusable worker,
CD I/O, input, memory cards/manual/suspend states and both menu themes. Preserve
the common emulator admission and all existing systems. Saturn follows PS1;
then deliver the consolidated software candidate with download and recovery
instructions. No device has been flashed.

Historical build fixes are retained in git: `3a625bd` selects the supported
Linux FAT mutex contract; `2144372` fixes the LK integer-header limit macro and
adds that private-header regression. The complete green run above includes both.

Reproduce on Linux with the exact source revision from `upstream.json`:

```sh
bash cores/pcsx-rearmed-pico/test_loader.sh /tmp/ps1-loader
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-host host
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-arm arm-linux
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-native native
```
