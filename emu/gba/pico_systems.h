#ifndef PICO_SYSTEMS_H
#define PICO_SYSTEMS_H

/* Console type of a ROM entry - which core plays it and which badge the card
 * shows. Ordered GB, GBC, GBA (see GBA_CONSOLE_* -> logo asset keys). */
enum {
	GBA_CONSOLE_GB      = 0,   /* /roms/gb      *.gb            - gambatte, forced GB mode (other folder names: sd_fat.c) */
	GBA_CONSOLE_GBC     = 1,   /* /roms/gbc     *.gbc           - gambatte, CGB mode */
	GBA_CONSOLE_GBA     = 2,   /* /roms/gba     *.gba           - gpSP */
	GBA_CONSOLE_SNES    = 3,   /* /roms/snes    *.sfc/.smc      - snes9x */
	GBA_CONSOLE_GENESIS = 4,   /* /roms/genesis *.md/.gen/.bin/.smd - Genesis-Plus-GX (Mega Drive) */
	GBA_CONSOLE_SMS     = 5,   /* /roms/sms     *.sms           - Genesis-Plus-GX (Master System) */
	GBA_CONSOLE_GG      = 6,   /* /roms/gg      *.gg            - Genesis-Plus-GX (Game Gear) */
	GBA_CONSOLE_SG      = 7,   /* /roms/sg      *.sg            - Genesis-Plus-GX (SG-1000) */
	GBA_CONSOLE_NES     = 8,   /* /roms/nes     *.nes/.unf/.fds - armNES (NES, Famicom, Disk System) */
	GBA_CONSOLE_LYNX    = 9,   /* /roms/lynx *.lnx/.o - Handy */
	GBA_CONSOLE_PCE     = 10,  /* /roms/pce *.pce - HuCard */
	GBA_CONSOLE_PCECD   = 11,  /* /roms/pcecd *.cue - streamed CD */
	GBA_CONSOLE_NEO     = 12,  /* KPA: /roms/neo *.neo - Geolith, MVS/AES */
	GBA_CONSOLE_PS1     = 13,  /* KPA: /roms/ps1 unarchived EXE/ISO/CUE - PCSX */
	GBA_CONSOLE_SATURN  = 14,  /* KPA: /roms/saturn direct ISO/BIN/CUE */
	GBA_CONSOLE_COUNT
};

#endif
