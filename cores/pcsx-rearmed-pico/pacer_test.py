"""Compile the actual KPA display profile helpers with PLL register I/O hosted."""
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[2]
source = (root / "platform/common/pico/pico_dsi.inc").read_text()
board = (root / "platform/mt6785/ddp_dsi.c").read_text()


def function(name):
    match = re.search(r"^(?:static )?unsigned int " + name + r"\([^;]*?\)\s*\{", source, re.M)
    assert match, name
    depth, end = 1, match.end()
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[match.start():end]


macros = []
for name in ("REF_DR_KHZ", "LINE_CONST", "FIXED_LINES", "SCAN_LINES", "VFP_MAX", "1X_MIN_MILLI", "VFP_2X"):
    # KPA is the first board profile in this shared MT6785 source. Bind to
    # its actual definitions, and reject a moved/unsupported profile below.
    match = re.search(r"^#define AYANEO_DSI_" + name + r"\s+([^\n]+)", board, re.M)
    assert match, name
    macros.append(match.group(0))

prefix = r'''
#include <assert.h>
#include <stdio.h>
#define KONKR_KPA 1
static volatile unsigned g_pace_fps_milli = 59727, g_vsync_div = 1;
static unsigned clock_khz, writes;
static unsigned ayaneo_dsi_set_dr_khz(unsigned khz) {
    assert(khz >= 250001 && khz <= 999999); clock_khz = khz; ++writes; return 1;
}
unsigned int ayaneo_dsi_default_vfp(void);
'''
main = r'''
int main(void) {
    assert(AYANEO_DSI_1X_MIN_MILLI > 50000 && AYANEO_DSI_1X_MIN_MILLI < 59817);
    static const unsigned fps[] = {60000, 59817, 50000, 49747};
    for (unsigned i = 0; i < 4; i++) {
        unsigned div = i < 2 ? 1 : 2, before = writes;
        unsigned vfp = ayaneo_dsi_vfp_for_fps(fps[i]);
        assert(writes == before + 1 && g_pace_fps_milli == fps[i] && g_vsync_div == div);
        assert(vfp == (div == 2 ? AYANEO_DSI_VFP_2X : AYANEO_DSI_SCAN_LINES - AYANEO_DSI_FIXED_LINES));
        assert(clock_khz == dsi_dr_for_refresh(fps[i] * div, AYANEO_DSI_FIXED_LINES + vfp));
        before = writes; vfp = ayaneo_dsi_default_vfp();
        assert(writes == before + 1 && g_pace_fps_milli == 59727 && g_vsync_div == 1);
        assert(vfp == AYANEO_DSI_SCAN_LINES - AYANEO_DSI_FIXED_LINES);
        assert(clock_khz == dsi_dr_for_refresh(59727, AYANEO_DSI_FIXED_LINES + vfp));
    }
    puts("PS1 actual KPA pacing helper NTSC/PAL/fractional refresh/divider/PLL and default restoration passed");
    return 0;
}
'''
Path(sys.argv[1]).write_text(prefix + "\n".join(macros) + "\n" + "\n".join(function(n) for n in (
    "dsi_dr_for_refresh", "ayaneo_dsi_vfp_for_fps", "ayaneo_dsi_default_vfp")) + main)
