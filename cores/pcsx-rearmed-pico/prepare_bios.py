#!/usr/bin/env python3
"""Bound pinned HLE Load services and wire the checked native CD bootstrap."""
import hashlib
import json
from pathlib import Path
import sys

src, out = map(Path, sys.argv[1:])
text = src.read_text()
manifest = json.loads(Path(__file__).with_name("upstream.json").read_text())
if hashlib.sha256((text.rstrip() + "\n").encode()).hexdigest() != manifest["files"]["libpcsxcore/psxbios.c"]:
    raise SystemExit("Refusing to adapt an unpinned BIOS HLE")
start = text.index("static void psxBios_Load_(boolean full)")
end = text.index("static void psxBios_LoadHeader()", start)
service = text[start:end]
old = r'''	char *pa0, *p;
	void *pa1;

	pa0 = Ra0;
	pa1 = Ra1;
	if (pa0 == INVALID_PTR || pa1 == INVALID_PTR) {
		mips_return(0);
		return;
	}
	if ((p = strchr(pa0, ':')))
		pa0 = ++p;
	if (*pa0 == '\\')
		pa0++;
	if (cdir[0])
		snprintf(path, sizeof(path), "%s\\%s", cdir, (char *)pa0);
	else
		snprintf(path, sizeof(path), "%s", (char *)pa0);
'''
new = '''\tvoid *pa1;
	if (pcsx_pico_cd_guest_path(a0, a1, sizeof(EXEC), cdir, sizeof(cdir), path, sizeof(path))) {
		mips_return(0);
		return;
	}
	pa1 = Ra1;
'''
failure = '\t} else v0 = 0;'
if service.count(old) != 1 or service.count(failure) != 1:
    raise SystemExit("HLE Load path/failure adaptation anchors changed")
service = service.replace(old, new).replace(failure, '\t} else { mips_return(0); return; }')
text = text[:start] + service + text[end:]
old_boot = '''// currently not used
static void hleBootstrap() {
	CheckCdrom();
	LoadCdromMainExe(NULL);
}
'''
new_boot = '''// Owned native CD startup: never fall through after a failed/partial load.
static void hleBootstrap() {
	if (LoadCdromMainExe(NULL) != 0) {
		pcsx_pico_cd_boot_failed();
		psxRegs.stop = PCSX_CD_BOOT_STOP;
		psxRegs.pc = PCSX_CD_BOOT_PC;
	}
}
'''
old_vector = 'rom32[0x00000/4] = HLEOP(hleop_dummy);'
if text.count(old_boot) != 1 or text.count(old_vector) != 1:
    raise SystemExit("HLE bootstrap/vector adaptation anchors changed")
text = text.replace(old_boot, new_boot).replace(old_vector, 'rom32[0x00000/4] = HLEOP(hleop_bootstrap);')
out.write_text("/* Native adaptation; see prepare_bios.py and upstream.json. */\n" + text)
print("Pinned HLE Load/LoadHeader and ROM bootstrap retained; bounded paths/EXEC, native startup and failed-boot park enforced")
