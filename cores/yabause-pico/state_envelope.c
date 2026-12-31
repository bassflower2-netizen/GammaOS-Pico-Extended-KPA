/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "state_envelope.h"
#include "state_crc.h"
#include "rtc.h"
#include "lk_api.h"

#define SATURN_STATE_HEADER_BYTES 16u
#define SATURN_STATE_CHUNK_HEADER_BYTES 12u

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
    {{"MSH2"}, 2u, 0},
    {{"SSH2"}, 2u, 0},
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
    {{"OSYS"}, 2u, 1},
    {{"OVID"}, 2u, 1},
    {{"OTIT"}, 1u, 1},
    {{"OAUD"}, 1u, 1},
    {{"OM68"}, 1u, 1},
    {{"OCD2"}, 2u, 1},
    {{"ODSP"}, 1u, 1},
    {{"WRAM"}, 1u, 1},
    {{"ICRC"}, 1u, 1},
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
static int validate_system(const uint8_t *p, uint32_t size,
                           struct saturn_state_envelope *env)
{
    uint32_t *s=env->system;
    if(size!=SATURN_SYSTEM_WORDS*4u)return SATURN_ENVELOPE_OWNED;
    for(unsigned i=0;i<SATURN_SYSTEM_WORDS;i++)s[i]=rd32(p+i*4u);
    /* Pin 8926b0c: 20 fractional bits, SH-2 consumes pairs of cycles.
     * VDP2 TVMD selects one of four VBlank lines. */
    if(s[SYS_BOOTSTRAP]>1u || s[SYS_CLOCK]>1u ||
       s[SYS_SH2_FRAC]>0x1fffffu || s[SYS_USEC_FRAC]>0xfffffu ||
       s[SYS_VBLANK]<225u || s[SYS_VBLANK]>273u || (s[SYS_VBLANK]-225u)%16u ||
       s[SYS_MEDIA_MEASURED]>env->media_present || s[SYS_DRIVE]>(env->media_present?3u:0u) ||
       s[SYS_CENTICYCLES]>=100u || s[SYS_SCSP_LINE]>=(env->pal?313u:263u) ||
       s[SYS_SCSP_FRAC]>0xffffu || s[SYS_CD_CYCLES]>=50000u ||
       (s[SYS_CD_PARTITION]!=255u && s[SYS_CD_PARTITION]>=24u) ||
       (!env->bios_present && (s[SYS_BIOS_LO] || s[SYS_BIOS_HI])))
        return SATURN_ENVELOPE_OWNED;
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

    if(!data || size>SATURN_LK_CAPTURE_MAX || size>UINTPTR_MAX-(uintptr_t)data) return SATURN_ENVELOPE_ARGUMENT;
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
        if((size_t)chunk_size > size - pos - SATURN_STATE_CHUNK_HEADER_BYTES)
            return SATURN_ENVELOPE_TRUNCATED;
        payload = data + pos + SATURN_STATE_CHUNK_HEADER_BYTES;
        rc = SATURN_ENVELOPE_OK;
        if(!want->owned) {
            /* The nine consecutive Yabause chunks follow IDNT. */
            if(!idx || idx>SATURN_STATE_CORE_CHUNKS)return SATURN_ENVELOPE_CHUNK;
            tmp.core[idx-1u]=(struct saturn_core_chunk){
                (size_t)(payload-data),version,chunk_size};
        } else {
            if(name_is(data + pos, "IDNT")) {
                tmp.idnt_offset = (size_t)(payload - data);
                rc = validate_idnt(payload, chunk_size, &tmp);
            } else if(name_is(data + pos, "CRAM")) {
                tmp.cram_offset = (size_t)(payload - data);
                rc = validate_cram(payload, chunk_size, &tmp);
            }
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
            } else if(name_is(data + pos, "OSYS")) {
                rc = validate_system(payload, chunk_size, &tmp);
            } else if(name_is(data + pos, "OVID")) {
                /* Five words, VDP1 banks, VDP2 line and scroll tables,
                 * then the retained output. Core checks exact table sizes. */
                if(chunk_size<SATURN_VIDEO_MIN_BYTES || chunk_size>0x200000u)
                    return SATURN_ENVELOPE_OWNED;
                uint32_t mode=rd32(payload+16);
                if(mode>7u || (mode&3u)==2u)return SATURN_ENVELOPE_OWNED;
                for(unsigned j=0;j<4;j++)if(rd32(payload+4u*j)>1u)
                    return SATURN_ENVELOPE_OWNED;
                tmp.video=(struct saturn_core_chunk){(size_t)(payload-data),version,chunk_size};
            } else if(name_is(data + pos, "OTIT")) {
                if(chunk_size<SATURN_TITAN_FIXED_BYTES || chunk_size>SATURN_TITAN_MAX_BYTES)
                    return SATURN_ENVELOPE_OWNED;
                uint32_t mode=rd32(payload),blend=rd32(payload+4),mask=rd32(payload+8);
                if((mode&~0xf3u) || (mode&0x30u)==0x30u ||
                   ((mode&0xc0u)!=0 && (mode&0xc0u)!=0xc0u) || blend>3u || mask>63u)
                    return SATURN_ENVELOPE_OWNED;
                static const unsigned widths[]={320u,352u,640u,704u};
                unsigned layers=0;
                for(unsigned j=0;j<6;j++)layers+=(mask>>j)&1u;
                unsigned pixels=widths[mode&3u]*(224u+16u*((mode>>4)&3u));
                if(chunk_size!=SATURN_TITAN_FIXED_BYTES+layers*pixels*5u)
                    return SATURN_ENVELOPE_OWNED;
                /* Two shadow bits encode none/normal/MSB only. */
                for(size_t j=SATURN_TITAN_FIXED_BYTES+4u;j<chunk_size;j+=5u)
                    if(((payload[j]>>5)&3u)==3u)return SATURN_ENVELOPE_OWNED;
                tmp.titan=(struct saturn_core_chunk){(size_t)(payload-data),version,chunk_size};
            } else if(name_is(data + pos, "OAUD")) {
                if(chunk_size<12u)return SATURN_ENVELOPE_OWNED;
                uint32_t cd=rd32(payload+4),pending=rd32(payload+8);
                if(rd32(payload)>65535u || cd>150u*2352u || (cd&3u) ||
                   pending>10u*(tmp.pal?882u:735u) || chunk_size!=12u+cd+8u*pending)
                    return SATURN_ENVELOPE_OWNED;
                tmp.audio=(struct saturn_core_chunk){(size_t)(payload-data),version,chunk_size};
            } else if(name_is(data + pos, "OM68")) {
                if(chunk_size!=SATURN_MUSASHI_WORDS*4u)return SATURN_ENVELOPE_OWNED;
                for(unsigned j=0;j<SATURN_MUSASHI_WORDS;j++)
                    tmp.musashi[j]=rd32(payload+4u*j);
                /* 68000 IR, IRQ level, cycle debt, STOP/HALT bits,
                 * instruction mode and reset/error mode. */
                const uint32_t *m=tmp.musashi;
                if(m[4]>65535u || (m[7]&~0x700u) || m[8]>65535u ||
                   m[9]>3u || (m[10]!=0 && m[10]!=8u) || m[11]>1u)
                    return SATURN_ENVELOPE_OWNED;
            } else if(name_is(data + pos, "OCD2")) {
                if(chunk_size!=SATURN_CD_AUX_BYTES || rd32(payload)>=1000000u ||
                   rd32(payload+4)>255u || rd32(payload+16)>256u ||
                   rd32(payload+20)>2448u || rd32(payload+SATURN_CD_AUX_BYTES-8u)>3u ||
                   rd32(payload+SATURN_CD_AUX_BYTES-4u)>2u)return SATURN_ENVELOPE_OWNED;
                for(unsigned j=0;j<5;j++)
                    if(payload[28+j]!=255u && payload[28+j]>=24u)
                        return SATURN_ENVELOPE_OWNED;
                tmp.cd_offset=(size_t)(payload-data);
            } else if(name_is(data + pos, "ODSP")) {
                if(chunk_size!=SATURN_DSP_BANK_BYTES)return SATURN_ENVELOPE_OWNED;
                /* The COEF port discards the low three bits on write. */
                for(unsigned j=0;j<64;j++)
                    if(payload[2*j+1]&0xe0u)return SATURN_ENVELOPE_OWNED;
                tmp.dsp_offset=(size_t)(payload-data);
            } else if(name_is(data + pos, "WRAM")) {
                tmp.wram_offset = (size_t)(payload - data);
                rc = validate_wram(payload, chunk_size);
            } else if(name_is(data + pos, "ICRC")) {
                if(chunk_size!=4u)return SATURN_ENVELOPE_CHUNK;
            }
            if(rc != SATURN_ENVELOPE_OK) return rc;
        }
        pos += SATURN_STATE_CHUNK_HEADER_BYTES + (size_t)chunk_size;
    }
    /* A complete capture ends exactly after ICRC; trailing bytes are not a
     * partial next state and must never be ignored. */
    if(pos != size) return SATURN_ENVELOPE_TRUNCATED;
    if(rd32(data+size-4u)!=saturn_state_crc32(data,size-4u))
        return SATURN_ENVELOPE_INTEGRITY;
    if(out) *out = tmp;
    return SATURN_ENVELOPE_OK;
}
