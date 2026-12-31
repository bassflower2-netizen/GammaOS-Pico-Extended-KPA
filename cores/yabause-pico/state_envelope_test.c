/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Pure envelope validation test for state_envelope.c. Builds a synthetic
 * SATCAP04 capture in memory (upstream payloads are opaque dummy bytes,
 * owned chunks carry real values) and checks acceptance, reported offsets,
 * identity binding, and rejection of every structural/value corruption
 * without touching any guest or service state. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rtc.h"
#include "state_envelope.h"
#include "state_crc.h"

static uint8_t *g_buf;
static size_t g_len, g_cap;

static void put32(size_t off, uint32_t v)
{
    g_buf[off] = (uint8_t)v; g_buf[off + 1] = (uint8_t)(v >> 8);
    g_buf[off + 2] = (uint8_t)(v >> 16); g_buf[off + 3] = (uint8_t)(v >> 24);
}
static void put64(size_t off, uint64_t v) { put32(off, (uint32_t)v); put32(off + 4, (uint32_t)(v >> 32)); }

static size_t emit_chunk(const char *name, uint32_t version, const uint8_t *payload, uint32_t plen)
{
    size_t at = g_len;
    assert(g_len + 12u + plen <= g_cap);
    memcpy(g_buf + at, name, 4); put32(at + 4, version); put32(at + 8, plen);
    if(plen) memcpy(g_buf + at + 12, payload, plen);
    g_len = at + 12u + plen;
    return at + 12; /* payload offset */
}

/* Build the canonical capture with CRAM mib=1 and externally-sampled ticks.
 * Returns total length. */
static size_t build_capture(uint8_t *cram_ram)
{
    static const struct { const char name[4]; uint32_t version; } up[] = {
        {"CART", 1}, {"CS2 ", 2}, {"MSH2", 2}, {"SSH2", 2},
        {"SCSP", 2}, {"SCU ", 1}, {"SMPC", 3}, {"VDP1", 1}, {"VDP2", 1}
    };
    uint8_t dummy[8] = {0xAA, 0xBB, 0xCC, 0xDD, 0x11, 0x22, 0x33, 0x44};
    enum { ORTC_LEN = 12, OTIM_LEN = 20, ONOI_LEN = 4 };
    const uint32_t opad_len = 4u + 2u * (4u + 4u + 256u);
    unsigned i;
    g_len = 0;
    memcpy(g_buf, "SATCAP04", 8); put32(8, 4u);
    put32(12, (uint32_t)(sizeof(void *) * 8u));
    g_len = 16; /* header consumed; first chunk follows */
    /* IDNT v1: build_id=SATURN_STATE_BUILD_ID, pal=1, cart=1MiB, media+bios present,
     * noise_seed=0x1122334455667788, fingerprint=0xAABBCCDDEEFF0011.
     * All fields little-endian, matching state_envelope.c. */
    { size_t at = g_len;
      uint32_t bid = SATURN_STATE_BUILD_ID;
      uint8_t fl[4] = {1u, 1u, 1u, 1u}; /* pal, cart_mib, media, bios */
      memcpy(g_buf + at, "IDNT", 4); put32(at + 4, 1u); put32(at + 8, 24u);
      put32(at + 12, bid); memcpy(g_buf + at + 16, fl, 4);
      put32(at + 20, 0x55667788u); put32(at + 24, 0x11223344u); /* noise_seed */
      put32(at + 28, 0xEEFF0011u); put32(at + 32, 0xAABBCCDDu); /* fingerprint */
      g_len = at + 12 + 24;
    }
    for(i = 0; i < sizeof(up) / sizeof(up[0]); ++i)
        emit_chunk(up[i].name, up[i].version, dummy, sizeof(dummy));
    /* CRAM: mib=1, ram_bytes=1MiB, then DRAM payload. */
    {
        size_t at = g_len;
        memcpy(g_buf + at, "CRAM", 4); put32(at + 4, 1u);
        put32(at + 8, 8u + (1u << 20));
        put32(at + 12, 1u); put32(at + 16, 1u << 20);
        memset(g_buf + at + 20, 0x5A, 1u << 20);
        memcpy(g_buf + at + 20, cram_ram, 1u << 20);
        g_len = at + 12 + 8u + (1u << 20);
    }
    /* ORTC: seconds=951868799, fraction=12000. */
    { size_t at = g_len; memcpy(g_buf + at, "ORTC", 4); put32(at + 4, 1u); put32(at + 8, ORTC_LEN);
      put64(at + 12, 951868799u); put32(at + 20, 12000u); g_len = at + 12 + ORTC_LEN; }
    /* OTIM: ticks=140000, fraction=1, sampled=1, external=1 */
    { size_t at = g_len; memcpy(g_buf + at, "OTIM", 4); put32(at + 4, 1u); put32(at + 8, OTIM_LEN);
      put64(at + 12, 140000u); put32(at + 20, 1u); put32(at + 24, 1u); put32(at + 28, 1u);
      g_len = at + 12 + OTIM_LEN; }
    /* ONOI */
    { size_t at = g_len; memcpy(g_buf + at, "ONOI", 4); put32(at + 4, 1u); put32(at + 8, ONOI_LEN);
      put32(at + 12, 0x53435350u); g_len = at + 12 + ONOI_LEN; }
    /* OPAD: ports=2; port0 offset=0 span=256 data=0x01; port1 offset=16 span=8 */
    { size_t at = g_len, p = at + 12;
      memcpy(g_buf + at, "OPAD", 4); put32(at + 4, 1u); put32(at + 8, opad_len);
      put32(p, 2u);
      put32(p + 4, 0u); put32(p + 8, 256u); memset(g_buf + p + 12, 0x01, 256);
      put32(p + 268, 16u); put32(p + 272, 8u); memset(g_buf + p + 276, 0x02, 256);
      g_len = at + 12 + opad_len; }
    { size_t at=g_len;
      memcpy(g_buf+at,"OSYS",4); put32(at+4,2u); put32(at+8,SATURN_SYSTEM_WORDS*4u);
      memset(g_buf+at+12,0,SATURN_SYSTEM_WORDS*4u);
      put32(at+12+SYS_VBLANK*4u,225u); g_len=at+12+SATURN_SYSTEM_WORDS*4u; }
    { size_t at=g_len; uint32_t n=SATURN_VIDEO_MIN_BYTES;
      memcpy(g_buf+at,"OVID",4); put32(at+4,2u); put32(at+8,n);
      memset(g_buf+at+12,0,n); g_len=at+12+n; }
    { size_t at=g_len; uint32_t n=SATURN_TITAN_FIXED_BYTES;
      memcpy(g_buf+at,"OTIT",4); put32(at+4,1u); put32(at+8,n);
      memset(g_buf+at+12,0,n); g_len=at+12+n; }
    { size_t at=g_len;
      memcpy(g_buf+at,"OAUD",4); put32(at+4,1u); put32(at+8,12u);
      memset(g_buf+at+12,0,12); g_len=at+24; }
    { size_t at=g_len; uint32_t n=SATURN_MUSASHI_WORDS*4u;
      memcpy(g_buf+at,"OM68",4); put32(at+4,1u); put32(at+8,n);
      memset(g_buf+at+12,0,n); g_len=at+12+n; }
    { size_t at=g_len; uint32_t n=SATURN_CD_AUX_BYTES;
      memcpy(g_buf+at,"OCD2",4); put32(at+4,2u); put32(at+8,n);
      memset(g_buf+at+12,0,n); g_len=at+12+n; }
    { size_t at=g_len; uint32_t n=SATURN_DSP_BANK_BYTES;
      memcpy(g_buf+at,"ODSP",4); put32(at+4,1u); put32(at+8,n);
      memset(g_buf+at+12,0,n); g_len=at+12+n; }
    /* WRAM: BupRam 64KiB + HighWram/LowWram 1MiB each */
    { size_t at = g_len; uint32_t wsize = 0x10000u + 2u * 0x100000u;
      memcpy(g_buf + at, "WRAM", 4); put32(at + 4, 1u); put32(at + 8, wsize);
      memset(g_buf + at + 12, 0x77, wsize); g_len = at + 12 + wsize; }
    memcpy(g_buf+g_len,"ICRC",4);put32(g_len+4,1u);put32(g_len+8,4u);
    g_len+=16;
    saturn_state_seal(g_buf,g_len);
    return g_len;
}

static void expect_ok(void)
{
    struct saturn_state_envelope env;
    assert(saturn_state_envelope_validate(g_buf, g_len, &env) == SATURN_ENVELOPE_OK);
    assert(env.version == 4u && env.pointer_bits == (uint32_t)(sizeof(void *) * 8u));
    assert(env.build_id == SATURN_STATE_BUILD_ID && env.pal == 1u);
    assert(env.idnt_cart_mib == 1u && env.cram_mib == 1u);
    assert(env.media_present == 1u && env.bios_present == 1u);
    assert(env.noise_seed == 0x1122334455667788ull &&
           env.media_fingerprint == 0xAABBCCDDEEFF0011ull);
    assert(env.idnt_offset == 28u);
    assert(env.idnt_offset < env.ortc_offset && env.ortc_offset < env.otim_offset &&
           env.otim_offset < env.onoi_offset && env.onoi_offset < env.opad_offset &&
           env.opad_offset < env.wram_offset);
}

/* IDNT rejection probes; restore the good bytes after each. */
static void probe_idnt(void)
{
    struct saturn_state_envelope env;
    size_t off;
    assert(saturn_state_envelope_validate(g_buf, g_len, &env) == SATURN_ENVELOPE_OK);
    off = env.idnt_offset;
    /* Bad pal. */
    g_buf[off + 4] = 2u;
    assert(saturn_state_envelope_validate(g_buf, g_len, &env) == SATURN_ENVELOPE_OWNED);
    g_buf[off + 4] = 1u;
    /* Bad cart size (not 0/1/4 MiB). */
    g_buf[off + 5] = 2u;
    assert(saturn_state_envelope_validate(g_buf, g_len, &env) == SATURN_ENVELOPE_OWNED);
    g_buf[off + 5] = 1u;
    /* Zero build id. */
    put32(off, 0u);
    assert(saturn_state_envelope_validate(g_buf, g_len, &env) == SATURN_ENVELOPE_OWNED);
    put32(off, SATURN_STATE_BUILD_ID);
    /* media_present=0 with a nonzero fingerprint. */
    g_buf[off + 6] = 0u;
    assert(saturn_state_envelope_validate(g_buf, g_len, &env) == SATURN_ENVELOPE_OWNED);
    g_buf[off + 6] = 1u;
    /* IDNT cart size disagrees with the CRAM chunk. */
    g_buf[off + 5] = 4u;
    assert(saturn_state_envelope_validate(g_buf, g_len, &env) == SATURN_ENVELOPE_OWNED);
    g_buf[off + 5] = 1u;
    /* Corrupt IDNT name (dropped identity chunk). */
    g_buf[16] = 'X';
    assert(saturn_state_envelope_validate(g_buf, g_len, &env) == SATURN_ENVELOPE_CHUNK);
    g_buf[16] = 'I';
    /* Wrong IDNT version. */
    put32(16 + 4, 2u);
    assert(saturn_state_envelope_validate(g_buf, g_len, &env) == SATURN_ENVELOPE_CHUNK);
    put32(16 + 4, 1u);
    expect_ok();
}

int main(void)
{
    uint8_t *cram_ram = malloc(1u << 20);
    size_t good_len;
    struct saturn_state_envelope env;
    assert(cram_ram != NULL);
    memset(cram_ram, 0xC3, 1u << 20);
    g_cap = (1u << 20) + 8u + (0x10000u + 2u * 0x100000u) + SATURN_VIDEO_MIN_BYTES + SATURN_TITAN_FIXED_BYTES + SATURN_CD_AUX_BYTES + SATURN_DSP_BANK_BYTES + 4096;
    g_buf = malloc(g_cap);
    assert(g_buf != NULL);

    /* Valid capture, with and without output struct. */
    good_len = build_capture(cram_ram);
    expect_ok();
    assert(saturn_state_envelope_validate(g_buf, good_len, NULL) == SATURN_ENVELOPE_OK);

    assert(saturn_state_crc32((const uint8_t *)"123456789",9)==0xcbf43926u);
    assert(saturn_state_crc32(NULL,0)==0);
    /* Changing an otherwise opaque byte must fail before publishing any
     * offsets. Exercise first and last RAM bytes and the CRC itself. */
    assert(!saturn_state_envelope_validate(g_buf,good_len,&env));
    const size_t damage[]={env.core[0].offset,env.wram_offset,good_len-17,good_len-1};
    for(size_t i=0;i<sizeof damage/sizeof *damage;i++) {
        g_buf[damage[i]]^=1;
        env.version=0xbaad;
        assert(saturn_state_envelope_validate(g_buf,good_len,&env)==SATURN_ENVELOPE_INTEGRITY);
        assert(env.version==0xbaad);
        g_buf[damage[i]]^=1;
    }
    expect_ok();
    /* Header corruptions (restored after each probe). */
    g_buf[0] ^= 1;
    assert(saturn_state_envelope_validate(g_buf, good_len, &env) == SATURN_ENVELOPE_HEADER);
    g_buf[0] ^= 1;
    /* SATCAP03 predates the identity binding and must be rejected. */
    memcpy(g_buf, "SATCAP03", 8); put32(8, 3u);
    assert(saturn_state_envelope_validate(g_buf, good_len, &env) == SATURN_ENVELOPE_HEADER);
    memcpy(g_buf, "SATCAP04", 8); put32(8, 4u);
    expect_ok();
    probe_idnt();
    put32(12, (uint32_t)(sizeof(void *) * 8u) ^ 1u);
    assert(saturn_state_envelope_validate(g_buf, good_len, &env) == SATURN_ENVELOPE_HEADER);
    put32(12, (uint32_t)(sizeof(void *) * 8u));
    expect_ok();

    /* Truncation and trailing garbage. */
    assert(saturn_state_envelope_validate(g_buf, good_len - 1, &env) != SATURN_ENVELOPE_OK);
    assert(saturn_state_envelope_validate(g_buf, 15, &env) == SATURN_ENVELOPE_TRUNCATED);
    assert(saturn_state_envelope_validate(NULL, good_len, &env) == SATURN_ENVELOPE_ARGUMENT);
    g_buf[good_len] = 0;
    assert(saturn_state_envelope_validate(g_buf, good_len + 1, &env) == SATURN_ENVELOPE_TRUNCATED);

    /* First upstream chunk is now at offset 16 + 12 + 24 (after IDNT). */
    put32(52 + 4, 2u);
    assert(saturn_state_envelope_validate(g_buf, good_len, &env) == SATURN_ENVELOPE_CHUNK);
    put32(52 + 4, 1u);
    g_buf[52] = 'X';
    assert(saturn_state_envelope_validate(g_buf, good_len, &env) == SATURN_ENVELOPE_CHUNK);
    g_buf[52] = 'C';

    /* Owned-chunk value corruptions via reported offsets. Capture a
     * successful envelope into main's env first; failed probes above left
     * it unset. */
    assert(saturn_state_envelope_validate(g_buf, good_len, &env) == SATURN_ENVELOPE_OK);
    put32(env.ortc_offset + 8, 60000u);
    assert(saturn_state_envelope_validate(g_buf, good_len, &env) == SATURN_ENVELOPE_OWNED);
    put32(env.ortc_offset + 8, 12000u);
    put64(env.ortc_offset, (uint64_t)SATURN_RTC_MAX + 1u);
    assert(saturn_state_envelope_validate(g_buf, good_len, &env) == SATURN_ENVELOPE_OWNED);
    put64(env.ortc_offset, 951868799u);
    put32(env.otim_offset + 8, 3u); /* fraction >= 3 */
    assert(saturn_state_envelope_validate(g_buf, good_len, &env) == SATURN_ENVELOPE_OWNED);
    put32(env.otim_offset + 8, 1u);
    put32(env.otim_offset + 16, 0u); /* sampled without external source */
    assert(saturn_state_envelope_validate(g_buf, good_len, &env) == SATURN_ENVELOPE_OWNED);
    put32(env.otim_offset + 16, 1u);
    put32(env.onoi_offset, 0u); /* frozen PRNG state */
    assert(saturn_state_envelope_validate(g_buf, good_len, &env) == SATURN_ENVELOPE_OWNED);
    put32(env.onoi_offset, 0x53435350u);
    put32(env.opad_offset + 8, 257u); /* port0 span overflow (offset at +4) */
    assert(saturn_state_envelope_validate(g_buf, good_len, &env) == SATURN_ENVELOPE_OWNED);
    put32(env.opad_offset + 8, 256u);
    expect_ok();

    free(cram_ram);
    free(g_buf);
    puts("SATCAP04 envelope pre-validation: order/versions, IDNT identity binding, owned-value consistency, offsets and rejection paths passed");
    return 0;
}
