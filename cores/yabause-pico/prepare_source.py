"""Verify every tracked engine blob, copy a clean tree and apply port fixes."""
import hashlib
import json
from pathlib import Path
import shutil
import sys

here = Path(__file__).resolve().parent
manifest = json.loads((here / "upstream.json").read_text())
source, destination = (Path(p).resolve() for p in sys.argv[1:])
if destination.exists() or source == destination or source in destination.parents:
    raise SystemExit("source and fresh build destination must be separate")
for entry in manifest["files"]:
    path = source / entry["path"]
    if path.is_symlink() or not path.is_file():
        raise SystemExit(f"missing/nonregular pinned source: {entry['path']}")
    data = path.read_bytes()
    sha = hashlib.sha1(b"blob " + str(len(data)).encode() + b"\0" + data).hexdigest()
    mode = "100755" if path.stat().st_mode & 0o111 else "100644"
    if sha != entry["sha"] or mode != entry["mode"]:
        raise SystemExit(f"pinned source/mode mismatch: {entry['path']}")
for entry in manifest["files"]:
    target = destination / entry["path"]
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source / entry["path"], target)


def replace(path, old, new):
    file = destination / path
    text = file.read_bytes()
    if text.count(old) != 1:
        raise SystemExit(f"unexpected pinned patch boundary: {path}")
    file.write_bytes(text.replace(old, new))


# Embed the exact source pin without depending on build-directory Git state.
replace("yabause/src/libretro/Makefile",
        b'GIT_VERSION := " $(shell git rev-parse --short HEAD || echo unknown)"',
        b'GIT_VERSION := 8926b0c')
# Header-private helper must remain inline when embedded with strict warnings.
replace("yabause/src/sh2core.h", b"static void SH2BreakNow(SH2_struct *context)",
        b"static INLINE void SH2BreakNow(SH2_struct *context)")
# Upstream leaves Titan initialized across VIDSoft close. A reused lifetime
# arena then aliases those stale buffers with newly allocated devices.
replace("yabause/src/vidsoft.c", b"void VIDSoftDeInit(void)\n{\n",
        b"void VIDSoftDeInit(void)\n{\n   TitanDeInit();\n")
replace("yabause/src/titan/titan.c", b"""int TitanDeInit()
{
   int i;

   for(i = 0;i < 6;i++)
      free(tt_context.vdp2framebuffer[i]);

   for(i = 1;i < 4;i++)
      free(tt_context.linescreen[i]);

   return 0;
}
""", b"""int TitanDeInit()
{
   int i;
   for(i = 0;i < 6;i++) {
      free(tt_context.vdp2framebuffer[i]);
      tt_context.vdp2framebuffer[i] = NULL;
   }
   for(i = 1;i < 4;i++) {
      free(tt_context.linescreen[i]);
      tt_context.linescreen[i] = NULL;
   }
   free(tt_context.backscreen);
   tt_context.backscreen = NULL;
   tt_context.inited = 0;
   return 0;
}
""")
# Clear every renderer handle even when initialization stopped before assigning
# its replacement. Otherwise a retry can free another device's reused block.
# VDP1 latches geometry at draw start. Its registers can subsequently
# change, so restoring the latched mode must not reissue a draw or erase.
replace("yabause/src/vidsoft.c",
        b"vdp1frontframebuffer = vdp1framebuffer[1];",
        b"""vdp1frontframebuffer = vdp1framebuffer[1];
   vdp1width=512; vdp1height=256; vdp1pixelsize=2; vdp1interlace=1;""")
vidsoft_path = destination / "yabause/src/vidsoft.c"
vidsoft_path.write_bytes(vidsoft_path.read_bytes() + b"""
typedef char SaturnRequireRGB565[sizeof(pixel_t)==2?1:-1];
unsigned SaturnVdp1Mode(void)
{
   return (vdp1pixelsize==2?0u:(vdp1width==1024?1u:3u)) |
          (vdp1interlace==2?4u:0u);
}
void SaturnVdp1RestoreMode(unsigned mode)
{
   vdp1width=(mode&3u)==1u?1024:512;
   vdp1height=(mode&3u)==3u?512:256;
   vdp1pixelsize=(mode&1u)?1:2;
   vdp1interlace=(mode&4u)?2:1;
}
""")
replace("yabause/src/vidsoft.c", b"""   if (vdp1framebuffer[0])
      free(vdp1framebuffer[0]);

   if (vdp1framebuffer[1])
      free(vdp1framebuffer[1]);
""", b"""   if (vdp1framebuffer[0])
      free(vdp1framebuffer[0]);
   vdp1framebuffer[0] = NULL;
   if (vdp1framebuffer[1])
      free(vdp1framebuffer[1]);
   vdp1framebuffer[1] = NULL;
""")
replace("yabause/src/smpc.c", b"   SmpcRegsT = NULL;\r\n",
        b"   SmpcRegsT = NULL;\r\n   SmpcRegs = NULL;\r\n")
replace("yabause/src/scsp.c", b"  SoundRam = NULL;\r\n}\r\n",
        b"  SoundRam = NULL;\r\n  free(ScspInternalVars);\r\n  ScspInternalVars = NULL;\r\n}\r\n")
replace("yabause/src/yabause.c", b"   BupRam = NULL;\r\n\r\n   CartDeInit();",
        b"""   BupRam = NULL;
   if (SH1Rom) T2MemoryDeInit(SH1Rom);
   SH1Rom = NULL;
   if (SH1Dram) T2MemoryDeInit(SH1Dram);
   SH1Dram = NULL;
   if (SH1MpegRom) T2MemoryDeInit(SH1MpegRom);
   SH1MpegRom = NULL;

   CartDeInit();""".replace(b"\n", b"\r\n"))
replace("yabause/src/libretro/libretro.c", b"CDInterface *CDCoreList[] = {\n    &DummyCD,\n",
        b"extern CDInterface SaturnFatCD;\nCDInterface *CDCoreList[] = {\n    &DummyCD,\n    &SaturnFatCD,\n")
# A failed source read allocated a controller block before returning NULL.
# Return that block without publishing a partial partition or leaking capacity.
replace("yabause/src/cs2.c",
        b"     if (!Cs2Area->cdi->ReadSectorFAD(rufsFAD, Cs2Area->workblock.data))\r\n        return NULL;",
        b"""     if (!Cs2Area->cdi->ReadSectorFAD(rufsFAD, Cs2Area->workblock.data))
     {
        Cs2FreeBlock(rufspartition->block[rufspartition->numblocks]);
        rufspartition->block[rufspartition->numblocks] = NULL;
        rufspartition->blocknum[rufspartition->numblocks] = 0xFF;
        return NULL;
     }""".replace(b"\n", b"\r\n"))
# Parse fixed IP windows without native scanf or cross-field whitespace scans.
replace("yabause/src/cs2.c", b'#include "cs2.h"',
        b'#include "cs2.h"\nextern void SaturnOwnedIPToken(char *, size_t, const char *, size_t);')
for field, offset, span in [("itemnum", 0x20, 10), ("cdinfo", 0x38, 8),
                            ("region", 0x40, 16), ("peripheral", 0x50, 16)]:
    original = f'sscanf(buf+0x{offset:X}, "%s", cdip->{field});'.encode()
    replacement = f'SaturnOwnedIPToken(cdip->{field}, sizeof cdip->{field}, buf+0x{offset:X}, {span});'.encode()
    replace("yabause/src/cs2.c", original, replacement)
# This drive knows each track's declared type; valid PCM can start with the CD
# sync pattern too. Preserve legacy detection only for other CD interfaces.
replace("yabause/src/cs2.c", b"extern CDInterface *CDCoreList[];\r\n",
        b"extern CDInterface *CDCoreList[];\r\nextern CDInterface SaturnFatCD;\r\nextern int SaturnFatCDIsAudio(u32 fad);\r\n")
replace("yabause/src/cs2.c",
        b"     if (memcmp(syncheader, Cs2Area->workblock.data, 12) != 0) isaudio = 1;",
        b"     if (Cs2Area->cdi == &SaturnFatCD) isaudio = SaturnFatCDIsAudio(rfsFAD);\r\n     else if (memcmp(syncheader, Cs2Area->workblock.data, 12) != 0) isaudio = 1;")
# Old SCSP kept pending CDDA samples across machine resets and arena reuse.
replace("yabause/src/scsp.c", b"ScspReset (void)\r\n{\r\n  scsp_reset();\r\n}",
        b"ScspReset (void)\r\n{\r\n  scsp_reset();\r\n  cdda_next_in = 0;\r\n  cdda_out_left = 0;\r\n  memset(cddabuf.data, 0, sizeof(cddabuf.data));\r\n}")
replace("yabause/src/memory.c",
        b"int LoadBios(const char *filename)\n{\n   return T123Load(BiosRom, 0x80000, 2, filename);\n}",
        b"extern int SaturnOwnedBiosLoad(const char *, void *, u32);\nint LoadBios(const char *filename)\n{\n   return SaturnOwnedBiosLoad(filename, BiosRom, 0x80000);\n}")
# Route the selected SMPC clock through owned UTC/frame state. No native time_t
# conversion or local timezone participates in the emulated RTC.
replace("yabause/src/smpc.c",
        b"   SmpcInternalVars->basetime = basetime ? basetime : time(NULL);",
        b"   SmpcInternalVars->basetime = basetime;")
replace("yabause/src/smpc.c",
        b"   struct tm times;\r\n   u8 year[4];\r\n   time_t tmp;",
        b"   u8 year[4];\r\n   extern void SaturnOwnedRtc(unsigned char *);")
replace("yabause/src/smpc.c", b'   // write time data in OREG1-7\r\n   if (SmpcInternalVars->clocksync) {\r\n      tmp = SmpcInternalVars->basetime + ((u64)framecounter * 1001 / 60000);\r\n   } else {\r\n      tmp = time(NULL);\r\n   }\r\n#ifdef WIN32\r\n   memcpy(&times, localtime(&tmp), sizeof(times));\r\n#elif defined(_arch_dreamcast) || defined(PSP)\r\n   internal_localtime_r(&tmp, &times);\r\n#else\r\n   localtime_r(&tmp, &times);\r\n#endif\r\n   year[0] = (1900 + times.tm_year) / 1000;\r\n   year[1] = ((1900 + times.tm_year) % 1000) / 100;\r\n   year[2] = (((1900 + times.tm_year) % 1000) % 100) / 10;\r\n   year[3] = (((1900 + times.tm_year) % 1000) % 100) % 10;\r\n   SmpcRegs->OREG[1] = (year[0] << 4) | year[1];\r\n   SmpcRegs->OREG[2] = (year[2] << 4) | year[3];\r\n   SmpcRegs->OREG[3] = (times.tm_wday << 4) | (times.tm_mon + 1);\r\n   SmpcRegs->OREG[4] = ((times.tm_mday / 10) << 4) | (times.tm_mday % 10);\r\n   SmpcRegs->OREG[5] = ((times.tm_hour / 10) << 4) | (times.tm_hour % 10);\r\n   SmpcRegs->OREG[6] = ((times.tm_min / 10) << 4) | (times.tm_min % 10);\r\n   SmpcRegs->OREG[7] = ((times.tm_sec / 10) << 4) | (times.tm_sec % 10);\r\n', b"   SaturnOwnedRtc(&SmpcRegs->OREG[1]);\r\n")
# The native scheduler consumes a guarded entry snapshot in microseconds.
replace("yabause/src/yabause.c", b'u64 YabauseGetTicks(void) {\r\n#ifdef WIN32\r\n   u64 ticks;\r\n   QueryPerformanceCounter((LARGE_INTEGER *)&ticks);\r\n   return ticks;\r\n#elif defined(_arch_dreamcast)\r\n   return (u64) timer_ms_gettime64();\r\n#elif defined(GEKKO)  \r\n   return gettime();\r\n#elif defined(PSP)\r\n   return sceKernelGetSystemTimeWide();\r\n#elif defined(HAVE_GETTIMEOFDAY)\r\n   struct timeval tv;\r\n   gettimeofday(&tv, NULL);\r\n   return (u64)tv.tv_sec * 1000000 + tv.tv_usec;\r\n#elif defined(HAVE_LIBSDL)\r\n   return (u64)SDL_GetTicks();\r\n#endif\r\n}\r\n',
        b"extern u64 SaturnOwnedTicks(void);\r\nu64 YabauseGetTicks(void) { return SaturnOwnedTicks(); }\r\n")
replace("yabause/src/yabause.c", b'#ifdef WIN32\r\n   QueryPerformanceFrequency((LARGE_INTEGER *)&yabsys.tickfreq);\r\n#elif defined(_arch_dreamcast)\r\n   yabsys.tickfreq = 1000;\r\n#elif defined(GEKKO)\r\n   yabsys.tickfreq = secs_to_ticks(1);\r\n#elif defined(PSP)\r\n   yabsys.tickfreq = 1000000;\r\n#elif defined(HAVE_GETTIMEOFDAY)\r\n   yabsys.tickfreq = 1000000;\r\n#elif defined(HAVE_LIBSDL)\r\n   yabsys.tickfreq = 1000;\r\n#endif\r\n', b"   yabsys.tickfreq = 1000000;\r\n")
# Register the allocation-free digital input core beside existing native cores.
replace("yabause/src/libretro/libretro.c",
        b"PerInterface_struct *PERCoreList[] = {\n    &PERDummy,\n    &PERLIBRETROJoy,\n    NULL\n};",
        b"extern PerInterface_struct SaturnOwnedPad;\nPerInterface_struct *PERCoreList[] = {\n    &PERDummy,\n    &PERLIBRETROJoy,\n    &SaturnOwnedPad,\n    NULL\n};")
# Selected backup RAM uses the owned image; checked engine close handles save
# acknowledgement. No implicit native file write occurs on flush/destruction.
replace("yabause/src/memory.c",
        b"int LoadBackupRam(const char *filename)\n{\n   return T123Load(BupRam, 0x10000, 1, filename);\n}",
        b"extern int SaturnOwnedBackupLoad(const char *, void *, u32);\nint LoadBackupRam(const char *filename)\n{\n   return SaturnOwnedBackupLoad(filename, BupRam, 0x10000);\n}")
replace("yabause/src/yabause.c",
        b"      if (T123Save(BupRam, 0x10000, 1, bupfilename) != 0)\r\n         YabSetError(YAB_ERR_FILEWRITE, (void *)bupfilename);\r\n   }",
        b"      /* Owned engine publishes backup before checked close. */\r\n   }")
replace("yabause/src/yabause.c",
        b"      if (T123Save(BupRam, 0x10000, 1, bupfilename) != 0)\r\n         YabSetError(YAB_ERR_FILEWRITE, (void *)bupfilename);\r\n\r\n      T1MemoryDeInit(BupRam);",
        b"      /* Owned engine publishes backup before checked close. */\r\n      T1MemoryDeInit(BupRam);")
# Closed native engine profile: only owned FAT media/input are admitted.
# Function/data sections and explicit exports let unused POSIX frontends leave
# the linked engine, instead of merely avoiding their entry points at runtime.
replace("yabause/src/libretro/Makefile", b"CFLAGS += -O3 -DNDEBUG",
        b"CFLAGS += -O3 -DNDEBUG -ffunction-sections -fdata-sections")
replace("yabause/src/libretro/libretro.c", b"   init_disk_control_interface();",
        b"   /* Owned FAT selection replaces native filename disk control. */")
replace("yabause/src/libretro/libretro.c",
        b"    &DummyCD,\n    &SaturnFatCD,\n    &ISOCD,\n",
        b"    &DummyCD,\n    &SaturnFatCD,\n")
replace("yabause/src/libretro/libretro.c",
        b"    &PERDummy,\n    &PERLIBRETROJoy,\n    &SaturnOwnedPad,\n",
        b"    &PERDummy,\n    &SaturnOwnedPad,\n")
# Movie filename recording/playback is not part of the owned engine profile.
replace("yabause/src/yabause.c", b"   DoMovie();", b"   /* Owned input snapshots replace native movie file I/O. */")
replace("yabause/src/libretro/libretro.c", b"    &SH2Interpreter,\n    &SH2DebugInterpreter,\n",
        b"    &SH2Interpreter,\n")
# Admit only no-cartridge and volatile 1/4 MiB RAM expansions. The complete
# cs0 source was verified above; reuse its exact RAM mapping cases and default
# bus handlers, excluding native filename/flash/modem/backup cartridge paths.
cart_path = "yabause/src/cs0.c"
cart_text = (destination / cart_path).read_bytes()
init_start = b"int CartInit(const char * filename, int type)"
flush_start = b"void CartFlush(void)"
deinit_start = b"void CartDeInit(void)"
state_start = b"int CartSaveState("
for marker in (init_start, flush_start, deinit_start, state_start):
    if cart_text.count(marker) != 1:
        raise SystemExit("unexpected pinned cartridge function boundary")
init_at, flush_at, deinit_at, state_at = [cart_text.index(m) for m in (init_start, flush_start, deinit_start, state_start)]
if not init_at < flush_at < deinit_at < state_at:
    raise SystemExit("unexpected pinned cartridge function order")
old_init = cart_text[init_at:flush_at]
prefix = old_init[:old_init.index(b"   switch(type)")]
prefix = prefix.replace(b"{\n", b"{\n   if (filename || (type != CART_NONE && type != CART_DRAM8MBIT && type != CART_DRAM32MBIT)) return -1;\n", 1)
ram_at = old_init.index(b"      case CART_DRAM8MBIT:")
ram_end = old_init.index(b"      case CART_NETLINK:", ram_at)
new_init = prefix + b"   switch(type)\n   {\n" + old_init[ram_at:ram_end] + b"      default: CartridgeArea->cartid = 0xFF; break;\n   }\n   return 0;\n}\n\n"
replace(cart_path, old_init, new_init)
replace(cart_path, cart_text[flush_at:deinit_at], b"void CartFlush(void) { /* Volatile RAM has no file backing. */ }\n\n")
replace(cart_path, cart_text[deinit_at:state_at], b"void CartDeInit(void)\n{\n   if (CartridgeArea) {\n      if (CartridgeArea->dram) T1MemoryDeInit(CartridgeArea->dram);\n      free(CartridgeArea);\n   }\n   CartridgeArea = NULL;\n}\n\n")
# The owned engine uses the HLE CD block and checked FAT media exclusively.
# Reject unsupported native ROM configuration before touching globals or heap.
replace("yabause/src/yabause.c",
        b"int YabauseInit(yabauseinit_struct *init)\r\n{\r\n",
        b"int YabauseInit(yabauseinit_struct *init)\r\n{\r\n   if (!init || init->use_cd_block_lle || init->sh1rompath || init->mpegpath) return -1;\r\n")
yabause_path = "yabause/src/yabause.c"
yabause_text = (destination / yabause_path).read_bytes()
start = b"   // Initialize CD Block \r\n"
end = b"   if (Cs2Init(init->carttype,"
if yabause_text.count(start) != 1 or yabause_text.count(end) != 1:
    raise SystemExit("unexpected pinned CD block initialization boundary")
first, last = yabause_text.index(start), yabause_text.index(end)
if first >= last:
    raise SystemExit("unexpected pinned CD block initialization order")
replace(yabause_path, yabause_text[first:last],
        b"   /* Owned FAT CD uses the HLE block; native SH1/MPEG ROM paths are rejected. */\r\n")
# No admitted caller can reach the native optional ROM loaders. Remove their
# definitions as well so section collection cannot retain generic T123Load.
for function, memory, size in (("LoadSH1Rom", "SH1Rom", "0x10000"),
                               ("LoadMpegRom", "SH1MpegRom", "0x80000")):
    original = f"int {function}(const char *filename)\n{{\n   return T123Load({memory}, {size}, 2, filename);\n}}".encode()
    replace("yabause/src/memory.c", original,
            b"/* Optional native ROM file loader excluded from owned HLE profile. */")
# Preserve the existing no-MPEG-ROM command response, without native file I/O.
cs2_text = (destination / "yabause/src/cs2.c").read_bytes()
first = cs2_text.index(b"void Cs2GetMPEGRom(void) {")
last = cs2_text.index(b"  doCDReport(Cs2Area->status);", first)
replace("yabause/src/cs2.c", cs2_text[first:last],
        b"void Cs2GetMPEGRom(void) {\r\n  Cs2Area->mpgauth |= 0x300;\r\n  Cs2Area->outconmpegrom = Cs2Area->filter;\r\n  Cs2Area->outconmpegromnum = 0;\r\n  /* No MPEG card ROM is admitted; report the original absent-ROM response. */\r\n")
# The selected HLE profile has no SH1 file tracing service.
trace_text = (destination / "yabause/src/sh7034.c").read_bytes()
first = trace_text.index(b"void cd_trace_log(const char * format, ...)")
last = trace_text.index(b"void print_tocr()", first)
replace("yabause/src/sh7034.c", trace_text[first:last],
        b"void cd_trace_log(const char * format, ...) { (void)format; }\n\n")
# All SCSP modulation-noise initialization consumes owned session state.
for path, expected in (("yabause/src/scsp.c", 3), ("yabause/src/scsp2.c", 1)):
    data = (destination / path).read_bytes()
    if data.count(b"rand()") != expected:
        raise SystemExit("unexpected pinned SCSP random call count")
    replace(path, data, b"extern unsigned int SaturnOwnedNoise(void);\n" +
            data.replace(b"rand()", b"SaturnOwnedNoise()"))
# Probe numeric table values, byte by byte, independent of host endianness.
# This diagnostic is confined to the native bring-up surface.
probe = b"""
unsigned int SaturnOwnedNoiseDigest(void)
{
   unsigned int hash = 2166136261u, i, j, value;
   for (i = 0; i < 256; ++i) {
      hash = (hash ^ plfo.noise_table[i]) * 16777619u;
      hash = (hash ^ alfo.noise_table[i]) * 16777619u;
   }
   for (i = 0; i < SCSP_LFO_LEN; ++i) {
      value = (unsigned int)scsp_lfo_noi_e[i];
      for (j = 0; j < 4; ++j) { hash = (hash ^ (value & 255u)) * 16777619u; value >>= 8; }
      value = (unsigned int)scsp_lfo_noi_f[i];
      for (j = 0; j < 4; ++j) { hash = (hash ^ (value & 255u)) * 16777619u; value >>= 8; }
   }
   return hash;
}
"""
# The pinned reader passes a slot number but its register helpers address
# the whole bank. Rebuild each voice from its own 32-byte register window.
replace("yabause/src/scsp.c",
        b"scsp_slot_set_w (i, 0x1E - i2, scsp_slot_get_w (i, 0x1E - i2));",
        b"scsp_slot_set_w (i, i*32 + 0x1E - i2, scsp_slot_get_w (i, i*32 + 0x1E - i2));")
# Never-started voices have a null callback. Serialize it as inactive
# instead of inheriting the last active slot's transition (or stack data).
replace("yabause/src/scsp.c",
        b"if (scsp.slot[i].enxt == scsp_env_null_next)",
        b"if (!scsp.slot[i].enxt || scsp.slot[i].enxt == scsp_env_null_next)")
# The SCU data port selects a page and a six-bit word separately. Keep
# auto-increment in the selected page, including at a capture boundary.
replace("yabause/src/scu.c",
        b"ScuDsp->DataRamReadAddress++;",
        b"ScuDsp->DataRamReadAddress = (ScuDsp->DataRamReadAddress + 1) & 63;")
replace("yabause/src/scu.c",
        b"return ScuDsp->MD[ScuDsp->DataRamPage][ScuDsp->DataRamReadAddress++];",
        b"{ u32 pos = ScuDsp->DataRamReadAddress; ScuDsp->DataRamReadAddress = (pos + 1) & 63; return ScuDsp->MD[ScuDsp->DataRamPage][pos]; }")
scsp_path = destination / "yabause/src/scsp.c"
scsp_path.write_bytes(scsp_path.read_bytes() + probe)
# Core errors leave the native logger through a bounded owned diagnostic queue.
replace("yabause/src/libretro/libretro.c",
        b'void YuiErrorMsg(const char *string)\n{\n   if (log_cb)\n      log_cb(RETRO_LOG_ERROR, "Yabause: %s\\n", string);\n}',
        b'extern void SaturnOwnedDiagnostic(const char *);\nvoid YuiErrorMsg(const char *string)\n{\n   SaturnOwnedDiagnostic(string);\n}')
# Retain the verified copyright/header; replace the complete native error
# implementation with typed owned bridges, including the variadic entry.
error_path = "yabause/src/error.c"
error_text = (destination / error_path).read_bytes()
marker = b"static void AllocAmendPrintString("
if error_text.count(marker) != 1:
    raise SystemExit("unexpected pinned error implementation boundary")
replace(error_path, error_text[error_text.index(marker):], b"""extern void SaturnOwnedError(int, const void *);
extern void SaturnOwnedErrorV(const char *, va_list);
void YabSetError(int type, const void *extra) { SaturnOwnedError(type, extra); }
void YabErrorMsg(const char *format, ...) {
   va_list args;
   va_start(args, format);
   SaturnOwnedErrorV(format, args);
   va_end(args);
}
""")
# Owned OSD status delivery replaces the native raster queue and its heap text.
osd_path = "yabause/src/osdcore.c"
osd_text = (destination / osd_path).read_bytes()
start = b"void OSDPushMessage("
end = b"void OSDToggle("
if osd_text.count(start) != 1 or osd_text.count(end) != 1:
    raise SystemExit("unexpected pinned OSD entry boundaries")
first, last = osd_text.index(start), osd_text.index(end)
if first >= last:
    raise SystemExit("unexpected pinned OSD entry order")
replace(osd_path, osd_text[first:last], b"""extern void SaturnOwnedErrorV(const char *, va_list);
void OSDPushMessage(int msgtype, int ttl, const char *format, ...)
{
   va_list args;
   if (msgtype < 0 || msgtype >= OSDMSG_COUNT || ttl <= 0 || osdmessages[msgtype].hidden) return;
   va_start(args, format);
   SaturnOwnedErrorV(format, args);
   va_end(args);
}
int OSDDisplayMessages(pixel_t *buffer, int w, int h)
{
   /* The owned caller receives and presents status; no native text queue. */
   (void)buffer; (void)w; (void)h;
   return 0;
}

""")
# Preserve the byte-exact MM/DD/YYYY IP field without variadic formatting.
replace("yabause/src/cs2.c",
        b'         sprintf(cdip->date, "%c%c/%c%c/%c%c%c%c", buf[0x34], buf[0x35], buf[0x36], buf[0x37], buf[0x30], buf[0x31], buf[0x32], buf[0x33]);',
        b"         cdip->date[0]=buf[0x34]; cdip->date[1]=buf[0x35]; cdip->date[2]='/';\r\n"
        b"         cdip->date[3]=buf[0x36]; cdip->date[4]=buf[0x37]; cdip->date[5]='/';\r\n"
        b"         memcpy(cdip->date+6, buf+0x30, 4); cdip->date[10]=0;")
# The CD drive's sector diagnostic also uses the owned bounded formatter.
replace("yabause/src/cd_drive.c", b'#include "ygr.h"', b'#include "ygr.h"\n#include "error.h"')
replace("yabause/src/cd_drive.c",
        b'      printf("sector head:");\n      for (i=12; i<16; i++)\n          printf(" %02X", buf[i]);\n      printf("\\n");',
        b'      YabErrorMsg("CD sector head: %02X %02X %02X %02X", (unsigned)buf[12], (unsigned)buf[13], (unsigned)buf[14], (unsigned)buf[15]);')
# Replace the two transcendental initialization loops with immutable integer
# results of the pinned equations. The decay curve is exactly linear.
replace("yabause/src/scsp.c", b"extern unsigned int SaturnOwnedNoise(void);",
        b"extern unsigned int SaturnOwnedNoise(void);\nextern unsigned SaturnOwnedSCSPAttack(unsigned);\nextern unsigned SaturnOwnedSCSPLevel(unsigned);")
replace("yabause/src/scsp.c",
        b"      // Attack Curve (x^7 ?)\r\n      x = pow (((double)(SCSP_ENV_MASK - i) / (double)SCSP_ENV_LEN), 7);\r\n      x *= (double)SCSP_ENV_LEN;\r\n      scsp_env_table[i] = SCSP_ENV_MASK - (s32)x;\r\n\r\n      // Decay curve (x = linear)\r\n      x = pow (((double)i / (double)SCSP_ENV_LEN), 1);\r\n      x *= (double)SCSP_ENV_LEN;\r\n      scsp_env_table[i + SCSP_ENV_LEN] = SCSP_ENV_MASK - (s32)x;",
        b"      scsp_env_table[i] = (s32)SaturnOwnedSCSPAttack(i);\r\n      scsp_env_table[i + SCSP_ENV_LEN] = SCSP_ENV_MASK - (s32)i;")
replace("yabause/src/scsp.c",
        b"    scsp_tl_table[i] = scsp_round(pow(10, ((double)i * -0.3762) / 20) * 1024.0);",
        b"    scsp_tl_table[i] = (s32)SaturnOwnedSCSPLevel(i);")
scsp_path = destination / "yabause/src/scsp.c"
scsp_path.write_bytes(scsp_path.read_bytes() + b"""
unsigned int SaturnOwnedSCSPTable(unsigned table, unsigned index)
{
   if (table == 0 && index < SCSP_ENV_LEN * 2) return (unsigned int)scsp_env_table[index];
   if (table == 1 && index < 256) return (unsigned int)scsp_tl_table[index];
   return 0xffffffffu;
}
""")
# Timer divisors are three-bit register fields; diagnostic powers of two
# are exact integer shifts, including when inspecting an incomplete machine.
for timer in ("timasd", "timbsd", "timcsd"):
    replace("yabause/src/scsp.c", f'(int)pow(2, (double)scsp.{timer})'.encode(),
            f'(int)(1u << (scsp.{timer} & 7u))'.encode())

# Literal-only Netlink defaults are fixed byte strings, not format programs.
# Freestanding compilation must not rely on compiler sprintf-to-strcpy folding.
replace("yabause/src/netlink.c",
        b'sprintf(NetlinkArea->ipstring, "127.0.0.1");',
        b'memcpy(NetlinkArea->ipstring, "127.0.0.1", sizeof "127.0.0.1");')
replace("yabause/src/netlink.c",
        b'sprintf(NetlinkArea->portstring, "1337");',
        b'memcpy(NetlinkArea->portstring, "1337", sizeof "1337");')
print(f"Verified {len(manifest['files'])} upstream blobs/modes at {manifest['commit']}; applied checked Saturn port fixes")

# Every component serializer shares the bounded owned MemState service.
file = destination / "yabause/src/memory.c"
data = file.read_bytes()
start = data.index(b"static int MemStateCurrentOffset = 0;")
end = data.index(b"int YabSaveStateBuffer(", start)
assert data.count(b"static int MemStateCurrentOffset = 0;") == 1
file.write_bytes(data[:start] + b"/* MemState primitives supplied by owned state_io.c. */\n\n" + data[end:])

# SCSP hides the CD-DA FIFO and the M68K cycle remainder in file statics.
# Serialize only pending data, in playback order. No unused sound RAM,
# stale bytes from an earlier disc, pointers or callback objects.
scsp_path.write_bytes(scsp_path.read_bytes() + b"""
int SaturnAudioCapture(void **target)
{
    const u32 capacity=sizeof(cddabuf.data);
    if(cdda_next_in>=capacity || cdda_out_left>capacity ||
       scspsoundoutleft>scspsoundbufsize || scspsoundgenpos>scspsoundbufsize)
        return -1;
    int start=MemStateWriteHeader(target,"OAUD",1);
    MemStateWrite(&savedcycles,4,1,target);
    MemStateWrite(&cdda_out_left,4,1,target);
    MemStateWrite(&scspsoundoutleft,4,1,target);
    u32 head=(cdda_next_in+capacity-cdda_out_left)%capacity;
    u32 first=capacity-head;
    if(first>cdda_out_left)first=cdda_out_left;
    MemStateWrite(cddabuf.data+head,1,first,target);
    MemStateWrite(cddabuf.data,1,cdda_out_left-first,target);
    if(scspsoundoutleft) {
        head=(scspsoundgenpos+scspsoundbufsize-scspsoundoutleft)%scspsoundbufsize;
        first=scspsoundbufsize-head;
        if(first>scspsoundoutleft)first=scspsoundoutleft;
        for(int i=0;i<2;i++) {
            MemStateWrite(scspchannel[i].data32+head,4,first,target);
            MemStateWrite(scspchannel[i].data32,4,scspsoundoutleft-first,target);
        }
    }
    return MemStateFinishHeader(target,start);
}
int SaturnAudioRestore(const void *src)
{
    u32 cd=0,pending=0;
    MemStateRead(&savedcycles,4,1,src);
    MemStateRead(&cd,4,1,src);
    MemStateRead(&pending,4,1,src);
    if(cd>sizeof(cddabuf.data) || pending>scspsoundbufsize)return -1;
    /* Align the next sector write to zero, even for partially played audio. */
    cdda_next_in=0;
    cdda_out_left=cd;
    if(cd)MemStateRead(cddabuf.data+sizeof(cddabuf.data)-cd,1,cd,src);
    scspsoundgenpos=0;
    scspsoundoutleft=pending;
    if(pending)for(int i=0;i<2;i++)
        MemStateRead(scspchannel[i].data32+scspsoundbufsize-pending,4,pending,src);
    return 0;
}
""")

# SCSP already serializes the 68000 D/A registers, SR and PC. The pinned
# Musashi SaveState and LoadState are empty. Append only the missing dynamic
# scalar state, never m68ki_cpu_core's native cycle tables or callbacks.
musashi = destination / "yabause/src/musashi/m68kcpu.c"
musashi.write_bytes(musashi.read_bytes() + b"""
void SaturnMusashiCapture(unsigned int *s)
{
    s[0]=REG_USP; s[1]=REG_ISP; s[2]=REG_MSP;
    s[3]=m68ki_cpu.ppc; s[4]=m68ki_cpu.ir;
    s[5]=m68ki_cpu.pref_addr; s[6]=m68ki_cpu.pref_data;
    s[7]=m68ki_cpu.int_level; s[8]=CPU_INT_CYCLES;
    s[9]=CPU_STOPPED; s[10]=CPU_INSTR_MODE; s[11]=CPU_RUN_MODE;
}
void SaturnMusashiRestore(const unsigned int *s)
{
    REG_USP=s[0]; REG_ISP=s[1]; REG_MSP=s[2];
    m68ki_cpu.ppc=s[3]; m68ki_cpu.ir=s[4];
    m68ki_cpu.pref_addr=s[5]; m68ki_cpu.pref_data=s[6];
    m68ki_cpu.int_level=s[7]; CPU_INT_CYCLES=s[8];
    CPU_STOPPED=s[9]; CPU_INSTR_MODE=s[10]; CPU_RUN_MODE=s[11];
}
void SaturnMusashiRestoreSR(unsigned int sr)
{
    /* Restoring SR must not swap the already loaded A7 or deliver an
     * interrupt from the pre-restore session in the middle of import. */
    m68ki_set_sr_noint_nosp(sr);
}
""")
replace("yabause/src/scsp.c", b"M68K->SetSR (temp);",
        b"extern void SaturnMusashiRestoreSR(unsigned int);\n  SaturnMusashiRestoreSR(temp);")
