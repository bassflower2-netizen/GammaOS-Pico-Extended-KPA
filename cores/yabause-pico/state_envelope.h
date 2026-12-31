/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SATURN_STATE_ENVELOPE_H
#define SATURN_STATE_ENVELOPE_H
#include <stddef.h>
#include <stdint.h>

/* Pure pre-validation of the SATCAP04 capture envelope written by
 * saturn_engine_capture (engine.c). This module never touches guest,
 * worker or service state; a later import phase uses the reported offsets
 * to stage data and only then calls the owning restore entry points.
 *
 * Upstream component payloads are opaque here: their header versions are
 * checked, but payload contents stay with the pinned core's LoadState.
 * Owned chunks (IDNT/CRAM/ORTC/OTIM/ONOI/OPAD/OSYS/OVID/OTIT/OAUD/OM68/OCD2/ODSP/WRAM/ICRC) are checked here,
 * with exact video layout and live bindings checked in the engine. SATCAP03
 * captures are rejected: they predate the identity binding.
 *
 * Build-identity constant written by the capture's IDNT chunk. The
 * validator only requires it to be nonzero; import-time comparison against
 * the running build is a later restore phase. */
#define SATURN_STATE_BUILD_ID 8u
/* OVID v2 carries the retained RGB565 field as well as both VDP1 banks.
 * The pinned display allocation is 704 x 512 regardless of current mode. */
#define SATURN_DISPLAY_BYTES (704u*512u*2u)
#define SATURN_VIDEO_MIN_BYTES (20u+0x80000u+SATURN_DISPLAY_BYTES)
/* OTIT v1: mode, blend and six-bit layer mask; fixed backdrop, line
 * screens and sprite window; one five-byte pixel array per marked layer. */
#define SATURN_TITAN_FIXED_BYTES (12u+704u*512u/32u*4u+3u*512u*4u+704u*512u/8u)
#define SATURN_TITAN_LAYER_MAX_BYTES (704u*256u*5u)
#define SATURN_TITAN_MAX_BYTES (SATURN_TITAN_FIXED_BYTES+6u*SATURN_TITAN_LAYER_MAX_BYTES)
/* ODSP v1: SCSP DSP coefficient, address and microprogram banks.
 * These are independent of SCU's DSP and of the SCSP register shadow. */
#define SATURN_DSP_BANK_BYTES (64u*2u+32u*2u+128u*8u)
/* OCD2 v2: seven words, five routes, eight metadata bytes, Q/RW subcodes,
 * a full working sector, then the R-W subcode's last FAD, group index and play type. */
#define SATURN_CD_AUX_BYTES (28u+5u+8u+10u+24u+2448u+12u)
#define SATURN_MUSASHI_WORDS 12u
#define SATURN_STATE_CORE_CHUNKS 9u
/* OSYS v2 contains only 32-bit words. Store the transfer partition
 * by index, never by its address in the old arena. */
enum saturn_system_word {
    SYS_FRAMES, SYS_BOOTSTRAP, SYS_CLOCK, SYS_SH2_FRAC, SYS_USEC_FRAC,
    SYS_VBLANK, SYS_CENTICYCLES, SYS_SCSP_LINE, SYS_SCSP_FRAC,
    SYS_CD_CYCLES, SYS_CD_PARTITION, SYS_DRIVE, SYS_BIOS_LO, SYS_BIOS_HI,
    SYS_MEDIA_MEASURED, SATURN_SYSTEM_WORDS
};
struct saturn_core_chunk { size_t offset; uint32_t version, bytes; };
/* Payload sizes of the owned RAM chunks, exactly as saturn_engine_capture
 * writes them: CRAM holds cram_mib MiB of cartridge DRAM after an 8-byte
 * {mib, ram_bytes} header; WRAM is BupRam + HighWram + LowWram. */
#define SATURN_STATE_MIB (UINT64_C(1) << 20)
#define SATURN_STATE_WRAM_BYTES (0x10000u + 0x100000u * 2u)
struct saturn_state_envelope {
    uint32_t version;
    uint32_t pointer_bits;
    uint32_t build_id;
    uint32_t pal;
    uint32_t idnt_cart_mib;
    uint32_t cram_mib;
    unsigned media_present, bios_present;
    uint64_t noise_seed, media_fingerprint;
    struct saturn_core_chunk core[SATURN_STATE_CORE_CHUNKS];
    struct saturn_core_chunk video,titan,audio;
    uint32_t musashi[SATURN_MUSASHI_WORDS];
    uint32_t system[SATURN_SYSTEM_WORDS];
    size_t cd_offset,dsp_offset;
    size_t idnt_offset, cram_offset, ortc_offset, otim_offset, onoi_offset, opad_offset, wram_offset;
};

enum saturn_state_envelope_result {
    SATURN_ENVELOPE_OK = 0,
    SATURN_ENVELOPE_ARGUMENT = -1,
    SATURN_ENVELOPE_TRUNCATED = -2,
    SATURN_ENVELOPE_HEADER = -3,
    SATURN_ENVELOPE_CHUNK = -4,
    SATURN_ENVELOPE_OWNED = -5,
    SATURN_ENVELOPE_INTEGRITY = -6
};

/* Validate `size` bytes at `data`. On success fills `out` (when non-NULL)
 * with the envelope facts; on failure leaves the caller's guest untouched
 * and does not rely on partially parsed data. */
int saturn_state_envelope_validate(const uint8_t *data, size_t size,
                                   struct saturn_state_envelope *out);
#endif
