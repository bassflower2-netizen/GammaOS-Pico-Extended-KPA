/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Staged owned-service restore test for state_restore.c. Builds synthetic
 * SATCAP04 captures in memory and proves that ORTC/OTIM/ONOI/OPAD are
 * restored only when the envelope validates, the IDNT identity matches the
 * running build/media facts, and every component passes preflight — and
 * that any rejection leaves all four live services exactly unchanged
 * (including a clock-binding mismatch or faulted pad that must not apply
 * earlier components). Scope: owned services only; WRAM/CRAM/upstream
 * payloads are dummy bytes here because this building block does not
 * restore them. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pad.h"
#include "rtc.h"
#include "ticks.h"
#include "noise.h"
#include "state_envelope.h"
#include "state_crc.h"
#include "state_restore.h"
#include "peripheral.h" /* PORTDATA1/2 extern decl; defined by smpc.c in the
                           * production core, stubbed here for this isolated test. */
PortData_struct PORTDATA1, PORTDATA2;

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
static uint32_t rd32l(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static size_t emit_chunk(const char *name, uint32_t version, const uint8_t *payload, uint32_t plen)
{
    size_t at = g_len;
    assert(g_len + 12u + plen <= g_cap);
    memcpy(g_buf + at, name, 4); le32(g_buf + at + 4, version); le32(g_buf + at + 8, plen);
    if(plen) memcpy(g_buf + at + 12, payload, plen);
    g_len = at + 12u + plen;
    return at + 12; /* payload offset */
}

/* OPAD chunk contents for build_capture, set by tests via this global:
 * ports is the plug mask; pressed[i] is encoded on the wire exactly like
 * pad.c publish(); corrupt selects one deliberate defect (0=valid,
 * 1=reserved wire bit cleared on port 0, 2=data[0] wrong on port 1,
 * 3=span short on port 0, 4=nonzero tail byte on an unplugged port,
 * 5=nonzero tail byte past the live wire bytes on a plugged port). The default carries nonzero pressed bits on
 * both ports so the happy path proves pads actually change. */
struct opad_spec {
    uint32_t ports;
    uint16_t pressed[2];
    int corrupt;
};
static struct opad_spec g_opad = { 3u, { SATURN_PAD_UP | SATURN_PAD_A,
                                         SATURN_PAD_START | SATURN_PAD_B }, 0 };

static void opad_reset(void)
{
    g_opad.ports = 3u;
    g_opad.pressed[0] = SATURN_PAD_UP | SATURN_PAD_A;
    g_opad.pressed[1] = SATURN_PAD_START | SATURN_PAD_B;
    g_opad.corrupt = 0;
}

/* Inverse of pad.c publish(): pressed bit i clears wire bit positions[i]. */
static uint16_t opad_wire(uint16_t pressed)
{
    static const unsigned char positions[] =
        {4, 5, 6, 7, 3, 2, 0, 1, 14, 13, 12, 11, 15};
    uint16_t wire = 0xffffu;
    unsigned i;
    for(i = 0; i < 13u; ++i)
        if(pressed & (uint16_t)(1u << i))
            wire &= (uint16_t)~(1u << positions[i]);
    return wire;
}

/* Cart RAM size (MiB) for build_capture: drives both the CRAM chunk and
 * the IDNT cart flag, and identity() below mirrors it. Default 0 keeps
 * every pre-existing test byte-identical; the restore_ram tests set it
 * to 1 and 4 for the non-empty CRAM paths. */
static uint32_t g_cart_mib = 0;

/* CART chunk payload length for build_capture. Default 8 (dummy bytes);
 * the upstream stage tests set it to 4, the only genuine size: pinned
 * CartSaveState writes exactly one u32 carttype. */
static uint32_t g_cart_payload_len = 8u;

/* Deterministic position-dependent RAM fill, so staging buffers can be
 * verified byte-exactly instead of by uniform-fill spot checks. */
static uint8_t ram_pattern(size_t i)
{
    return (uint8_t)(i ^ (i >> 9) ^ (i >> 18));
}

/* Build a SATCAP04 capture with CRAM mib=g_cart_mib. Tick fields and ONOI
 * seed are caller-chosen so binding-mismatch and corrupt-seed cases can
 * be expressed. The OPAD chunk comes from g_opad. Returns total length. */
static size_t build_capture(uint32_t tick_fields[3], uint32_t onoi_seed)
{
    static const struct { const char name[4]; uint32_t version; } up[] = {
        {"CART", 1}, {"CS2 ", 2}, {"MSH2", 2}, {"SSH2", 2},
        {"SCSP", 2}, {"SCU ", 1}, {"SMPC", 3}, {"VDP1", 1}, {"VDP2", 1}
    };
    uint8_t dummy[8] = {0xAA, 0xBB, 0xCC, 0xDD, 0x11, 0x22, 0x33, 0x44};
    unsigned i;
    g_len = 0;
    memcpy(g_buf, "SATCAP04", 8); le32(g_buf + 8, 4u);
    le32(g_buf + 12, (uint32_t)(sizeof(void *) * 8u));
    g_len = 16u; /* chunks start after the 16-byte header */
    /* IDNT: build_id=SATURN_STATE_BUILD_ID, pal=1, cart_mib=g_cart_mib, media=1, bios=1,
     * noise_seed=0x1122334455667788, fingerprint=MEDIA_FP. */
    { uint8_t p[24];
      le32(p, SATURN_STATE_BUILD_ID);
      p[4] = 1u; p[5] = g_cart_mib; p[6] = 1u; p[7] = 1u;
      le64(p + 8, UINT64_C(0x1122334455667788));
      le64(p + 16, MEDIA_FP);
      emit_chunk("IDNT", 1, p, sizeof(p)); }
    for(i = 0; i < sizeof(up) / sizeof(up[0]); ++i)
        emit_chunk(up[i].name, up[i].version, dummy,
                   i == 0u ? g_cart_payload_len : sizeof(dummy));
    /* CRAM: mib=g_cart_mib, ram_bytes=mib*MiB, pattern-filled data. */
    { size_t bytes = (size_t)g_cart_mib * SATURN_STATE_MIB;
      uint32_t plen = (uint32_t)(8u + bytes);
      assert(g_len + 12u + plen <= g_cap);
      memcpy(g_buf + g_len, "CRAM", 4); le32(g_buf + g_len + 4, 1u);
      le32(g_buf + g_len + 8, plen);
      le32(g_buf + g_len + 12, g_cart_mib);
      le32(g_buf + g_len + 16, (uint32_t)bytes);
      for(size_t i = 0; i < bytes; ++i)
          g_buf[g_len + 20u + i] = ram_pattern(i);
      g_len += 12u + plen; }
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
    /* OPAD: per-port records from g_opad (offset/size/data[256]), encoded
     * exactly like pad.c publish() so the restore preflight accepts valid
     * chunks and rejects the deliberate corrupt variants. */
    { const uint32_t len = 4u + 2u * (4u + 4u + 256u);
      size_t at = g_len;
      unsigned port;
      assert(g_len + 12u + len <= g_cap);
      memcpy(g_buf + at, "OPAD", 4); le32(g_buf + at + 4, 1u); le32(g_buf + at + 8, len);
      memset(g_buf + at + 12, 0, len);
      le32(g_buf + at + 12, g_opad.ports);
      for(port = 0; port < 2u; ++port) {
          uint8_t *rec = g_buf + at + 12u + 4u + port * (4u + 4u + 256u);
          uint32_t span;
          le32(rec, 0u); /* offset */
          if(g_opad.ports & (1u << port)) {
              uint16_t wire = opad_wire(g_opad.pressed[port]);
              span = 4u;
              rec[8] = 0xf1u; rec[9] = 0x02u;
              if(g_opad.corrupt == 1 && port == 0u)
                  wire &= (uint16_t)~(1u << 8); /* reserved bit low */
              rec[10] = (uint8_t)wire; rec[11] = (uint8_t)(wire >> 8);
              if(g_opad.corrupt == 2 && port == 1u)
                  rec[8] = 0xf2u; /* wrong first byte */
              if(g_opad.corrupt == 3 && port == 0u)
                  span = 3u; /* short span, wire bytes still present */
              if(g_opad.corrupt == 5 && port == 0u)
                  rec[12] = 0xa5u; /* nonzero byte past the live wire bytes */
          } else {
              span = 1u;
              rec[8] = 0xf0u;
              if(g_opad.corrupt == 4)
                  rec[9] = 0xffu; /* nonzero byte in the zero tail (span==1) */
          }
          le32(rec + 4, span);
      }
      g_len = at + 12u + len; }
    { uint8_t sys[SATURN_SYSTEM_WORDS*4u]={0};
      le32(sys+SYS_VBLANK*4u,225u);
      emit_chunk("OSYS",2,sys,sizeof sys); }
    { static const uint8_t video[SATURN_VIDEO_MIN_BYTES]={0},audio[12]={0};
      emit_chunk("OVID",2,video,sizeof video);
      static const uint8_t titan[SATURN_TITAN_FIXED_BYTES]={0};
      emit_chunk("OTIT",1,titan,sizeof titan);emit_chunk("OAUD",1,audio,sizeof audio); }
    { uint8_t m[SATURN_MUSASHI_WORDS*4u]={0};emit_chunk("OM68",1,m,sizeof m); }
    { static const uint8_t cd[SATURN_CD_AUX_BYTES]={0};emit_chunk("OCD2",2,cd,sizeof cd); }
    { static const uint8_t dsp[SATURN_DSP_BANK_BYTES]={0};emit_chunk("ODSP",1,dsp,sizeof dsp); }
    /* WRAM: exact length, position-dependent pattern fill. */
    { size_t at = g_len;
      assert(g_len + 12u + WRAM_LEN <= g_cap);
      memcpy(g_buf + at, "WRAM", 4); le32(g_buf + at + 4, 1u); le32(g_buf + at + 8, WRAM_LEN);
      for(size_t i = 0; i < WRAM_LEN; ++i)
          g_buf[at + 12u + i] = ram_pattern(i);
      g_len = at + 12u + WRAM_LEN; }
    { uint8_t crc[4]={0};emit_chunk("ICRC",1,crc,sizeof crc); }
    saturn_state_seal(g_buf,g_len);
    return g_len;
}

static struct saturn_state_restore_identity identity(void)
{
    struct saturn_state_restore_identity id;
    id.build_id = SATURN_STATE_BUILD_ID;
    id.pal = 1u;
    id.cart_ram_mib = g_cart_mib;
    id.media_present = 1;
    id.media_fingerprint = MEDIA_FP;
    id.bios_present = 1;
    id.noise_seed = UINT64_C(0x1122334455667788);
    id.bootstrap = 0;
    id.bios_fingerprint = 0;
    return id;
}

/* Snapshot of the four live services for unchanged-state assertions.
 * Assumes healthy pads (saturn_pad_capture asserts its invariants). */
struct live_snapshot {
    uint64_t rtc_value, tick_value;
    uint32_t rtc_fraction, tick_fields[3], noise;
    uint16_t pad_pressed[2];
    unsigned pad_mask;
};

static struct live_snapshot snapshot(void)
{
    struct live_snapshot s;
    saturn_rtc_capture(&s.rtc_value, &s.rtc_fraction);
    saturn_ticks_capture(&s.tick_value, s.tick_fields);
    s.noise = saturn_noise_capture();
    assert(saturn_pad_capture(s.pad_pressed, &s.pad_mask) == 0);
    return s;
}

static void expect_services_unchanged(struct live_snapshot before)
{
    struct live_snapshot after;
    saturn_rtc_capture(&after.rtc_value, &after.rtc_fraction);
    saturn_ticks_capture(&after.tick_value, after.tick_fields);
    after.noise = saturn_noise_capture();
    assert(after.rtc_value == before.rtc_value);
    assert(after.rtc_fraction == before.rtc_fraction);
    assert(after.tick_value == before.tick_value);
    assert(memcmp(after.tick_fields, before.tick_fields, sizeof after.tick_fields) == 0);
    assert(after.noise == before.noise);
}

static void expect_unchanged(struct live_snapshot before)
{
    struct live_snapshot after = snapshot();
    expect_services_unchanged(before);
    assert(after.pad_pressed[0] == before.pad_pressed[0]);
    assert(after.pad_pressed[1] == before.pad_pressed[1]);
    assert(after.pad_mask == before.pad_mask);
}

/* Live state deliberately different from every capture built below.
 * Pads: both ports plugged (mask 3), no callback, sampled once so the
 * live records are healthy and read zero pressed bits. */
static void setup_live(void)
{
    saturn_rtc_begin(1000u);
    saturn_rtc_frame(1u); /* fraction 1200 */
    saturn_ticks_bind(0, 0);
    saturn_ticks_frame(0u);
    saturn_noise_begin(7u);
    saturn_pad_bind(0, 0, 3u);
    assert(saturn_pad_sample() == 0);
}

/* Same as setup_live but with a caller-chosen plug mask. */
static void setup_live_ports(unsigned mask)
{
    saturn_rtc_begin(1000u);
    saturn_rtc_frame(1u); /* fraction 1200 */
    saturn_ticks_bind(0, 0);
    saturn_ticks_frame(0u);
    saturn_noise_begin(7u);
    saturn_pad_bind(0, 0, mask);
    assert(saturn_pad_sample() == 0);
}

/* Pad read callback that always fails: drives the live pad into its
 * sticky faulted state for the faulted-pad rejection test. */
static int bad_read(void *ctx, uint16_t pressed[2])
{
    (void)ctx; (void)pressed;
    return -1;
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

    g_cap = (size_t)8 << 20; /* 8 MiB: mib=4 CRAM + WRAM (~6.16 MB total) */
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
    assert(before.pad_pressed[0] == 0u && before.pad_pressed[1] == 0u &&
           before.pad_mask == 3u);
    id = identity();
    assert(saturn_state_restore(g_buf, len, &id) == SATURN_RESTORE_OK);
    {
        struct live_snapshot after = snapshot();
        assert(after.rtc_value == 951868799u && after.rtc_fraction == 12000u);
        assert(after.tick_value == 140000u);
        assert(after.tick_fields[0] == 1u && after.tick_fields[1] == 0u &&
               after.tick_fields[2] == 0u);
        assert(after.noise == 0x53435350u);
        /* Pads take the capture's nonzero pressed bits on both ports. */
        assert(after.pad_pressed[0] == (SATURN_PAD_UP | SATURN_PAD_A));
        assert(after.pad_pressed[1] == (SATURN_PAD_START | SATURN_PAD_B));
        assert(after.pad_mask == 3u);
    }

    /* Identity mismatches: each must be rejected with all services intact. */
    {
        struct saturn_state_restore_identity variants[9];
        unsigned i;
        for(i = 0; i < 9u; ++i) variants[i] = identity();
        variants[0].pal = 0u;
        variants[1].cart_ram_mib = 1u;
        variants[2].build_id = SATURN_STATE_BUILD_ID + 1u;
        variants[3].media_present = 0;
        variants[4].media_fingerprint = MEDIA_FP ^ UINT64_C(1);
        variants[5].bios_present = 0;
        variants[6].noise_seed ^= 1u;
        variants[7].bios_fingerprint = UINT64_C(1)<<35;
        variants[8].bootstrap = 1;
        for(i = 0; i < 9u; ++i) {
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

    /* OPAD plug-mask mismatch: capture claims only port 0, live mask is 3.
     * Envelope rejection with every service intact. */
    setup_live();
    before = snapshot();
    g_opad.ports = 2u;
    len = build_capture(virtual_fields, 0x53435350u);
    id = identity();
    assert(saturn_state_restore(g_buf, len, &id) == SATURN_RESTORE_ENVELOPE);
    expect_unchanged(before);

    /* Corrupt OPAD wire invariants: each defect must fail preflight before
     * any component is applied. */
    {
        int corrupt;
        for(corrupt = 1; corrupt <= 3; ++corrupt) {
            setup_live();
            before = snapshot();
            opad_reset();
            g_opad.corrupt = corrupt;
            len = build_capture(virtual_fields, 0x53435350u);
            id = identity();
            assert(saturn_state_restore(g_buf, len, &id) ==
                   SATURN_RESTORE_ENVELOPE);
            expect_unchanged(before);
        }
    }

    /* Unplugged-port happy path: only port 0 plugged in capture and live.
     * The restore updates port 0 and leaves the unplugged port untouched. */
    setup_live_ports(1u);
    before = snapshot();
    assert(before.pad_mask == 1u && before.pad_pressed[1] == 0u);
    opad_reset();
    g_opad.ports = 1u;
    len = build_capture(virtual_fields, 0x53435350u);
    id = identity();
    assert(saturn_state_restore(g_buf, len, &id) == SATURN_RESTORE_OK);
    {
        struct live_snapshot after = snapshot();
        assert(after.pad_pressed[0] == (SATURN_PAD_UP | SATURN_PAD_A));
        assert(after.pad_mask == 1u && after.pad_pressed[1] == 0u);
    }

    /* Nonzero data tail on an unplugged port (span==1): the old
     * span-relative loop never ran, so this defect slipped through.
     * Must now fail preflight with every service intact. */
    setup_live_ports(1u);
    before = snapshot();
    opad_reset();
    g_opad.ports = 1u;
    g_opad.corrupt = 4;
    len = build_capture(virtual_fields, 0x53435350u);
    id = identity();
    assert(saturn_state_restore(g_buf, len, &id) == SATURN_RESTORE_ENVELOPE);
    expect_unchanged(before);

    /* Nonzero data tail past the live wire bytes on a plugged port. */
    setup_live();
    before = snapshot();
    opad_reset();
    g_opad.corrupt = 5;
    len = build_capture(virtual_fields, 0x53435350u);
    id = identity();
    assert(saturn_state_restore(g_buf, len, &id) == SATURN_RESTORE_ENVELOPE);
    expect_unchanged(before);

    /* Faulted live pad: preflight must reject before RTC/Ticks/Noise are
     * applied, so the three services stay exactly as they were. */
    setup_live();
    before = snapshot();
    saturn_pad_bind(0, bad_read, 3u);
    assert(saturn_pad_sample() == -1);
    assert(saturn_pad_fault());
    opad_reset();
    len = build_capture(virtual_fields, 0x53435350u);
    id = identity();
    assert(saturn_state_restore(g_buf, len, &id) == SATURN_RESTORE_ENVELOPE);
    expect_services_unchanged(before);
    setup_live(); /* recover healthy pads for any later use */

    /* External positive path: live fake clock bound and sampled once. */
    g_supplied = UINT64_C(5000000);
    g_calls = 0;
    saturn_ticks_bind(&g_calls, fake_clock);
    assert(saturn_ticks_sample() == 0);
    saturn_rtc_begin(2000u);
    saturn_noise_begin(9u);
    len = build_capture(external_fields, 0x53435350u);
    id = identity();
    assert(saturn_state_restore(g_buf, len, &id) == SATURN_RESTORE_OK);
    {
        struct live_snapshot after = snapshot();
        assert(after.tick_value == 140000u);
        assert(after.tick_fields[1] == 1u && after.tick_fields[2] == 1u);
        assert(after.rtc_value == 951868799u);
        assert(after.noise == 0x53435350u);
    }

    /* --- saturn_state_restore_ram: staged CRAM/WRAM import (no live
     * state touched; staging buffers are sentinel-prefilled so every
     * rejection proves the preflight left them untouched). --- */
    {
        uint8_t *cram_stg = malloc(SATURN_STATE_MIB * 4u);
        uint8_t *wram_stg = malloc(SATURN_STATE_WRAM_BYTES);
        size_t i;
        assert(cram_stg && wram_stg);

        /* Happy path, mib=0: CRAM destination may be NULL/cap 0. */
        g_cart_mib = 0u;
        len = build_capture(virtual_fields, 0x53435350u);
        memset(wram_stg, 0xe7u, SATURN_STATE_WRAM_BYTES);
        id = identity();
        assert(saturn_state_restore_ram(g_buf, len, &id, 0, 0,
                                        wram_stg, SATURN_STATE_WRAM_BYTES) ==
               SATURN_RESTORE_OK);
        for(i = 0; i < SATURN_STATE_WRAM_BYTES; ++i)
            assert(wram_stg[i] == ram_pattern(i));

        /* Happy paths mib=1 and mib=4: both regions byte-exact. */
        {
            const uint32_t mibs[2] = {1u, 4u};
            unsigned m;
            for(m = 0; m < 2u; ++m) {
                g_cart_mib = mibs[m];
                len = build_capture(virtual_fields, 0x53435350u);
                memset(cram_stg, 0xc3u, SATURN_STATE_MIB * 4u);
                memset(wram_stg, 0xe7u, SATURN_STATE_WRAM_BYTES);
                id = identity();
                assert(saturn_state_restore_ram(
                           g_buf, len, &id, cram_stg,
                           (size_t)mibs[m] * SATURN_STATE_MIB,
                           wram_stg, SATURN_STATE_WRAM_BYTES) ==
                       SATURN_RESTORE_OK);
                for(i = 0; i < (size_t)mibs[m] * SATURN_STATE_MIB; ++i)
                    assert(cram_stg[i] == ram_pattern(i));
                for(i = 0; i < SATURN_STATE_WRAM_BYTES; ++i)
                    assert(wram_stg[i] == ram_pattern(i));
            }
        }

        /* Identity mismatch (capture mib=1, caller claims 0): IDENTITY,
         * staging untouched. */
        g_cart_mib = 1u;
        len = build_capture(virtual_fields, 0x53435350u);
        memset(cram_stg, 0xc3u, SATURN_STATE_MIB);
        memset(wram_stg, 0xe7u, SATURN_STATE_WRAM_BYTES);
        id = identity();
        id.cart_ram_mib = 0u;
        assert(saturn_state_restore_ram(g_buf, len, &id, cram_stg,
                                        SATURN_STATE_MIB, wram_stg,
                                        SATURN_STATE_WRAM_BYTES) ==
               SATURN_RESTORE_IDENTITY);
        for(i = 0; i < SATURN_STATE_MIB; ++i)
            assert(cram_stg[i] == 0xc3u);
        for(i = 0; i < SATURN_STATE_WRAM_BYTES; ++i)
            assert(wram_stg[i] == 0xe7u);

        /* Truncated WRAM (last byte missing): ENVELOPE, staging untouched. */
        g_cart_mib = 0u;
        len = build_capture(virtual_fields, 0x53435350u);
        memset(wram_stg, 0xe7u, SATURN_STATE_WRAM_BYTES);
        id = identity();
        assert(saturn_state_restore_ram(g_buf, len - 1u, &id, 0, 0,
                                        wram_stg, SATURN_STATE_WRAM_BYTES) ==
               SATURN_RESTORE_ENVELOPE);
        for(i = 0; i < SATURN_STATE_WRAM_BYTES; ++i)
            assert(wram_stg[i] == 0xe7u);

        /* IDNT cart flag patched to 1 while CRAM still says mib=0:
         * envelope cross-check fails -> ENVELOPE, staging untouched. */
        len = build_capture(virtual_fields, 0x53435350u);
        g_buf[16u + 12u + 5u] = 1u; /* first chunk payload, flag index 1 */
        memset(wram_stg, 0xe7u, SATURN_STATE_WRAM_BYTES);
        id = identity();
        assert(saturn_state_restore_ram(g_buf, len, &id, 0, 0,
                                        wram_stg, SATURN_STATE_WRAM_BYTES) ==
               SATURN_RESTORE_ENVELOPE);
        for(i = 0; i < SATURN_STATE_WRAM_BYTES; ++i)
            assert(wram_stg[i] == 0xe7u);

        /* Undersized destinations: ARGUMENT, staging untouched. */
        g_cart_mib = 1u;
        len = build_capture(virtual_fields, 0x53435350u);
        memset(cram_stg, 0xc3u, SATURN_STATE_MIB);
        memset(wram_stg, 0xe7u, SATURN_STATE_WRAM_BYTES);
        id = identity();
        assert(saturn_state_restore_ram(g_buf, len, &id, cram_stg,
                                        SATURN_STATE_MIB - 1u, wram_stg,
                                        SATURN_STATE_WRAM_BYTES) ==
               SATURN_RESTORE_ARGUMENT);
        assert(saturn_state_restore_ram(g_buf, len, &id, cram_stg,
                                        SATURN_STATE_MIB, wram_stg,
                                        SATURN_STATE_WRAM_BYTES - 1u) ==
               SATURN_RESTORE_ARGUMENT);
        assert(saturn_state_restore_ram(0, len, &id, cram_stg,
                                        SATURN_STATE_MIB, wram_stg,
                                        SATURN_STATE_WRAM_BYTES) ==
               SATURN_RESTORE_ARGUMENT);
        for(i = 0; i < SATURN_STATE_MIB; ++i)
            assert(cram_stg[i] == 0xc3u);
        for(i = 0; i < SATURN_STATE_WRAM_BYTES; ++i)
            assert(wram_stg[i] == 0xe7u);

        free(cram_stg);
        free(wram_stg);
    }
    g_cart_mib = 0u;

    /* ---- Block 6: saturn_state_stage_upstream ----
     * Chunk offsets with CART payload 4 (the genuine upstream size):
     * header 16, IDNT hdr@16 +24 -> CART hdr@52 +4 -> CS2 hdr@68. */
    {
        struct saturn_state_restore_identity id;
        uint8_t *stage = malloc(256u);
        size_t len, staged_len, src, dst;
        unsigned i;
        assert(stage);
        g_cart_payload_len = 4u;
        len = build_capture(virtual_fields, 0x53435350u);
        assert(memcmp(g_buf + 52u, "CART", 4) == 0);
        assert(rd32l(g_buf + 52u + 8u) == 4u);
        assert(memcmp(g_buf + 68u, "CS2 ", 4) == 0);

        /* Size query: NULL buffer with capacity 0 reports the exact
         * total (CART 12+4 plus eight chunks of 12+8). */
        id = identity();
        staged_len = 0;
        assert(saturn_state_stage_upstream(g_buf, len, &id, 0, 0,
                                           &staged_len) == SATURN_RESTORE_OK);
        assert(staged_len == 16u + 8u * 20u);

        /* Happy path: all nine upstream chunks copied verbatim and in
         * capture order; the sentinel tail past staged_len untouched. */
        memset(stage, 0x5au, 256u);
        assert(saturn_state_stage_upstream(g_buf, len, &id, stage,
                                           256u, &staged_len) ==
               SATURN_RESTORE_OK);
        assert(staged_len == 176u);
        src = 52u; dst = 0;
        for(i = 0; i < 9u; ++i) {
            uint32_t plen = rd32l(g_buf + src + 8u);
            assert(memcmp(stage + dst, g_buf + src, 12u + plen) == 0);
            src += 12u + (size_t)plen;
            dst += 12u + (size_t)plen;
        }
        assert(dst == staged_len);
        for(i = staged_len; i < 256u; ++i)
            assert(stage[i] == 0x5au);

        /* Undersized destination: ARGUMENT, buffer untouched. */
        memset(stage, 0x5au, 256u);
        assert(saturn_state_stage_upstream(g_buf, len, &id, stage,
                                           staged_len - 1u, &staged_len) ==
               SATURN_RESTORE_ARGUMENT);
        for(i = 0; i < 256u; ++i)
            assert(stage[i] == 0x5au);

        /* NULL buffer with nonzero capacity is not a query. */
        assert(saturn_state_stage_upstream(g_buf, len, &id, 0, 16u,
                                           &staged_len) ==
               SATURN_RESTORE_ARGUMENT);
        /* NULL arguments rejected. */
        assert(saturn_state_stage_upstream(0, len, &id, stage, 256u,
                                           &staged_len) ==
               SATURN_RESTORE_ARGUMENT);
        assert(saturn_state_stage_upstream(g_buf, len, &id, stage, 256u,
                                           0) == SATURN_RESTORE_ARGUMENT);

        /* Identity mismatch (media flag): IDENTITY, buffer untouched. */
        memset(stage, 0x5au, 256u);
        id = identity();
        id.media_present = 0u;
        assert(saturn_state_stage_upstream(g_buf, len, &id, stage,
                                           256u, &staged_len) ==
               SATURN_RESTORE_IDENTITY);
        for(i = 0; i < 256u; ++i)
            assert(stage[i] == 0x5au);

        /* Non-genuine CART payload (8 bytes, dummy fixture default):
         * the envelope accepts it, the upstream preflight must not. */
        g_cart_payload_len = 8u;
        len = build_capture(virtual_fields, 0x53435350u);
        memset(stage, 0x5au, 256u);
        id = identity();
        assert(saturn_state_stage_upstream(g_buf, len, &id, stage,
                                           256u, &staged_len) ==
               SATURN_RESTORE_ENVELOPE);
        for(i = 0; i < 256u; ++i)
            assert(stage[i] == 0x5au);

        /* Non-empty floor: shrink CS2 payload to 2 bytes by shifting the
         * rest of the capture left. Envelope walk stays structurally
         * valid, so rejection must come from the upstream preflight. */
        g_cart_payload_len = 4u;
        len = build_capture(virtual_fields, 0x53435350u);
        assert(memcmp(g_buf + 68u, "CS2 ", 4) == 0);
        le32(g_buf + 68u + 8u, 2u);
        memmove(g_buf + 82u, g_buf + 88u, len - 88u);
        len -= 6u;
        memset(stage, 0x5au, 256u);
        assert(saturn_state_stage_upstream(g_buf, len, &id, stage,
                                           256u, &staged_len) ==
               SATURN_RESTORE_ENVELOPE);
        for(i = 0; i < 256u; ++i)
            assert(stage[i] == 0x5au);

        free(stage);
    }
    g_cart_payload_len = 8u;

    free(g_buf);
    return 0;
}
