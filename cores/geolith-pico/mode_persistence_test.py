"""Compile the actual platform field read/write functions in a host harness."""
from pathlib import Path
import os
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / "platform/common/pico/ayaneo_settings.inc").read_text()


def function(name):
    match = re.search(r"^(?:static )?(?:void|int)\s+" + name + r"\([^;]*?\)\s*\{", source, re.M)
    assert match, name
    depth, end = 1, match.end()
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[match.start():end]


prefix = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define AYANEO_RESUME_MAGIC 0x52455355u
static int s_resume_on_boot, s_resume_set, s_rewind_on, s_menu_colour;
static int s_resume_on_open, s_intro_on_resume, s_menu_theme, s_menu_lang;
static int s_tz_q, s_clock12, s_nes_aspect, s_nes_filter, s_nes_region, s_nes_slot;
static unsigned char s_cpu_manual[5], s_neo_mode;
static int s_ff_cap;
static char s_resume_name[100];
static unsigned rd32(const unsigned char *p) {
    return p[0]|((unsigned)p[1]<<8)|((unsigned)p[2]<<16)|((unsigned)p[3]<<24);
}
static void wr32(unsigned char *p,unsigned n) {
    for(unsigned i=0;i<4;i++) p[i]=(unsigned char)(n>>(8*i));
}
static void ayaneo_set_ff_cap(int n) { s_ff_cap=n; }
'''
main = r'''
int main(void) {
    unsigned char bytes[193]={0};
    s_cpu_manual[4]=7;s_ff_cap=10;
    ayaneo_set_neo_mode(1);resume_fields_write(bytes);
    assert(bytes[190]==0x97 && bytes[191]==0x8a && !bytes[192]);
    s_neo_mode=0;s_cpu_manual[4]=0;resume_fields_read(bytes,192);
    assert(ayaneo_get_neo_mode()==1 && s_cpu_manual[4]==7 && s_ff_cap==10);
    ayaneo_set_neo_mode(0);resume_fields_write(bytes);assert(bytes[190]==0x87);
    s_neo_mode=1;resume_fields_read(bytes,192);assert(!ayaneo_get_neo_mode());
    /* A pre-Neo settings byte preserves the NES clock and defaults to MVS. */
    bytes[190]=0x85;s_neo_mode=1;resume_fields_read(bytes,192);
    assert(!ayaneo_get_neo_mode() && s_cpu_manual[4]==5);
    ayaneo_set_neo_mode(1);resume_fields_read(bytes,190);
    assert(ayaneo_get_neo_mode()==1); /* old, short blocks do not read past len */
    ayaneo_set_neo_mode(99);assert(!ayaneo_get_neo_mode());
    puts("Neo Geo AES/MVS persistence and legacy NES settings isolation passed");
}
'''
unit = prefix + "\n".join(function(n) for n in (
    "ayaneo_get_neo_mode", "ayaneo_set_neo_mode", "resume_fields_write", "resume_fields_read")) + main
with tempfile.TemporaryDirectory() as work:
    path = Path(work) / "mode.c"
    path.write_text(unit)
    program = str(Path(work) / "mode")
    subprocess.run([os.environ.get("CC", "cc"), "-std=c99", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=undefined", str(path), "-o", program], check=True)
    subprocess.run([program], check=True)
