/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>

#include "state_restore.h"
#include "rtc.h"
#include "ticks.h"
#include "noise.h"
#include "pad.h"
#include "state_envelope.h"

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd64(const uint8_t *p)
{
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

/* Identity binding shared by every restore entry point: the capture's
 * IDNT fields must match the running build/media exactly. */
static int identity_matches(const struct saturn_state_envelope *env,
                            const struct saturn_state_restore_identity *expected)
{
    return env->build_id==expected->build_id && env->pal==expected->pal &&
           env->idnt_cart_mib==expected->cart_ram_mib &&
           env->media_present==(uint32_t)expected->media_present &&
           env->bios_present==(uint32_t)expected->bios_present &&
           env->media_fingerprint==expected->media_fingerprint;
}

int saturn_state_restore(const uint8_t *data, size_t size,
                         const struct saturn_state_restore_identity *expected)
{
    struct saturn_state_envelope env;
    uint64_t rtc_value, tick_value;
    uint32_t rtc_fraction, tick_fields[3], noise_seed, opad_ports;
    uint16_t pad_pressed[2]={0,0};

    if(!data || !expected)return SATURN_RESTORE_ARGUMENT;
    /* Phase 1: full structural + owned-chunk validation. Envelope offsets
     * are trusted only after this passes; no guest state has been touched. */
    if(saturn_state_envelope_validate(data, size, &env)!=SATURN_ENVELOPE_OK)
        return SATURN_RESTORE_ENVELOPE;
    /* Phase 2: identity binding against the running build/media. The
     * envelope already guarantees media_present==0 implies fingerprint==0,
     * so an exact comparison also covers the absent-media case. */
    if(!identity_matches(&env, expected))return SATURN_RESTORE_IDENTITY;
    /* Phase 3: stage and preflight every component before applying any.
     * Payload sizes were validated by the envelope; decode into locals
     * only, so a bad later component cannot leave earlier ones applied. */
    rtc_value=rd64(data + env.ortc_offset);
    rtc_fraction=rd32(data + env.ortc_offset + 8u);
    if(saturn_rtc_restore_check(rtc_value, rtc_fraction)!=0)
        return SATURN_RESTORE_ENVELOPE;
    tick_value=rd64(data + env.otim_offset);
    for(unsigned i=0;i<3u;i++)tick_fields[i]=rd32(data + env.otim_offset + 8u + 4u*i);
    if(saturn_ticks_restore_check(tick_fields)!=0)
        return SATURN_RESTORE_ENVELOPE;
    noise_seed=rd32(data + env.onoi_offset);
    if(noise_seed==0)return SATURN_RESTORE_ENVELOPE;
    /* OPAD preflight: captured plug mask must equal the live one (a pad
     * plugged at capture but unplugged now has nowhere to go), and every
     * record must carry the wire invariants publish() guarantees. Decode
     * pressed masks into locals; only connected ports get a value. */
    opad_ports=rd32(data + env.opad_offset);
    /* A faulted live pad is a service-state rejection, knowable before any
     * setter runs; catch it here so earlier components stay untouched. */
    if(saturn_pad_fault())return SATURN_RESTORE_ENVELOPE;
    {
        int c0=saturn_pad_connected(0), c1=saturn_pad_connected(1);
        unsigned live_mask;
        if(c0<0||c1<0)return SATURN_RESTORE_ENVELOPE;
        live_mask=(unsigned)(c0|(c1<<1));
        if(opad_ports!=live_mask)return SATURN_RESTORE_ENVELOPE;
        for(unsigned i=0;i<2u;i++) {
            const uint8_t *rec=data + env.opad_offset + 4u + i*264u;
            uint32_t off=rd32(rec), span=rd32(rec+4u);
            const uint8_t *d=rec+8u;
            if(off!=0u)return SATURN_RESTORE_ENVELOPE;
            /* publish() memsets the whole PortData_struct before filling
             * the live bytes, so the data tail past span is always zero
             * in a genuine capture (saturn_pad_capture enforces the same
             * invariant). Validate the full 256-byte tail, not just
             * [0,span): a span-relative loop never runs when span==1. */
            if(live_mask&(1u<<i)) {
                uint16_t wire;
                unsigned j;
                if(span!=4u||d[0]!=0xf1u||d[1]!=0x02u)return SATURN_RESTORE_ENVELOPE;
                wire=(uint16_t)(d[2]|((unsigned)d[3]<<8));
                if((wire&0x0700u)!=0x0700u)return SATURN_RESTORE_ENVELOPE;
                for(j=4u;j<256u;j++)if(d[j]!=0)return SATURN_RESTORE_ENVELOPE;
                pad_pressed[i]=saturn_pad_wire_decode(wire);
            } else {
                unsigned j;
                if(span!=1u||d[0]!=0xf0u)return SATURN_RESTORE_ENVELOPE;
                for(j=1u;j<256u;j++)if(d[j]!=0)return SATURN_RESTORE_ENVELOPE;
            }
        }
    }
    /* Phase 4: apply. Preflight used the same checks as these setters and
     * no binding can change between phases on the paused worker, so a
     * rejection here indicates a contract break; report it distinctly
     * instead of claiming success. */
    if(saturn_rtc_restore(rtc_value, rtc_fraction)!=0 ||
       saturn_ticks_restore(tick_value, tick_fields)!=0 ||
       saturn_noise_restore(noise_seed)!=0)
        return SATURN_RESTORE_SERVICE;
    for(unsigned i=0;i<2u;i++) {
        if((opad_ports&(1u<<i)) && saturn_pad_restore_pressed(i, pad_pressed[i])!=0)
            return SATURN_RESTORE_SERVICE;
    }
    return SATURN_RESTORE_OK;
}

int saturn_state_restore_ram(const uint8_t *data, size_t size,
                             const struct saturn_state_restore_identity *expected,
                             void *cram_out, size_t cram_cap,
                             void *wram_out, size_t wram_cap)
{
    struct saturn_state_envelope env;
    size_t cram_bytes, wram_bytes = SATURN_STATE_WRAM_BYTES;

    if(!data || !expected)return SATURN_RESTORE_ARGUMENT;
    /* Same validation gates as saturn_state_restore: structure first,
     * identity second. Offsets are trusted only after both pass. */
    if(saturn_state_envelope_validate(data, size, &env)!=SATURN_ENVELOPE_OK)
        return SATURN_RESTORE_ENVELOPE;
    if(!identity_matches(&env, expected))return SATURN_RESTORE_IDENTITY;
    /* Capacity preflight for both destinations before any byte is copied,
     * so a rejection leaves the staging buffers untouched. Envelope
     * validation already proved CRAM size == 8 + cram_mib MiB and WRAM
     * size == SATURN_STATE_WRAM_BYTES, hence the copies stay in bounds. */
    cram_bytes=(size_t)env.cram_mib * (size_t)SATURN_STATE_MIB;
    if(cram_bytes>0 && (!cram_out || cram_cap<cram_bytes))
        return SATURN_RESTORE_ARGUMENT;
    if(!wram_out || wram_cap<wram_bytes)return SATURN_RESTORE_ARGUMENT;
    /* CRAM payload starts after its 8-byte {mib, ram_bytes} header. */
    if(cram_bytes>0)memcpy(cram_out, data + env.cram_offset + 8u, cram_bytes);
    memcpy(wram_out, data + env.wram_offset, wram_bytes);
    return SATURN_RESTORE_OK;
}

/* Canonical chunk sequence for the second-pass walk below: mirrors the
 * expected table in state_envelope.c and the capture order in
 * saturn_engine_capture (engine.c). The first nine entries are the
 * upstream component chunks; owned chunks follow. */
struct stage_chunk_spec { const char name[4]; uint32_t version; };
static const struct stage_chunk_spec STAGE_SEQUENCE[] = {
    {{"IDNT"}, 1u}, {{"CART"}, 1u}, {{"CS2 "}, 2u},
    {{"MSH2"}, 1u}, {{"SSH2"}, 1u}, {{"SCSP"}, 2u},
    {{"SCU "}, 1u}, {{"SMPC"}, 3u}, {{"VDP1"}, 1u},
    {{"VDP2"}, 1u}, {{"CRAM"}, 1u}, {{"ORTC"}, 1u},
    {{"OTIM"}, 1u}, {{"ONOI"}, 1u}, {{"OPAD"}, 1u},
    {{"WRAM"}, 1u}
};
#define STAGE_UPSTREAM_COUNT 9u

int saturn_state_stage_upstream(const uint8_t *data, size_t size,
                                const struct saturn_state_restore_identity *expected,
                                void *staging_out, size_t staging_cap,
                                size_t *staged_len)
{
    struct saturn_state_envelope env;
    size_t upstream_off[STAGE_UPSTREAM_COUNT];
    uint32_t upstream_plen[STAGE_UPSTREAM_COUNT];
    size_t total = 0, pos, at;
    unsigned i;

    if(!data || !expected || !staged_len)return SATURN_RESTORE_ARGUMENT;
    /* Same validation gates as the other entry points: structure first,
     * identity second. Offsets are trusted only after both pass. */
    if(saturn_state_envelope_validate(data, size, &env)!=SATURN_ENVELOPE_OK)
        return SATURN_RESTORE_ENVELOPE;
    if(!identity_matches(&env, expected))return SATURN_RESTORE_IDENTITY;
    /* Second pass over the chunk sequence. The envelope has already
     * validated names, versions and bounds; re-checking here keeps this
     * function safe even if its callers ever skip a future envelope
     * change, and yields the upstream chunk offsets for staging. */
    pos = 16u;
    for(i=0;i<sizeof(STAGE_SEQUENCE)/sizeof(STAGE_SEQUENCE[0]);i++) {
        uint32_t plen;
        if(pos + 12u > size)return SATURN_RESTORE_ENVELOPE;
        if(memcmp(data + pos, STAGE_SEQUENCE[i].name, 4)!=0 ||
           rd32(data + pos + 4u) != STAGE_SEQUENCE[i].version)
            return SATURN_RESTORE_ENVELOPE;
        plen = rd32(data + pos + 8u);
        if(pos + 12u + (size_t)plen > size)return SATURN_RESTORE_ENVELOPE;
        if(i >= 1u && i <= STAGE_UPSTREAM_COUNT) {
            /* Payload preflight: CartSaveState writes exactly one u32
             * (carttype), so CART must be exactly 4 bytes; every other
             * upstream writer unconditionally writes at least a scalar
             * block, so a header-only payload is never genuine. */
            if(i == 1u ? plen != 4u : plen < 4u)
                return SATURN_RESTORE_ENVELOPE;
            upstream_off[i - 1u] = pos;
            upstream_plen[i - 1u] = plen;
            total += 12u + (size_t)plen;
        }
        pos += 12u + (size_t)plen;
    }
    if(pos != size)return SATURN_RESTORE_ENVELOPE;
    /* Capacity preflight for the whole staging copy before any byte is
     * written, so a rejection leaves the buffer untouched. A NULL buffer
     * with capacity 0 is a pure size query. */
    if(!staging_out) {
        if(staging_cap != 0u)return SATURN_RESTORE_ARGUMENT;
        *staged_len = total;
        return SATURN_RESTORE_OK;
    }
    if(staging_cap < total)return SATURN_RESTORE_ARGUMENT;
    at = 0;
    for(i=0;i<STAGE_UPSTREAM_COUNT;i++) {
        memcpy((uint8_t *)staging_out + at, data + upstream_off[i],
               12u + (size_t)upstream_plen[i]);
        at += 12u + (size_t)upstream_plen[i];
    }
    *staged_len = total;
    return SATURN_RESTORE_OK;
}
