/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_SNAPSHOT_H
#define PICO_PCSX_SNAPSHOT_H
#include <stddef.h>
#include <stdint.h>
#define PCSX_SNAPSHOT_MIN_BYTES (6u * 1024u * 1024u)
#define PCSX_SNAPSHOT_HEADER_BYTES 256u
#define PCSX_SNAPSHOT_SECTIONS 9u
struct pcsx_pico_snapshot_id { uint8_t build[32], media[32]; };
enum { PCSX_SNAPSHOT_OK = 0, PCSX_SNAPSHOT_ARGUMENT = -1, PCSX_SNAPSHOT_BUSY = -2,
	PCSX_SNAPSHOT_ENGINE = -3, PCSX_SNAPSHOT_FORMAT = -4, PCSX_SNAPSHOT_IDENTITY = -5,
	PCSX_SNAPSHOT_COLD = -6, PCSX_SNAPSHOT_DIRTY = -7 };
size_t pcsx_pico_snapshot_scratch_bytes(void);
/* Parked owned HLE-ready interpreter, open GPU/SPU/CD/IO. Captures nine bounded
 * sections including the real interpreter cache into a caller-owned buffer
 * with version-10 little-endian framing, build/media
 * identities and per-section/header CRCs. Scratch is 64-byte aligned and
 * disjoint from the record/core/output length. Identity must come from the
 * actual build and selected media; all-zero placeholder identities reject.
 * Capture normalizes interpreter delay loads and flushes audio to that cycle,
 * as the actual engine save path requires; it is not a read-only CPU operation.
 * No length/header is published on failure. No files or heap. */
int pcsx_pico_snapshot_capture(void *buffer, size_t capacity, void *scratch, size_t scratch_bytes,
	const struct pcsx_pico_snapshot_id *identity, size_t *used);
/* Nonmutating framing/identity/CRC and typed CPU/Config/cache, GPU, SPU, HLE,
 * MDEC, IO, CD and timer inspection. Saved CPU/Config/frame supply independent
 * clock and timer context; no native pointer or dispatch table is serialized.
 * Checks also bind cache-disabled Config to its all-ones cache, require exact
 * RAM/PIO/HW/ROM extent and bind asserted IP2 to saved HW or native HLE return.
 * Lazy device-assert/HLE-mask-clear phases remain; no irq_test/normalization runs.
 * Saved SIO registers and card bindings must match saved HW and Config.
 * Pending SIO completion uses the native fixed byte delay; consumed serial
 * events and independently acknowledged IRQ latches remain legal.
 * Saved CD command/DMA completion context must match saved CPU event clocks,
 * retaining real IRQ-blocked commands, cancelled DMA and inactive stamps.
 * Saved MDEC input/output completion delays must match native DMA bounds and
 * output needs a busy decoder; deferred output and cancelled CHCR stay legal.
 * Success is NOT permission to restore arbitrary external bytes. */
int pcsx_pico_snapshot_check(const void *buffer, size_t bytes, const struct pcsx_pico_snapshot_id *identity);
/* Trusted record produced by this backend/build, same still-open selected CD,
 * current owned parked HLE machine with quiescent GPU, the same generated ROM
 * and the same card slots. A different saved/live ROM rejects without writes.
 * All records, identities, span leases, saved context and live bindings are
 * checked before the first write. Scratch has capture's size/alignment rules.
 * No output callback, guest execution, disk access, allocation or media rebind.
 * Enabled cards become dirty with monotonic revisions. An unexpected backend
 * failure after mutation stops and cold-closes the machine (COLD); ENGINE
 * means cold cleanup failed and the caller must finish closing, never resume.
 * This is not an external-file loader or a reopened-media restore contract. */
int pcsx_pico_snapshot_restore(const void *buffer, size_t bytes, void *scratch, size_t scratch_bytes,
	const struct pcsx_pico_snapshot_id *identity);
/* Same-build external-file coordinator, after the overlay verified actual
 * complete-media identity and launch options. Validate every typed section,
 * live ROM/timing/slots, clean exact card images and nonexhausted revisions.
 * Copy into disjoint caller staging, rebind private identity/CD selection,
 * FAT geometry CRC and card counters to the current clean bindings, then
 * recheck. Never change guest/device/card state,
 * execute, allocate or access media. The input is immutable. A successful
 * candidate can be leased by the overlay and used by checked restore above. */
int pcsx_pico_snapshot_rebind(void *destination, size_t capacity,
	const void *source, size_t bytes, const struct pcsx_pico_snapshot_id *identity);
int pcsx_pico_snapshot_overlaps(const void *ptr, size_t bytes);
#endif
