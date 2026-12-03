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
     s.xa_left || s.xa.nsamples || s.XARepeat || s.cdda_left > sizeof(s.xa.pcm) / 4) return -1;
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
/* A supported native checkpoint has no prior XA history. Cold sessions and
 * restores of those checkpoints must reset this otherwise process-global
 * resampler, including when rewinding a machine that has since played XA. */
void pcsx_backend_SPUxa_reset(void)
{
 gauss_ptr = 0;
 memset(gauss_window, 0, sizeof(gauss_window));
}
'''
out.with_name("spu_native.c").write_text("/* Native XA-history reset; pinned mixer retained. */\n" + core)
print("Pinned SPU state layout retained; native typed preflight and exact cycle/terminal-cursor restore exposed")
