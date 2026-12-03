#!/usr/bin/env python3
"""Validate the real pinned dfSound state layout before native restore."""
import hashlib
import json
from pathlib import Path
import sys

src, out = map(Path, sys.argv[1:])
text = src.read_text()
manifest = json.loads(Path(__file__).with_name("upstream.json").read_text())
if hashlib.sha256((text.rstrip() + "\n").encode()).hexdigest() != manifest["files"]["plugins/dfsound/freeze.c"]:
    raise SystemExit("Refusing to adapt an unpinned SPU freeze implementation")
core = src.with_name("spu.c").read_text()
if hashlib.sha256((core.rstrip() + "\n").encode()).hexdigest() != manifest["files"]["plugins/dfsound/spu.c"]:
    raise SystemExit("Refusing to adapt an unpinned SPU mixer")

# Native states preserve the actual cycle even at wrap, and the legal terminal
# ADPCM cursor in the owned arena's end/mute guard instead of folding it to 0.
old = "spu.cycles_played = pFO->cycles_played ? pFO->cycles_played : cycles;"
if text.count(old) != 1:
    raise SystemExit("SPU saved-cycle anchor changed")
text = text.replace(old, "spu.cycles_played = pFO->cycles_played;")
old = "   spu.s_chan[i].pCurr+=(uintptr_t)spu.spuMemC;"
if text.count(old) != 1:
    raise SystemExit("SPU terminal-cursor anchor changed")
text = text.replace(old, old + """
   if (pFO->s_chan[i].iCurr == 0x80000 ||
       (pFO->s_chan[i].iCurr == 0x80010 && (((pFO->s_chan[i].bIgnoreLoop >> 1) ^ 2) & 1)))
     spu.s_chan[i].pCurr = spu.spuMemC + pFO->s_chan[i].iCurr;""")

# Native mode 3 saves voices/registers without dereferencing the last caller's
# XA decoder or serializing the legacy truncated/re-fed queue representation.
# Its complete physical FIFOs and interpolation history are separate fields.
for old, new in (
    ("   if (ulFreezeMode == 1)\n", "   if (ulFreezeMode != 2)\n"),
    ("   if(spu.xapGlobal && spu.XAPlay!=spu.XAFeed)",
     "   if (ulFreezeMode == 3)\n    memset(&pFO->xa, 0, sizeof(pFO->xa));\n   else if(spu.xapGlobal && spu.XAPlay!=spu.XAFeed)"),
):
    if text.count(old) != 1:
        raise SystemExit("SPU native queue capture anchor changed")
    text = text.replace(old, new)

# Tests inspect the exact private structs, extracted from this pinned unit.
# No alternate audio engine or test-only runtime provider is introduced.
first = text.index("typedef struct\n{")
last = text.index("static void LoadStateV5")
layout = text[first:last]
out.with_name("spu_state_layout.h").write_text(
    '#ifndef PICO_SPU_STATE_LAYOUT_H\n#define PICO_SPU_STATE_LAYOUT_H\n'
    '#include "psemu_plugin_defs.h"\n#include "plugins/dfsound/externals.h"\n' + layout + '\n#endif\n')
text += '''
/* Native type-aware inspection; no live-engine access or state mutation. */
size_t pcsx_backend_SPUextra_bytes(void) { return sizeof(SPUOSSFreeze_t); }
static int native_bool(int n) { return (unsigned)n <= 1; }
int pcsx_backend_SPUcheck(const SPUFreeze_t *h, const void *extra, size_t bytes, uint32_t cycle)
{
 SPUOSSFreeze_t s;
 unsigned i;
 unsigned short irq;
 if (!h || !extra || bytes != sizeof(s) ||
     memcmp(h->PluginName, "PBOSS\\0\\0", 8) || h->PluginVersion != 5 ||
     h->Size != sizeof(*h) + 0x80000u + sizeof(s)) return -1;
 memcpy(&s, extra, sizeof(s));
 memcpy(&irq, h->SPUPorts + 0x1a4, sizeof(irq));
 if (s.spuIrq != irq || s.pSpuIrq != ((unsigned)irq << 3 & ~15u) ||
     (s.spuAddr != 0xbaadf00du && (!s.spuAddr || s.spuAddr > 0x7fffeu || (s.spuAddr & 1))) ||
     s.decode_pos >= 512 || s.rvb_cur >= 0x40000u ||
     (s.decode_dirty_ch & ~0xffffffu) || s.interpolation < -1 || s.interpolation > 3 ||
     (int32_t)(cycle - s.cycles_played) < -1536 || (int32_t)(cycle - s.cycles_played) > 1535 ||
     s.xa_left || s.cdda_left || s.XARepeat > 3) return -1;
 /* The legacy packet field is canonical zero; never replay/resample it. */
 for (i = 0; i < sizeof(s.xa); i++) if (((const unsigned char *)&s.xa)[i]) return -1;
 for (i = 0; i < MAXCHAN; i++) {
  const SPUCHAN_orig *c = &s.s_chan[i];
  const ADSRInfoEx_orig *a = &c->ADSRX;
  if ((unsigned)c->iSBPos >= 28 || (unsigned)c->spos >= 28u * 65536u ||
      (c->bOn && !c->bNew && (unsigned)c->spos >= 65536u) ||
      (unsigned)c->sinc > 0x3fff0u || (unsigned)c->iRawPitch > 0x3fffu ||
      (unsigned)c->iStart > 0x7fff0u || (c->iStart & 15) ||
      (unsigned)c->iCurr > 0x80010u || (c->iCurr & 15) ||
      (c->iCurr == 0x80010 && !(((c->bIgnoreLoop >> 1) ^ 2) & 1)) ||
      (unsigned)c->iLoop > 0x7fff0u || (c->iLoop & 15) ||
      !native_bool(c->bNew) || !native_bool(c->bOn) || !native_bool(c->bStop) ||
      !native_bool(c->bReverb) || !native_bool(c->bRVBActive) || !native_bool(c->bNoise) ||
      (unsigned)c->bFMod > 2 || (unsigned)c->bIgnoreLoop > 14 || (c->bIgnoreLoop & 1) ||
      (unsigned)c->iLeftVolume > 0x3fff || (unsigned)c->iRightVolume > 0x3fff ||
      c->SB[63] != SB_FORMAT_MAGIC || (unsigned)a->State > ADSR_RELEASE ||
      !native_bool(a->AttackModeExp) || !native_bool(a->SustainModeExp) ||
      !native_bool(a->SustainIncrease) || !native_bool(a->ReleaseModeExp) ||
      (unsigned)a->AttackRate > 127 || (unsigned)a->DecayRate > 15 ||
      (unsigned)a->SustainLevel > 15 || (unsigned)a->SustainRate > 127 ||
      (unsigned)a->ReleaseRate > 31 || (unsigned)a->StepCounter >= 32768 ||
      ((uint32_t)a->EnvelopeVol & 65535u) || (uint32_t)a->EnvelopeVol > 0x7fff0000u) return -1;
 }
 return 0;
}
'''
out.write_text("/* Native state validation; pinned mixer/freeze retained, see prepare_spu_state.py. */\n" + text)
core += '''
/* Cold open and typed native state own the actual process-global resampler. */
void pcsx_backend_SPUxa_reset(void)
{
 gauss_ptr = 0;
 memset(gauss_window, 0, sizeof(gauss_window));
}
int pcsx_backend_SPUxa_state(uint32_t *position, int32_t history[8], int restore)
{
 unsigned i;
 if (!position || !history || (unsigned)restore > 1) return -1;
 if (restore) {
  if (*position > 3) return -1;
  for (i = 0; i < 8; i++) if (history[i] < -32768 || history[i] > 32767) return -1;
  gauss_ptr = *position;
  for (i = 0; i < 8; i++) gauss_window[i] = history[i];
 } else {
  *position = gauss_ptr;
  for (i = 0; i < 8; i++) history[i] = gauss_window[i];
 }
 return 0;
}
'''
out.with_name("spu_native.c").write_text("/* Native XA-history persistence; pinned mixer retained. */\n" + core)
print("Pinned SPU state layout retained; native typed preflight and exact cycle/terminal-cursor restore exposed")
