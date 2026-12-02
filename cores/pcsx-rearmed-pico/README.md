# PCSX-ReARMed PS1 port: CPU and SD executable stage

The starting fallback is `7c29f6c7df6465bd3b17217742327103de5514b5`.
Its [Extended firmware run](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/46845356474)
and [Geolith probes](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/46845356620)
passed, including the native ARM overlay state/index round-trip, both FAT formats,
the firmware, menu resources and SD package. Preserve it until this change's
complete CI succeeds. Hardware verification remains pending.

## Implemented integration

`emu/ps1/ps1_exe.c` loads a PS-X EXE through the existing FAT reader into a
caller-owned, aligned 2 MiB emulated RAM allocation. It decodes little-endian
fields without casting a file header to a C struct, bounds text and entry to the
first RAM window in KUSEG/KSEG0/KSEG1, validates stack addition without overflow,
and publishes the startup PC/GP/SP only after every payload read succeeds.
It streams in at most 32 KiB transfers. Failed payload reads clear the entire
load range; invalid headers leave RAM and the output descriptor untouched.
The KPA SD firmware builds this loader, with CI checking its actual object.

The engine is [libretro/pcsx_rearmed](https://github.com/libretro/pcsx_rearmed/tree/921faa093e588c892d702b96419af2196f3d08dc)
at `921faa093e588c892d702b96419af2196f3d08dc`, under its GPL-2.0-or-later license
and per-file notices. `upstream.json` records that revision and normalized hashes
of all 41 source/header/license files used by this stage. Nothing in that source
closure is patched. CI verifies the checkout and every hash before compiling.

The port builds the actual R3000A interpreter, memory mapper, C GTE and ARM GTE
assembly with `DRC_DISABLE`, no mmap and no asynchronous workers. The adapter
`pcsx_pico_load_exe` connects the production FAT loader to PCSX RAM, registers,
instruction-cache invalidation and its after-load notification. A caller must
provide an initialized, parked interpreter; the adapter does not create a worker
or allocate a fixed device address.

The Extended workflow now requires three PS1 jobs before firmware packaging:

- Host execution of the CPU and FAT executable fixture.
- ARM Linux soft-float execution of that same fixture in QEMU.
- Freestanding ARMv7 soft-float CPU/loader object and import inventory.

The fixture is an original eleven-instruction MIPS program generated in C and
written by the real FAT writer. It runs from FAT16 and FAT32 in all three RAM
segments, checking arithmetic, memory stores/loads, the load-delay sequence,
branch delay, startup registers and cached/precise interpreter modes. No BIOS
file is opened and no game data is used. Probe-only peripheral/BIOS providers
abort if called; they are excluded from the native inventory and firmware.

The separate loader regression checks invalid/truncated/oversized headers,
RAM/BIOS/MMIO/segment boundaries, alignment, stack overflow, unsupported separate
data/BSS, short SD reads, unchanged failure descriptors and surrounding memory.
New port code and the real FAT test sources use `-Wall -Wextra -Werror`;
unmodified upstream implementation files keep `-Wall` and their own headers are
system headers only while compiling our adapter/probe.

Local validation passed for the loader and real interpreter on both FAT formats,
plus shell/Python/workflow syntax, source hashes and file modes. This environment
has no ARM compiler or QEMU; the new ARM jobs and full firmware results are
pending the push. Neither the inventory nor the PS1 port is a runnable KPA core.
The existing Lynx/PCE/Neo Geo launchers, overlays and menu entries are retained.

## Current limits and next executable step

This initial loader requires `file_size == 2048 + text_size`, word-aligned text,
and an entry inside the loaded text. Nonzero separate data/BSS sizes are rejected
explicitly. It is not a CD/CUE/BIN loader or a general homebrew compatibility
claim. Its RAM mirrors are intentionally restricted to the first 2 MiB.

`providers.json` lists every unresolved import of the freestanding object,
including allocation/newlib, FAT, logging, BIOS, counters, IRQ and hardware.
It is a relocatable inventory with no device entry point, not an SD overlay;
no PS1 category or unusable game-launch action is exposed yet.

Next: link the full pinned machine (BIOS HLE, counters/IRQ/DMA, GPU and SPU)
behind a bounded native overlay ABI and allocation/file callbacks. Extend the
original executable fixture to produce verified video/audio and a state
round-trip on ARM. Then connect KPA memory ownership and a reusable worker,
CD I/O, input, memory cards/manual/suspend states and both menu themes. Keep the
common emulator admission and all existing systems. Saturn follows PS1. Deliver
the consolidated software test candidate with download/recovery instructions
only after these integrations; no device has been flashed or hardware-tested.

## First ARM CI result and Linux FAT synchronization

At `5a8909ab9204eda5b6e8cd29ec02d852560da368`, the actual native ARM
CPU/memory/GTE inventory passed (nine required exports, 41 pending imports),
and the host loader and real-interpreter tests passed on FAT16 and FAT32.
[Extended run 46855138025](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/46855138025)
stopped in the ARM Linux job at `emu/gba/fat_wr.c:324`:
`fatal error: kernel/mutex.h: No such file or directory`.

The probe scripts used an unrecognized `FAT_WR_HOST_TEST` define. On ARM this
selected the production LK mutex branch; on the host it did not activate a
test mutex. Both scripts now use the existing `FAT_WR_LINUX_TEST` contract,
which requires Linux and provides a real pthread mutex. The firmware's LK
synchronization is untouched. The corrected host tests and a strict compile
of the ARM preprocessor path pass locally; ARM execution and full firmware
are pending the follow-up CI. `7c29f6c` remains the fully green fallback.

## Production LK integer header

After the native and host jobs passed, a direct compile using the actual
`include/stdint.h` exposed another firmware boundary: LK defines `uint32_t`
but no `UINT32_MAX`. The EXE stack-overflow check now uses the explicit 32-bit
file-format bound `0xffffffffu`. The loader script additionally compiles the
production source against that exact LK integer header, isolated from other
LK headers, before running the host regression. This reproduced the old
undeclared-macro failure and passes after the change; the overflow rejection
cases still pass on FAT16 and FAT32. It does not change the ABI or disable a
compiler check.

At `3a625bd82f2679c93ea3329c7c850d03ad17563c`, all three PS1 jobs
(host, ARM Linux soft-float runtime and freestanding native ARM inventory)
and the complete Geolith native-overlay job passed in
[run 46855649925](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/46855649925).
The firmware job then started. The integer-header follow-up still needs its
own complete firmware/ARM CI; `7c29f6c` remains the fully green fallback.

Reproduce on Linux (source checkout must match `upstream.json`):

```sh
bash cores/pcsx-rearmed-pico/test_loader.sh /tmp/ps1-loader
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-host host
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-arm arm-linux
bash cores/pcsx-rearmed-pico/build_probe.sh /path/to/pcsx_rearmed /tmp/ps1-native native
```
