/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Staged owned-service restore test for state_restore.c. Builds synthetic
 * SATCAP04 captures in memory and proves that ORTC/OTIM/ONOI are restored
 * only when the envelope validates, the IDNT identity matches the running
 * build/media facts, and every component passes preflight — and that any
 * rejection leaves all three live services exactly unchanged (including a
 * clock-binding mismatch that must not apply earlier components).
 * Scope: owned services only; WRAM/CRAM/OPAD/upstream payloads are dummy
 * bytes here because this building block does not restore them. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rtc.h"
#include "ticks.h"
#include "noise.h"
#include "state_envelope.h"
#include "state_restore.h"

#define WRAM_LEN (0x10000u + 0x200000u)
#define MEDIA_FP UINT64_C(0xAABBCCDDEEFF0011)

static uint8_t *g_buf;
static size_t g_len, g_cap;

static void le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void le64(uint8_t *p, uint64_t v) { le32(p, (uint32_t)v); le32(p + 4, (uint32_t)(v >> 32)); }

static size_t emit_chunk(const char *name, uint32_t version, const uint8_t *payload, uint32_t plen)
{
    size_t at = g_len;
    assert(g_len + 12u + plen <= g_cap);
    memcpy(g_buf + at, name, 4); le32(g_buf + at + 4, version); le32(g_buf + at + 8, plen);
    if(plen) memcpy(g_buf + at + 12, payload, plen);
    g_len = at + 12u + plen;
    return at + 12; /* payload offset */
}

/* Build a SATCAP04 capture with CRAM mib=0. Tick fields and ONOI seed are
 * caller-chosen so binding-mismatch and corrupt-seed cases can be expressed.
 * Returns total length. */
static size_t build_capture(uint32_t tick_fields[3], uint32_t onoi_seed)
{
    static const struct { const char name[4]; uint32_t version; } up[] = {
        {"CART", 1}, {"CS2 ", 2}, {"MSH2", 1}, {"SSH2", 1},
        {"SCSP", 2}, {"SCU ", 1}, {"SMPC", 3}, {"VDP1", 1}, {"VDP2", 1}
    };
    uint8_t dummy[8] = {0xAA, 0xBB, 0xCC, 0xDD, 0x11, 0x22, 0x33, 0x44};
    unsigned i;
    g_len = 0;
    memcpy(g_buf, "SATCAP04", 8); le32(g_buf + 8, 4u);
    le32(g_buf + 12, (uint32_t)(sizeof(void *) * 8u));
    g_len = 16u; /* chunks start after the 16-byte header */
    /* IDNT: build_id=1, pal=1, cart_mib=0, media=1, bios=1,
     * noise_seed=0x1122334455667788, fingerprint=MEDIA_FP. */
    { uint8_t p[24];
      le32(p, SATURN_STATE_BUILD_ID);
      p[4] = 1u; p[5] = 0u; p[6] = 1u; p[7] = 1u;
      le64(p + 8, UINT64_C(0x1122334455667788));
      le64(p + 16, MEDIA_FP);
      emit_chunk("IDNT", 1, p, sizeof(p)); }
    for(i = 0; i < sizeof(up) / sizeof(up[0]); ++i)
        emit_chunk(up[i].name, up[i].version, dummy, sizeof(dummy));
    /* CRAM: mib=0, ram_bytes=0. */
    { uint8_t cram[8] = {0, 0, 0, 0, 0, 0, 0, 0};
      emit_chunk("CRAM", 1, cram, sizeof(cram)); }
    /* ORTC: seconds=951868799, fraction=12000. */
    { uint8_t p[12]; le64(p, 951868799u); le32(p + 8, 12000u);
      emit_chunk("ORTC", 1, p, sizeof(p)); }
    /* OTIM: ticks=140000, caller-chosen fields. */
    { uint8_t p[20]; unsigned k;
      le64(p, 140000u);
      for(k = 0; k < 3u; ++k) le32(p + 8u + 4u * k, tick_fields[k]);
      emit_chunk("OTIM", 1, p, sizeof(p)); }
    /* ONOI: caller-chosen seed. */
    { uint8_t p[4]; le32(p, onoi_seed);
      emit_chunk("ONOI", 1, p, sizeof(p)); }
    /* OPAD: ports=0, zeroed records (envelope-valid, not restored here). */
    { const uint32_t len = 4u + 2u * (4u + 4u + 256u);
      size_t at = g_len;
      assert(g_len + 12u + len <= g_cap);
      memcpy(g_buf + at, "OPAD", 4); le32(g_buf + at + 4, 1u); le32(g_buf + at + 8, len);
      memset(g_buf + at + 12, 0, len);
      g_len = at + 12u + len; }
    /* WRAM: exact length, dummy fill (envelope-valid, not restored here). */
    { size_t at = g_len;
      assert(g_len + 12u + WRAM_LEN <= g_cap);
      memcpy(g_buf + at, "WRAM", 4); le32(g_buf + at + 4, 1u); le32(g_buf + at + 8, WRAM_LEN);
      memset(g_buf + at + 12, 0x5A, WRAM_LEN);
      g_len = at + 12u + WRAM_LEN; }
    return g_len;
}

static struct saturn_state_restore_identity identity(void)
{
    struct saturn_state_restore_identity id;
    id.build_id = SATURN_STATE_BUILD_ID;
    id.pal = 1u;
    id.cart_ram_mib = 0u;
    id.media_present = 1;
    id.media_fingerprint = MEDIA_FP;
    id.bios_present = 1;
    return id;
}

/* Snapshot of the three live services for unchanged-state assertions. */
struct live_snapshot {
    uint64_t rtc_value, tick_value;
    uint32_t rtc_fraction, tick_fields[3], noise;
};

static struct live_snapshot snapshot(void)
{
    struct live_snapshot s;
    saturn_rtc_capture(&s.rtc_value, &s.rtc_fraction);
    saturn_ticks_capture(&s.tick_value, s.tick_fields);
    s.noise = saturn_noise_capture();
    return s;
}

static void expect_unchanged(struct live_snapshot before)
{
    struct live_snapshot after = snapshot();
    assert(after.rtc_value == before.rtc_value);
    assert(after.rtc_fraction == before.rtc_fraction);
    assert(after.tick_value == before.tick_value);
    assert(memcmp(after.tick_fields, before.tick_fields, sizeof after.tick_fields) == 0);
    assert(after.noise == before.noise);
}

/* Live state deliberately different from every capture built below. */
static void setup_live(void)
{
    saturn_rtc_begin(1000u);
    saturn_rtc_frame(1u); /* fraction 1200 */
    saturn_ticks_bind(0, 0);
    saturn_ticks_frame(0u);
    saturn_noise_begin(7u);
}

static uint64_t g_supplied;
static int g_calls;
static int fake_clock(void *ctx, uint64_t *out)
{
    ++g_calls;
    (void)ctx;
    *out = g_supplied;
    return 0;
}

int main(void)
{
    size_t len;
    struct saturn_state_restore_identity id;
    struct live_snapshot before;
    uint32_t virtual_fields[3] = {1u, 0u, 0u};
    uint32_t external_fields[3] = {1u, 1u, 1u};

    g_cap = (size_t)1 << 22; /* 4 MiB: WRAM alone is ~2.11 MB */
    g_buf = malloc(g_cap);
    assert(g_buf);

    /* Argument rejection touches nothing. */
    id = identity();
    assert(saturn_state_restore(0, 0, &id) == SATURN_RESTORE_ARGUMENT);
    len = build_capture(virtual_fields, 0x53435350u);
    assert(saturn_state_restore(g_buf, len, 0) == SATURN_RESTORE_ARGUMENT);

    /* Happy path (virtual ticks): every owned service takes the capture
     * values exactly, including fields that differ from live state. */
    setup_live();
    before = snapshot();
    assert(before.rtc_value == 1000u && before.noise == 7u);
    id = identity();
    assert(saturn_state_restore(g_buf, len, &id) == SATURN_RESTORE_OK);
    {
        struct live_snapshot after = snapshot();
        assert(after.rtc_value == 951868799u && after.rtc_fraction == 12000u);
        assert(after.tick_value == 140000u);
        assert(after.tick_fields[0] == 1u && after.tick_fields[1] == 0u &&
               after.tick_fields[2] == 0u);
        assert(after.noise == 0x53435350u);
    }

    /* Identity mismatches: each must be rejected with all services intact. */
    {
        struct saturn_state_restore_identity variants[6];
        unsigned i;
        for(i = 0; i < 6u; ++i) variants[i] = identity();
        variants[0].pal = 0u;
        variants[1].cart_ram_mib = 1u;
        variants[2].build_id = SATURN_STATE_BUILD_ID + 1u;
        variants[3].media_present = 0;
        variants[4].media_fingerprint = MEDIA_FP ^ UINT64_C(1);
        variants[5].bios_present = 0;
        for(i = 0; i < 6u; ++i) {
            setup_live();
            before = snapshot();
            assert(saturn_state_restore(g_buf, len, &variants[i]) ==
                   SATURN_RESTORE_IDENTITY);
            expect_unchanged(before);
        }
    }

    /* Corrupt ONOI seed (0 freezes the PRNG): envelope rejection, intact. */
    setup_live();
    before = snapshot();
    len = build_capture(virtual_fields, 0u);
    id = identity();
    assert(saturn_state_restore(g_buf, len, &id) == SATURN_RESTORE_ENVELOPE);
    expect_unchanged(before);

    /* Wrong magic: envelope rejection, intact. */
    setup_live();
    before = snapshot();
    len = build_capture(virtual_fields, 0x53435350u);
    memcpy(g_buf, "SATCAP03", 8);
    assert(saturn_state_restore(g_buf, len, &id) == SATURN_RESTORE_ENVELOPE);
    expect_unchanged(before);

    /* Clock-binding mismatch: capture claims external+sampled but the live
     * binding is virtual. Preflight must reject before applying RTC/ONOI. */
    setup_live();
    before = snapshot();
    len = build_capture(external_fields, 0x53435350u);
    id = identity();
    assert(saturn_state_restore(g_buf, len, &id) == SATURN_RESTORE_ENVELOPE);
    expect_unchanged(before);

    /* External positive path: live fake clock bound and sampled once. */
    g_supplied = UINT64_C(5000000);
    g_calls = 0;
    saturn_ticks_bind(&g_calls, fake_clock);
    assert(saturn_ticks_sample() == 0);
    saturn_rtc_begin(2000u);
    saturn_noise_begin(9u);
    id = identity();
    assert(saturn_state_restore(g_buf, len, &id) == SATURN_RESTORE_OK);
    {
        struct live_snapshot after = snapshot();
        assert(after.tick_value == 140000u);
        assert(after.tick_fields[1] == 1u && after.tick_fields[2] == 1u);
        assert(after.rtc_value == 951868799u);
        assert(after.noise == 0x53435350u);
    }

    free(g_buf);
    return 0;
}
