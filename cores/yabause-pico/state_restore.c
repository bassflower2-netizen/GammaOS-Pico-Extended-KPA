/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "state_restore.h"
#include "rtc.h"
#include "ticks.h"
#include "noise.h"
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

int saturn_state_restore(const uint8_t *data, size_t size,
                         const struct saturn_state_restore_identity *expected)
{
    struct saturn_state_envelope env;
    uint64_t rtc_value, tick_value;
    uint32_t rtc_fraction, tick_fields[3], noise_seed;

    if(!data || !expected)return SATURN_RESTORE_ARGUMENT;
    /* Phase 1: full structural + owned-chunk validation. Envelope offsets
     * are trusted only after this passes; no guest state has been touched. */
    if(saturn_state_envelope_validate(data, size, &env)!=SATURN_ENVELOPE_OK)
        return SATURN_RESTORE_ENVELOPE;
    /* Phase 2: identity binding against the running build/media. The
     * envelope already guarantees media_present==0 implies fingerprint==0,
     * so an exact comparison also covers the absent-media case. */
    if(env.build_id!=expected->build_id || env.pal!=expected->pal ||
       env.idnt_cart_mib!=expected->cart_ram_mib ||
       env.media_present!=(uint32_t)expected->media_present ||
       env.bios_present!=(uint32_t)expected->bios_present ||
       env.media_fingerprint!=expected->media_fingerprint)
        return SATURN_RESTORE_IDENTITY;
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
    /* Phase 4: apply. Preflight used the same checks as these setters and
     * no binding can change between phases on the paused worker, so a
     * rejection here indicates a contract break; report it distinctly
     * instead of claiming success. */
    if(saturn_rtc_restore(rtc_value, rtc_fraction)!=0 ||
       saturn_ticks_restore(tick_value, tick_fields)!=0 ||
       saturn_noise_restore(noise_seed)!=0)
        return SATURN_RESTORE_SERVICE;
    return SATURN_RESTORE_OK;
}
