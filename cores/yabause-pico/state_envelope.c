/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "state_envelope.h"
#include "rtc.h"

#define SATURN_STATE_HEADER_BYTES 16u
#define SATURN_STATE_CHUNK_HEADER_BYTES 12u
#define SATURN_STATE_MIB (UINT64_C(1) << 20)
#define SATURN_STATE_WRAM_BYTES (0x10000u + 0x100000u * 2u)

/* Capture writes native u32/u64 fields (little-endian on ARM32 and the
 * host); read them back explicitly so a foreign byte order is rejected
 * by the range/order checks instead of being silently misread. */
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const uint8_t *p)
{
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}
static int name_is(const uint8_t *p, const char *want)
{
    unsigned i;
    for(i = 0; i < 4; ++i)
        if(p[i] != (uint8_t)want[i]) return 0;
    return 1;
}
/* Header magic is 8 bytes: a SATCAP03 capture must not pass merely
 * because it shares the first four bytes. */
static int magic_is(const uint8_t *p)
{
    static const char want[8] = { 'S', 'A', 'T', 'C', 'A', 'P', '0', '4' };
    unsigned i;
    for(i = 0; i < 8u; ++i)
        if(p[i] != (uint8_t)want[i]) return 0;
    return 1;
}

/* Chunk sequence exactly as saturn_engine_capture writes it, with the
 * header version pinned from MemStateWriteHeader in the prepared upstream
 * tree at pin 8926b0c6c347f8c5c755911ddb0ac695420ffbf8. */
struct expected_chunk { const char name[4]; uint32_t version; int owned; };
static const struct expected_chunk sequence[] = {
    {{"IDNT"}, 1u, 1},
    {{"CART"}, 1u, 0},
    {{"CS2 "}, 2u, 0},
    {{"MSH2"}, 1u, 0},
    {{"SSH2"}, 1u, 0},
    {{"SCSP"}, 2u, 0},
    {{"SCU "}, 1u, 0},
    {{"SMPC"}, 3u, 0},
    {{"VDP1"}, 1u, 0},
    {{"VDP2"}, 1u, 0},
    {{"CRAM"}, 1u, 1},
    {{"ORTC"}, 1u, 1},
    {{"OTIM"}, 1u, 1},
    {{"ONOI"}, 1u, 1},
    {{"OPAD"}, 1u, 1},
    {{"WRAM"}, 1u, 1},
};

/* IDNT payload: u32 build_id, u8 pal, u8 cart_ram_mib, u8 media_present,
 * u8 bios_present, u64 noise_seed (offset 8), u64 media_fingerprint
 * (offset 16); exactly 24 bytes. */
static int validate_idnt(const uint8_t *p, uint32_t size,
                         struct saturn_state_envelope *tmp)
{
    if(size != 24u) return SATURN_ENVELOPE_OWNED;
    if(rd32(p) == 0u || p[4] > 1u ||
       (p[5] != 0u && p[5] != 1u && p[5] != 4u) ||
       p[6] > 1u || p[7] > 1u)
        return SATURN_ENVELOPE_OWNED;
    if(!p[6] && rd64(p + 16) != 0u) return SATURN_ENVELOPE_OWNED;
    tmp->build_id = rd32(p);
    tmp->pal = p[4];
    tmp->idnt_cart_mib = p[5];
    tmp->media_present = p[6];
    tmp->bios_present = p[7];
    tmp->noise_seed = rd64(p + 8);
    tmp->media_fingerprint = rd64(p + 16);
    return SATURN_ENVELOPE_OK;
}
static int validate_cram(const uint8_t *p, uint32_t size,
                         struct saturn_state_envelope *tmp)
{
    uint32_t mib, ram_bytes;
    if(size < 8) return SATURN_ENVELOPE_OWNED;
    mib = rd32(p); ram_bytes = rd32(p + 4);
    if(mib != 0u && mib != 1u && mib != 4u) return SATURN_ENVELOPE_OWNED;
    /* IDNT precedes CRAM in the sequence, so its cart size is known. */
    if(mib != tmp->idnt_cart_mib) return SATURN_ENVELOPE_OWNED;
    if((uint64_t)ram_bytes != (uint64_t)mib * SATURN_STATE_MIB)
        return SATURN_ENVELOPE_OWNED;
    if((uint64_t)size != 8u + (uint64_t)ram_bytes) return SATURN_ENVELOPE_OWNED;
    tmp->cram_mib = mib;
    return SATURN_ENVELOPE_OK;
}
static int validate_ortc(const uint8_t *p, uint32_t size)
{
    if(size != 12u) return SATURN_ENVELOPE_OWNED;
    if(rd64(p) > SATURN_RTC_MAX || rd32(p + 8) >= 60000u)
        return SATURN_ENVELOPE_OWNED;
    return SATURN_ENVELOPE_OK;
}
static int validate_otim(const uint8_t *p, uint32_t size)
{
    if(size != 20u) return SATURN_ENVELOPE_OWNED; /* u64 ticks + 3 x u32 */
    if(rd32(p + 8) >= 3u || rd32(p + 12) > 1u || rd32(p + 16) > 1u)
        return SATURN_ENVELOPE_OWNED;
    /* Capture invariant: sampled is only set by the external sampler. */
    if(rd32(p + 12) && !rd32(p + 16)) return SATURN_ENVELOPE_OWNED;
    return SATURN_ENVELOPE_OK;
}
static int validate_onoi(const uint8_t *p, uint32_t size)
{
    /* Zero freezes xorshift32 and is never produced by a live service. */
    if(size != 4u || rd32(p) == 0u) return SATURN_ENVELOPE_OWNED;
    return SATURN_ENVELOPE_OK;
}
static int validate_opad(const uint8_t *p, uint32_t size)
{
    unsigned port;
    if(size != 4u + 2u * (4u + 4u + 256u)) return SATURN_ENVELOPE_OWNED;
    if(rd32(p) > 3u) return SATURN_ENVELOPE_OWNED; /* engine.c: pad_ports<=3 */
    for(port = 0; port < 2; ++port) {
        const uint8_t *q = p + 4u + port * (4u + 4u + 256u);
        uint32_t offset = rd32(q), span = rd32(q + 4);
        if(offset > 256u || span > 256u || offset + span > 256u)
            return SATURN_ENVELOPE_OWNED;
    }
    return SATURN_ENVELOPE_OK;
}
static int validate_wram(const uint8_t *p, uint32_t size)
{
    (void)p;
    return size == SATURN_STATE_WRAM_BYTES ? SATURN_ENVELOPE_OK
                                           : SATURN_ENVELOPE_OWNED;
}

int saturn_state_envelope_validate(const uint8_t *data, size_t size,
                                   struct saturn_state_envelope *out)
{
    struct saturn_state_envelope tmp = {0};
    size_t pos;
    unsigned idx;

    if(!data) return SATURN_ENVELOPE_ARGUMENT;
    if(size < SATURN_STATE_HEADER_BYTES) return SATURN_ENVELOPE_TRUNCATED;
    if(!magic_is(data)) return SATURN_ENVELOPE_HEADER;
    if(rd32(data + 8) != 4u) return SATURN_ENVELOPE_HEADER;
    if(rd32(data + 12) != sizeof(void *) * 8u) return SATURN_ENVELOPE_HEADER;
    tmp.version = rd32(data + 8);
    tmp.pointer_bits = rd32(data + 12);

    pos = SATURN_STATE_HEADER_BYTES;
    for(idx = 0; idx < sizeof(sequence) / sizeof(sequence[0]); ++idx) {
        const struct expected_chunk *want = &sequence[idx];
        uint32_t version, chunk_size;
        const uint8_t *payload;
        int rc;

        if(size - pos < SATURN_STATE_CHUNK_HEADER_BYTES)
            return SATURN_ENVELOPE_TRUNCATED;
        if(!name_is(data + pos, want->name) ||
           rd32(data + pos + 4) != want->version)
            return SATURN_ENVELOPE_CHUNK;
        version = rd32(data + pos + 4);
        chunk_size = rd32(data + pos + 8);
        (void)version;
        if((size_t)chunk_size > size - pos - SATURN_STATE_CHUNK_HEADER_BYTES)
            return SATURN_ENVELOPE_TRUNCATED;
        payload = data + pos + SATURN_STATE_CHUNK_HEADER_BYTES;
        rc = SATURN_ENVELOPE_OK;
        if(want->owned) {
            if(name_is(data + pos, "IDNT")) {
                tmp.idnt_offset = (size_t)(payload - data);
                rc = validate_idnt(payload, chunk_size, &tmp);
            } else if(name_is(data + pos, "CRAM")) rc = validate_cram(payload, chunk_size, &tmp);
            else if(name_is(data + pos, "ORTC")) {
                tmp.ortc_offset = (size_t)(payload - data);
                rc = validate_ortc(payload, chunk_size);
            } else if(name_is(data + pos, "OTIM")) {
                tmp.otim_offset = (size_t)(payload - data);
                rc = validate_otim(payload, chunk_size);
            } else if(name_is(data + pos, "ONOI")) {
                tmp.onoi_offset = (size_t)(payload - data);
                rc = validate_onoi(payload, chunk_size);
            } else if(name_is(data + pos, "OPAD")) {
                tmp.opad_offset = (size_t)(payload - data);
                rc = validate_opad(payload, chunk_size);
            } else if(name_is(data + pos, "WRAM")) {
                tmp.wram_offset = (size_t)(payload - data);
                rc = validate_wram(payload, chunk_size);
            }
            if(rc != SATURN_ENVELOPE_OK) return rc;
        }
        pos += SATURN_STATE_CHUNK_HEADER_BYTES + (size_t)chunk_size;
    }
    /* A complete capture ends exactly after WRAM; trailing bytes are not a
     * partial next state and must never be ignored. */
    if(pos != size) return SATURN_ENVELOPE_TRUNCATED;
    if(out) *out = tmp;
    return SATURN_ENVELOPE_OK;
}
