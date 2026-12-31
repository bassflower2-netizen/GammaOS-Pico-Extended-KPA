#!/usr/bin/env python3
"""Build the GammaOS Pico SD card template for the LK (the LK owns only lk_a on the eMMC; everything
else lives on the card).

    build_sdcard.py <menu pack> <out dir> --core NAME=PATH ...

Writes <out dir>/:
    gammaos/boot.cfg     boot=sd (the LK starts the GammaOS Pico menu from this card)
    gammaos/menu.pack    "SNSZ" u32 rawlen u32 complen, then the raw-deflated menu pack
    cores/NAME.blob      each core given with --core (built in its own repository)
    bios/README.txt      where the optional GBA BIOS goes (its boot logo is the intro)
    roms/<system>/       one folder per system the menu lists
Copy the folder's contents to the root of a FAT32 or exFAT card.
"""
import argparse, os, shutil, struct, sys, tarfile, zlib
from pathlib import Path

SNES_MAGIC = 0x5A534E53                       # "SNSZ" little-endian
RAW_MAX = 0x51800000 - 0x50000000 - 2 * 1024 * 1024   # gba_snes_menu.c SNES_RAW_MAX
COMP_MAX = 8 * 1024 * 1024                    # gba_snes_menu.c SNES_COMP_MAX
# the core blob header: magic, version, entry, load size, total span (core_file.h)
CORE_MAGIC = {
    "armgba-pico": 0x41424743, "gpsp-pico": 0x41424743, "gambatte-pico": 0x31434247,
    "snes9x-pico": 0x31534E53, "armsnes-pico": 0x31534E53, "genesis-plus-gx-pico": 0x31474553,
    "armnes-pico": 0x3153454E,
    "ra-pico": 0x31414152,
    "handy-pico": 0x31584e4c,
    "pce-fast-pico": 0x31454350,
    "pcsx-rearmed-pico": 0x31585350,  # PSX1, ps1_blob_abi.h
    "geolith-pico": 0x314f4547,  # GEO1, geo_blob_abi.h
}
# the DRAM slot each core loads into (core_file_load's slot_size)
CORE_SLOT = {
    "armgba-pico": 0x400000, "gpsp-pico": 0x400000, "gambatte-pico": 0x800000,
    "snes9x-pico": 0x800000, "genesis-plus-gx-pico": 0x800000, "armnes-pico": 0x800000,
    "armsnes-pico": 0x1000000,  # the SNES slot and the Genesis one after it (snes_core_loader.c)
    "pce-fast-pico": 0x1000000,
    "pcsx-rearmed-pico": 0x1000000,
    "geolith-pico": 0x1000000,
    "handy-pico": 0x1000000, # experimental armSNES overlay
    "ra-pico": 0x100000,     # RetroAchievements: the image's part of its 4 MB (the rest is its heap)
}
ROM_DIRS = ["gb", "gbc", "gba", "snes", "genesis", "sms", "gg", "sg", "nes", "lynx", "pce", "pcecd"]

BOOT_CFG = ("# GammaOS Pico boot mode for this card.\n"
            "#   boot=sd       start the GammaOS Pico menu from this card\n"
            "#   boot=android  boot Android (hold SELECT at power on to come back)\n"
            "boot=sd\n")
BIOS_README = ("Put the Game Boy Advance BIOS here as gba_bios.bin (16384 bytes): copy your own\n"
               "console's. GBA games then run on Nintendo's own BIOS, with its boot logo and chime\n"
               "and the exact routines the games were made against. Without it armGBA's built-in\n"
               "replacement BIOS runs them, not every game the same way, and its own splash is the\n"
               "intro. gpSP (when armGBA is not in cores/, or chosen in the in-game menu) needs this\n"
               "file. The BIOS is Nintendo's and is not included.\n"
               "\n"
               "connsys/ holds the firmware of the consoles' Wi-Fi and Bluetooth chip, the same\n"
               "files their stock Android loads (both consoles' sets: each uses its own). certs/\n"
               "holds the trusted roots HTTPS connections are checked against. Both come with each\n"
               "release and are replaced by it; leave them as they are.\n")


def check_core(name, data):
    if name not in CORE_MAGIC:
        sys.exit("unknown core %s (known: %s)" % (name, ", ".join(sorted(CORE_MAGIC))))
    if len(data) < 20:
        sys.exit("%s: too short for a core" % name)
    magic, ver, entry, load, span = struct.unpack("<5I", data[:20])
    if magic != CORE_MAGIC[name]:
        sys.exit("%s: magic 0x%08x, expected 0x%08x" % (name, magic, CORE_MAGIC[name]))
    if name == "pce-fast-pico" and (ver != 2 or entry % 4 or load != len(data)):
        sys.exit("pce-fast-pico: expected complete ABI 2 image")
    if name == "handy-pico" and (ver != 2 or entry % 4 or load != len(data)):
        sys.exit("handy-pico: expected complete ABI 2 image and aligned entry")
    if name == "geolith-pico" and (ver != 3 or entry % 4 or load != len(data)):
        sys.exit("geolith-pico: expected complete ABI 3 image and aligned entry")
    if name == "pcsx-rearmed-pico" and (ver != 8 or entry % 4 or load != len(data)):
        sys.exit("pcsx-rearmed-pico: expected complete ABI 8 image and aligned entry")
    # the LK accepts a file up to 16 bytes short of the load size (the dropped end pad)
    if not (20 <= entry < load <= span <= CORE_SLOT[name]) or len(data) + 16 < load:
        sys.exit("%s: header sizes do not fit (entry 0x%x load 0x%x span 0x%x file 0x%x slot 0x%x)" %
                 (name, entry, load, span, len(data), CORE_SLOT[name]))
    return ver


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("pack", help="the raw menu pack (pack_snes.py output)")
    ap.add_argument("out", help="the card template folder (emptied first)")
    ap.add_argument("--core", action="append", default=[], metavar="NAME=PATH")
    ap.add_argument("--saturn-bundle", help="complete QEMU-tested ARM Saturn artifact directory")
    a = ap.parse_args()

    pack = open(a.pack, "rb").read()
    if not 0 < len(pack) <= RAW_MAX:
        sys.exit("menu pack is %d bytes, the menu takes at most %d" % (len(pack), RAW_MAX))
    co = zlib.compressobj(9, zlib.DEFLATED, -15)   # raw deflate (no zlib header)
    comp = co.compress(pack) + co.flush()
    if len(comp) > COMP_MAX:
        sys.exit("menu pack deflates to %d bytes, the menu takes at most %d" % (len(comp), COMP_MAX))

    # Validate all supplied cores before replacing the destination tree.
    cores = {}
    for spec in a.core:
        name, sep, path = spec.partition("=")
        if not sep or not path or name in cores:
            sys.exit("invalid or duplicate core specification: " + spec)
        data = open(path, "rb").read()
        cores[name] = (data, check_core(name, data))

    saturn = {}
    if a.saturn_bundle:
        sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "cores/yabause-pico"))
        from package_sd import prepare_saturn
        try:
            saturn = prepare_saturn(a.saturn_bundle)
        except (ValueError, OSError, EOFError, tarfile.TarError) as error:
            sys.exit(str(error))

    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    for d in ["gammaos", "cores", "bios"] + ["roms/" + r for r in ROM_DIRS]:
        os.makedirs(os.path.join(a.out, d))
    with open(os.path.join(a.out, "gammaos", "menu.pack"), "wb") as f:
        f.write(struct.pack("<III", SNES_MAGIC, len(pack), len(comp)) + comp)
    with open(os.path.join(a.out, "gammaos", "boot.cfg"), "w", newline="\n") as f:
        f.write(BOOT_CFG)
    with open(os.path.join(a.out, "bios", "README.txt"), "w", newline="\n") as f:
        f.write(BIOS_README)
    # Lynx now has a dedicated dispatcher.
    if any(spec.startswith("handy-pico=") for spec in a.core):
        with open(os.path.join(a.out, "bios", "README.txt"), "a", newline="\n") as f:
            f.write("\nAtari Lynx: optional lynxboot.img (512 bytes, not included).\n"
                    "Place complete headered .lnx or BS93 .o homebrew in /roms/lynx. Experimental hardware test.\n")
    if any(spec.startswith("pce-fast-pico=") for spec in a.core):
        with open(os.path.join(a.out, "bios", "README.txt"), "a", newline="\n") as f:
            f.write("\nPC Engine: .pce HuCards in /roms/pce; no BIOS needed. CD: /roms/pcecd/*.cue with track files in the same directory, unarchived. Supply your own /bios/syscard3.pce (256 KiB, optional 512-byte header). CHD not enabled; hardware untested.\n")
    if "geolith-pico" in cores:
        os.makedirs(os.path.join(a.out, "roms", "neo"))
        # Match the native geo_sd_save_paths/index namespaces. Per-cartridge
        # hashed subdirectories and actual save files are made by the core.
        for mode in ("MVS", "AES"):
            for directory in ("saves/neo", "states/neo", "states/neo/index"):
                os.makedirs(os.path.join(a.out, directory, mode))
        with open(os.path.join(a.out, "bios", "README.txt"), "a", newline="\n") as f:
            f.write("\nNeo Geo EXPERIMENTAL: plain .neo files in /roms/neo, no archives.\n"
                    "KPA: Choose MVS/AES in Settings before launch. Supply your own BIOS archives\n"
                    "aes.zip / neogeo.zip in /bios. Manual states and automatic suspend are mode-separated.\n"
                    "Persistent saves: /saves/neo/MVS or AES; manual and suspend states: /states/neo/MVS or AES.\n"
                    "The index under /states/neo/index connects native states to the menu.\n"
                    "No ROMs or BIOS are included. Hardware untested.\n")
    if "pcsx-rearmed-pico" in cores:
        os.makedirs(os.path.join(a.out, "roms", "ps1"))
        os.makedirs(os.path.join(a.out, "saves", "ps1"))
        with open(os.path.join(a.out, "saves", "ps1", "README.txt"), "w", newline="\n") as f:
            f.write("PS1 experimental HLE launch: unarchived EXE/ISO/CUE in /roms/ps1.\n"
                    "BIN tracks belong beside their CUE; archives, CHD and subfolders are not enabled.\n"
                    "Choose NTSC/PAL and timing before Start. No real BIOS is included or required.\n"
                    "Card 1/2: Off, Use saved (raw 128 KiB CARD1.MCD/CARD2.MCD here), or explicit New.\n"
                    "Save cards and automatic CD exit/poweroff write shared card images; New authorizes replacement.\n"
                    "CD exit/Power: save cards, capture current state, write SUSPEND.PS1, then publish launch options.\n"
                    "Resume on boot/open uses those options and saved cards; hold B at launch for a fresh game.\n"
                    "Resume requires the exact core build, media/profile and matching card images; never creates cards.\n"
                    "Failed save/close stays paused: retry exit/poweroff or explicitly discard; state changes are blocked.\n"
                    "Discard invalidates the automatic profile; a failed invalidation stays paused for retry.\n"
                    "CD menu: Capture temporary snapshot, select State slot 1..10, then Save snapshot to slot.\n"
                    "Release temporary snapshot before Load slot or a new capture; saved slot files remain.\n"
                    "Save cards explicitly before loading; exact build/profile and matching card images are required.\n"
                    "Write failure retains the snapshot for retry. Automatic suspend never writes manual slots.\n"
                    "EXE launches have no snapshots or automatic resume. PS1 screenshot Suspend Point List is not enabled.\n"
                    "Hardware and general game compatibility remain untested.\n")
    for name, (data, ver) in cores.items():
        with open(os.path.join(a.out, "cores", name + ".blob"), "wb") as f:
            f.write(data)
        print("  cores/%s.blob  %d bytes, ABI %d" % (name, len(data), ver))
    if saturn:
        os.makedirs(os.path.join(a.out, "roms", "saturn"))
        for name, data in saturn.items():
            dest = Path(a.out) / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
        with open(os.path.join(a.out, "bios", "README.txt"), "a", newline="\n") as f:
            f.write("\nSaturn: explicitly selected 512 KiB /bios/*.bin; no BIOS included.\n"
                    "ISO/BIN/CUE: /roms/saturn. Manual slots and separate suspend: /states/saturn.\n"
                    "See /saves/saturn/README.txt, /states/saturn/README.txt and /licences/yabause-pico.\n")
        print("  cores/saturn.img  %d bytes, checked ARM flat ABI 1" % len(saturn['cores/saturn.img']))
    print("  gammaos/menu.pack  %d bytes (%d raw)" % (12 + len(comp), len(pack)))


if __name__ == "__main__":
    main()
