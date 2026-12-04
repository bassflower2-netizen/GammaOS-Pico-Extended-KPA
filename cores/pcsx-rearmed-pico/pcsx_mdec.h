/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PCSX_MDEC_H
#define PICO_PCSX_MDEC_H
#include <stddef.h>
#include <stdint.h>
enum { PCSX_MDEC_OK = 0, PCSX_MDEC_ARGUMENT = -1, PCSX_MDEC_BUSY = -2,
	PCSX_MDEC_ENGINE = -3, PCSX_MDEC_FORMAT = -4 };
/* Parked owned initialized interpreter, no device/runtime callback or recursive
 * HLE CPU call. Writes tagged same-build decoder/quantization/buffer/DMA metadata
 * through an active production write token; always check transaction finish. */
size_t pcsx_pico_mdec_snapshot_bytes(void);
int pcsx_pico_mdec_snapshot_capture(void *token);
/* Pure typed inspection, including unaligned input. Pointers are RAM/buffer
 * offsets; source end may legally be one past the 2 MiB RAM window. */
int pcsx_pico_mdec_snapshot_check(const void *buffer, size_t bytes);
/* Typed inspection plus the saved CPU's pending MDEC input/output DMA clocks.
 * Inactive stamps and guest-cancelled CHCR are retained; no live CPU is read. */
int pcsx_pico_mdec_snapshot_context_check(const void *buffer, size_t bytes,
	uint32_t pending, uint32_t input_cycles, uint32_t output_cycles);
/* Trusted same-build component bytes after full-container preflight and CPU/
 * RAM/HW restoration by the coordinator. Reject active transactions
 * and live-arena aliases. Copies only decoder state and rebinds its pointers:
 * no guest execution, output, RAM/HW writes, DMA completion or event rebuild.
 * This is not a full machine loader or external state-file permission. */
int pcsx_pico_mdec_snapshot_restore(const void *buffer, size_t bytes);
#endif
