#!/usr/bin/env python3
"""Bound pinned HLE services, CD bootstrap and native service persistence."""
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
def replace_service(start, end, body):
    global text
    if text.count(start) != 1 or text.count(end) != 1:
        raise SystemExit("HLE native service anchors changed")
    first, last = text.index(start), text.index(end)
    if last <= first:
        raise SystemExit("HLE native service order changed")
    text = text[:first] + body + "\n\n" + text[last:]

replace_service("static void psxBios_printf_n()", "static void psxBios_printf()",
                 "static void psxBios_printf_n() { /* no native guest terminal; no format/stack access */ }")
replace_service("static void psxBios_write_n()", '// "nonivasive" stdio functions',
                 "static void psxBios_write_n() { /* no real-BIOS debug stdout hook */ }")
replace_service("static void psxBios_putchar_n()", "static void psxBios_puts_n()",
                 "static void psxBios_putchar_n() { /* guest console output is discarded */ }")
replace_service("static void psxBios_puts_n()", "static void psxBios_puts()",
                 "static void psxBios_puts_n() { /* no guest string dereference */ }")
replace_service("static void psxBios_getchar()", "static void psxBios_gets()",
                 "static void psxBios_getchar() { mips_return_c(0x7f, 100); }")
replace_service("static void psxBios_gets()", "/*\n *\tint close(int fd);",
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
# Persist the actual HLE branch history and replace libc's hidden strtok
# pointer with a bounded guest address. No process pointer enters a record.
old = "static int card_io_delay;"
if text.count(old) != 1 or text.count("\tstatic u32 cycles_prev, v0_prev;") != 1:
    raise SystemExit("HLE native metadata anchors changed")
text = text.replace("\tstatic u32 cycles_prev, v0_prev;\n", "")
text = text.replace(old, old + '''
static u32 cycles_prev, v0_prev, native_strtok_cursor;
static int native_hle_addr(u32 addr)
{
    u32 segment = addr & 0xffe00000u;
    return addr && (segment == 0 || segment == 0x80000000u || segment == 0xa0000000u);
}
static int native_hle_string(u32 addr, size_t *length)
{
    size_t i, limit;
    const unsigned char *p;
    if (!native_hle_addr(addr)) return -1;
    p = psxRegs.ptrs.psxM + (addr & 0x1fffffu);
    limit = 0x200000u - (addr & 0x1fffffu);
    for (i = 0; i < limit; i++) if (!p[i]) { *length = i; return 0; }
    return -1;
}
''')
replace_service("void psxBios_strtok()", "void psxBios_strstr()", '''
void psxBios_strtok() { /* native guest continuation, no libc parser state */
    unsigned char delimiters[256] = {0};
    u32 address = a0 ? a0 : native_strtok_cursor;
    size_t size, separator_size, first = 0, end, i;
    unsigned char *p;
    const unsigned char *separator;
    if (native_hle_string(a1, &separator_size) || native_hle_string(address, &size)) {
        mips_return(0); return; /* invalid/unterminated input: no RAM/cursor writes */
    }
    p = psxRegs.ptrs.psxM + (address & 0x1fffffu);
    separator = psxRegs.ptrs.psxM + (a1 & 0x1fffffu);
    for (i = 0; i < separator_size; i++) delimiters[separator[i]] = 1;
    while (first < size && delimiters[p[first]]) first++;
    if (first == size) { native_strtok_cursor = 0; mips_return(0); return; }
    for (end = first; end < size && !delimiters[p[end]]; end++);
    native_strtok_cursor = end < size ? address + end + 1u : 0;
    if (end < size) psxMemWrite8(&psxRegs, address + end, 0);
    mips_return(address + first);
}
''')
old = "\tmemset(FDesc, 0, sizeof(FDesc));\n\tmemset(cdir, 0, sizeof(cdir));\n\tfloodchk = 0;"
if text.count(old) != 1:
    raise SystemExit("HLE cold metadata reset anchor changed")
text = text.replace(old, old + '''
    memset(ffile, 0, sizeof(ffile)); nfile = card_io_delay = 0;
    cycles_prev = v0_prev = native_strtok_cursor = 0;
    qscmpfunc = qswidth = 0;
''')
# Tests inspect the pinned private FileDesc declaration, not a fake provider.
first = text.index("typedef struct {\n\tchar name[32];")
last = text.index("} FileDesc;", first) + len("} FileDesc;")
layout = '''
#define PCSX_NATIVE_HLE_TAG 0x31454c48u /* HLE1, native endian */
typedef struct {
    u32 tag;
    FileDesc desc[32];
    char file[64];
    s32 next_file;
    char directory[72];
    s32 card_delay;
    u32 log_history, branch_cycles, branch_v0, strtok_cursor;
} PcsxNativeBiosState;
'''
out.with_name("bios_state_layout.h").write_text(
    '#ifndef PICO_BIOS_STATE_LAYOUT_H\n#define PICO_BIOS_STATE_LAYOUT_H\n'
    '#include "psxcommon.h"\n' + text[first:last] + layout + '\n#endif\n')
text += layout + '''
typedef char native_hle_state_fixed[(sizeof(PcsxNativeBiosState) == 1700) ? 1 : -1];
size_t pcsx_backend_bios_state_bytes(void) { return sizeof(PcsxNativeBiosState); }
static int native_hle_terminated(const char *p, size_t bytes)
{
    size_t i;
    for (i = 0; i < bytes; i++) if (!p[i]) return 1;
    return 0;
}
/* Pure inspection of same-build metadata; does not consult RAM/live globals. */
int pcsx_backend_bios_state_check(const void *buffer, size_t bytes)
{
    PcsxNativeBiosState s;
    unsigned i;
    if (!buffer || bytes != sizeof(s)) return -1;
    memcpy(&s, buffer, sizeof(s));
    if (s.tag != PCSX_NATIVE_HLE_TAG || (unsigned)s.next_file > 16 ||
        (unsigned)s.card_delay > 2 || !native_hle_terminated(s.file, sizeof(s.file)) ||
        !native_hle_terminated(s.directory, sizeof(s.directory)) ||
        (s.strtok_cursor && !native_hle_addr(s.strtok_cursor))) return -1;
    for (i = 0; i < 32; i++) {
        const FileDesc *d = &s.desc[i];
        if (!native_hle_terminated(d->name, sizeof(d->name)) || d->mcfile > 15 ||
            d->size || d->offset > 0x20000u ||
            ((i == 2 || i == 3) && d->offset > 0x20000u - d->mcfile * 8192u)) return -1;
    }
    return 0;
}
/* Actual service globals, without psxBiosFreeze's live ROM-staging writes. */
int pcsx_backend_bios_capture(void *f)
{
    PcsxNativeBiosState s = {0};
    s.tag = PCSX_NATIVE_HLE_TAG;
    memcpy(s.desc, FDesc, sizeof(FDesc)); memcpy(s.file, ffile, sizeof(ffile));
    s.next_file = nfile; memcpy(s.directory, cdir, sizeof(cdir)); s.card_delay = card_io_delay;
    s.log_history = floodchk; s.branch_cycles = cycles_prev; s.branch_v0 = v0_prev;
    s.strtok_cursor = native_strtok_cursor;
    if (pcsx_backend_bios_state_check(&s, sizeof(s))) return -1;
    return SaveFuncs.write(f, &s, sizeof(s)) == (int)sizeof(s) ? 0 : -1;
}
int pcsx_backend_bios_state_restore(const void *buffer, size_t bytes)
{
    PcsxNativeBiosState s;
    if (pcsx_backend_bios_state_check(buffer, bytes)) return -1;
    memcpy(&s, buffer, sizeof(s));
    memcpy(FDesc, s.desc, sizeof(FDesc)); memcpy(ffile, s.file, sizeof(ffile));
    nfile = s.next_file; memcpy(cdir, s.directory, sizeof(cdir)); card_io_delay = s.card_delay;
    floodchk = s.log_history; cycles_prev = s.branch_cycles; v0_prev = s.branch_v0;
    native_strtok_cursor = s.strtok_cursor;
    return 0;
}
'''
out.write_text("/* Native adaptation; see prepare_bios.py and upstream.json. */\n" + text)
print("Pinned HLE Load/ROM boot/no-terminal retained; typed service metadata and bounded guest strtok continuation exposed")
