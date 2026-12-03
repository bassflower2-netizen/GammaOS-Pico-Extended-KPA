#!/usr/bin/env python3
"""Append a typed digital-pad continuation codec to the pinned real engine."""
import hashlib
import json
from pathlib import Path
import sys

src, out = map(Path, sys.argv[1:])
text = src.read_text()
manifest = json.loads(Path(__file__).with_name("upstream.json").read_text())
if hashlib.sha256((text.rstrip() + "\n").encode()).hexdigest() != manifest["files"]["libpcsxcore/pad.c"]:
    raise SystemExit("Refusing to adapt an unpinned pad implementation")
layout = """
#define PCSX_NATIVE_PAD_TAG 0x31444150u
typedef struct {
	u32 tag;
	s32 req_pos;
	u32 replug_frame;
	PadDataS pads[8];
} PcsxNativePadState;
typedef char pad_state_size[(sizeof(PcsxNativePadState) == 12 + 8 * sizeof(PadDataS)) ? 1 : -1];
"""
codec = r"""
size_t pcsx_backend_pad_state_bytes(void) { return sizeof(PcsxNativePadState); }
int pcsx_backend_pad_state_check(const void *buffer, size_t bytes)
{
	PcsxNativePadState s;
	unsigned i, j;
	if (!buffer || bytes != sizeof(s)) return -1;
	memcpy(&s, buffer, sizeof(s));
	if (s.tag != PCSX_NATIVE_PAD_TAG || s.req_pos < 0 || s.req_pos > 256) return -1;
	for (i = 0; i < 8; i++) {
		const PadDataS *p = &s.pads[i];
		if ((p->controllerType != PSE_PAD_TYPE_NONE && p->controllerType != PSE_PAD_TYPE_STANDARD) ||
			p->padding || p->saveSize != sizeof(*p) || p->portMultitap ||
			p->requestPadIndex < 0 || p->requestPadIndex > 7 || p->multitapLongModeEnabled ||
			p->respSize > 8 || p->respSizeOld > 8 || p->ds.configMode > 1 || p->ds.padMode > 1 ||
			p->ds.configModeUsed > 1 || p->ds.userToggled > 1 || p->ds.unused || p->ds.padding ||
			(p->ds.autoAnalogTried > 16 && p->ds.autoAnalogTried != 255)) return -1;
		for (j = 0; j < sizeof(p->reserved1); j++) if (p->reserved1[j]) return -1;
		for (j = 0; j < sizeof(p->reserved2); j++) if (p->reserved2[j]) return -1;
	}
	return 0;
}
int pcsx_backend_pad_capture(void *token)
{
	PcsxNativePadState s;
	unsigned i;
	memset(&s, 0, sizeof(s)); s.tag = PCSX_NATIVE_PAD_TAG;
	s.req_pos = g.reqPos; s.replug_frame = g.replug_frame;
	memcpy(s.pads, g.pads, sizeof(s.pads));
	/* Legacy padFreeze changes the live saveSize while saving. Canonicalize
	 * only our local record; reqPos and replug_frame are real continuation. */
	for (i = 0; i < 8; i++) s.pads[i].saveSize = sizeof(s.pads[i]);
	if (pcsx_backend_pad_state_check(&s, sizeof(s))) return -1;
	return SaveFuncs.write(token, &s, sizeof(s)) == sizeof(s) ? 0 : -1;
}
int pcsx_backend_pad_state_restore(const void *buffer, size_t bytes)
{
	PcsxNativePadState s;
	if (pcsx_backend_pad_state_check(buffer, bytes)) return -1;
	memcpy(&s, buffer, sizeof(s));
	memcpy(g.pads, s.pads, sizeof(g.pads));
	g.reqPos = s.req_pos; g.replug_frame = s.replug_frame;
	return 0; /* no reset, artificial replug or host input callback */
}
int pcsx_backend_pad_overlaps(const void *ptr, size_t bytes)
{
	uintptr_t x = (uintptr_t)ptr, y = (uintptr_t)&g;
	return bytes && (x <= y ? y - x < bytes : x - y < sizeof(g));
}
"""
out.with_name("pad_state_layout.h").write_text(
    "/* Generated from the pinned pad engine; native same-build layout. */\n"
    "#include <stdint.h>\n#include \"psxcommon.h\"\n#include \"psemu_plugin_defs.h\"\n" + layout)
out.write_text("/* PS1 native adaptation; see prepare_pad.py and upstream.json. */\n"
               + text + "\n#include <stdint.h>\n" + layout + codec)
print("Pinned actual digital pad codec includes request cursor and replug history")
