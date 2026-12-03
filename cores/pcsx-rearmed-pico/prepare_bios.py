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
# The native frontend has no guest debug terminal. Preserve the pinned HLE's
# disabled-console return contracts without running its desktop stdio/parser,
# even if an old configuration accidentally enables debug flags. In particular,
# guest printf must not walk unbounded format strings or spill a0-a3 past RAM.
def terminal_service(start, end, body):
    global text
    if text.count(start) != 1 or text.count(end) != 1:
        raise SystemExit("HLE native no-terminal service anchors changed")
    first, last = text.index(start), text.index(end)
    if last <= first:
        raise SystemExit("HLE terminal service order changed")
    text = text[:first] + body + "\n\n" + text[last:]

terminal_service("static void psxBios_printf_n()", "static void psxBios_printf()",
                 "static void psxBios_printf_n() { /* no native guest terminal; no format/stack access */ }")
terminal_service("static void psxBios_write_n()", '// "nonivasive" stdio functions',
                 "static void psxBios_write_n() { /* no real-BIOS debug stdout hook */ }")
terminal_service("static void psxBios_putchar_n()", "static void psxBios_puts_n()",
                 "static void psxBios_putchar_n() { /* guest console output is discarded */ }")
terminal_service("static void psxBios_puts_n()", "static void psxBios_puts()",
                 "static void psxBios_puts_n() { /* no guest string dereference */ }")
terminal_service("static void psxBios_getchar()", "static void psxBios_gets()",
                 "static void psxBios_getchar() { mips_return_c(0x7f, 100); }")
terminal_service("static void psxBios_gets()", "/*\n *\tint close(int fd);",
                 "static void psxBios_gets() { mips_return_c(0, 100); }")
for old, new in [
    ('if (Config.PsxStdOut) printf("%c", (char)a0);', '/* no native stdout; retain the disabled-console result */'),
    ('''\t\tchar *ptr = pa1;

\t\tv0 = a2;
\t\tif (Config.PsxStdOut) while (a2 > 0) {
\t\t\tSysPrintf("%c", *ptr++); a2--;
\t\t}
''', '''\t\t/* Same byte-count acknowledgement as disabled stdout; no buffer read. */
\t\tv0 = a2;
'''),
]:
    if text.count(old) != 1:
        raise SystemExit("HLE native console write anchors changed")
    text = text.replace(old, new)
text += '''
/* Capture actual HLE service metadata without the desktop ROM-staging side effect. */
int pcsx_backend_bios_capture(void *f) {
    SaveFuncs.write(f, FDesc, sizeof(FDesc));
    SaveFuncs.write(f, ffile, sizeof(ffile));
    SaveFuncs.write(f, &nfile, sizeof(nfile));
    SaveFuncs.write(f, cdir, sizeof(cdir));
    SaveFuncs.write(f, &card_io_delay, sizeof(card_io_delay));
    return 0;
}
'''
out.write_text("/* Native adaptation; see prepare_bios.py and upstream.json. */\n" + text)
print("Pinned HLE Load/ROM boot retained; native no-terminal returns avoid desktop stdio, guest format/stack and stdout buffer access")
