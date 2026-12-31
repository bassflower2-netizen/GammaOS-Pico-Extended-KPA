"""SPDX-License-Identifier: GPL-2.0-or-later
Prepare the exact QEMU-tested ARM flat module and corresponding source for SD.
All inputs are read and validated before build_sdcard replaces its output tree.
Build CRC/SHA identify bytes; they do not authenticate executable code.
"""
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import re
import struct
import tarfile
import zlib

IMAGE = 'saturn-flat-NOT-FOR-FLASHING.image'
ELF = 'saturn-production-NOT-FOR-FLASHING.so'
SOURCE = 'corresponding-source-NOT-FOR-FLASHING.tar.gz'
MAX_IMAGE = 16 * 1024 * 1024
MAX_SOURCE = 64 * 1024 * 1024
GUIDE = ("Saturn experimental software integration: select a game from both menu themes.\n"
         "The ARM module is /cores/saturn.img; /cores/saturn.json selects this exact build.\n"
         "Launch options require explicit BIOS selection: your own exactly 512 KiB /bios/*.bin (up to 16).\n"
         "Choose PAL/NTSC, optional 1/4 MiB RAM cartridge and internal backup Off/Load saved/New blank.\n"
         "Unarchived ISO/BIN/CUE files belong directly in /roms/saturn; CUE tracks stay beside the CUE.\n"
         "No BIOS, ROM or disc images are included. Archives, CHD and exFAT are not enabled for Saturn.\n"
         "Per-game internal backup: /saves/saturn/<full media filename without extension>.bkr (64 KiB).\n"
         "Load saved refuses missing/short data; New blank overwrites that backup when changed data is saved or on exit.\n"
         "Menu: pause/resume, retained BIOS reset, controls, backup save, brightness/volume, checked exit or explicit discard.\n"
         "A failed save/close stays in the game menu for retry or discard; memory is retained until successful close.\n"
         "Reset keeps dirty internal backup in RAM; failed reset parks frames for backup/exit recovery.\n"
         "Ten manual slots (0-9) and a separate suspend state use two checked FAT16/32 banks per game in /states/saturn.\n"
         "Exit and power-off save suspend before closing; the resume settings can reopen it. Hold B for a fresh launch.\n"
         "Classic offers the separate suspend card, Current the Resume tab; the common in-game menu has all ten slots.\n"
         "State files require this exact core build, BIOS, disc and launch options. Backup is not a full game state.\n"
         "Corresponding source and notices: /licences/yabause-pico. Hardware/performance untested.\n")

STATE_GUIDE = ("Full Saturn save states, not the separate 64 KiB internal backup.\n"
               "The menu manages slots 0-9 and one independent suspend point per game.\n"
               "Two alternating files retain the newest and previous generation; do not rename a single bank.\n"
               "Keep both files when making a backup. A new game path has a different slot identity.\n"
               "States are same-build only: keep the exact core, BIOS, disc and launch options.\n"
               "A state may occupy up to 16 MiB plus a small header; allow at least 353 MiB per game for all 22 banks.\n"
               "Saving a replacement needs free space for another complete state before the old bank is freed.\n"
               "Do not remove the SD card or power off during a write. No BIOS or game media is included.\n")


def require(ok, message):
    if not ok:
        raise ValueError('Saturn SD package: ' + message)


def read(path, maximum, empty=False):
    with Path(path).open('rb') as f:
        data = f.read(maximum + 1)
    require(len(data) <= maximum and (empty or data), 'missing/oversized input ' + Path(path).name)
    return data


def sha(data):
    return hashlib.sha256(data).hexdigest()


def sums(data):
    result = {}
    for line in data.decode('ascii').splitlines():
        match = re.fullmatch(r'([0-9a-f]{64})  ([A-Za-z0-9_.-]+)', line)
        require(match and match[2] not in result, 'invalid SHA256 manifest')
        result[match[2]] = match[1]
    return result


def check_image(data, layout):
    require(len(data) >= 64 and len(data) <= MAX_IMAGE + 64 + 65536 * 8, 'flat file size')
    require(data[:8] == b'SATFLAT1', 'flat magic')
    fields = struct.unpack_from('<14I', data, 8)
    version, header, machine, bits, image, initialized, entry, count, records, payload, identity, abi, r0, r1 = fields
    require((version, header, machine, bits, abi, r0, r1) == (1, 64, 40, 32, 1, 0, 0), 'ARM32 flat ABI/target')
    require(0 < image <= MAX_IMAGE and image % 32 == 0 and 0 < initialized <= image and
            0 < entry < initialized and 0 < count <= 65536 and records == 64 and
            payload == 64 + count * 8 and payload + initialized == len(data), 'flat bounds')
    checked = data[:48] + bytes(4) + data[52:]
    require(zlib.crc32(checked) == identity, 'flat CRC')
    previous = -4
    for offset in range(records, payload, 8):
        target, addend = struct.unpack_from('<II', data, offset)
        require(target % 4 == 0 and target + 4 <= initialized and target >= previous + 4 and
                addend < image, 'flat relative fixup')
        previous = target
    expected = dict(version=version, machine=machine, pointer_bits=bits, image_bytes=image,
                    data_bytes=initialized, entry_offset=entry, relocations=count,
                    identity_crc32=f'{identity:08x}', image_sha256=sha(data))
    require(isinstance(layout, dict) and all(type(layout.get(k)) is type(v) and layout[k] == v
            for k, v in expected.items()), 'layout/build identity mismatch')
    require(isinstance(layout.get('elf_sha256'), str) and
            re.fullmatch('[0-9a-f]{64}', layout['elf_sha256']), 'ELF identity')
    return expected


def check_source(data, upstream, copying):
    pinned = {entry['path']: entry for entry in upstream['files']}
    require(len(pinned) == 1226, 'pinned source inventory')
    seen, sdk, port = set(), set(), None
    total = 0
    with tarfile.open(fileobj=io.BytesIO(data), mode='r|gz') as archive:
        for item in archive:
            path = PurePosixPath(item.name)
            require(not path.is_absolute() and '..' not in path.parts and str(path) == item.name,
                    'source archive path')
            require(item.isdir() or item.isfile(), 'source archive member type')
            if item.isdir():
                continue
            require(item.name not in seen and item.size <= 16 * 1024 * 1024, 'duplicate/oversized source')
            seen.add(item.name)
            total += item.size
            require(total <= 128 * 1024 * 1024 and len(seen) <= 4096, 'source archive extent')
            require(path.suffix.lower() not in {'.bin', '.rom', '.iso', '.cue', '.chd', '.neo'}, 'media in source')
            content = archive.extractfile(item).read()
            require(len(content) == item.size, 'short source member')
            if item.name.startswith('upstream/'):
                name = item.name[len('upstream/'):]
                require(name in pinned, 'unlisted upstream source')
                entry = pinned[name]
                git = hashlib.sha1(b'blob ' + str(len(content)).encode() + b'\0' + content).hexdigest()
                require(git == entry['sha'] and item.mode & 0o777 == int(entry['mode'], 8) & 0o777,
                        'upstream source/mode mismatch')
                if name == 'yabause/COPYING':
                    require(content == copying, 'GPL notice mismatch')
            elif item.name.startswith('cores/yabause-pico/'):
                sdk.add(path.name)
                if path.name == 'README.md':
                    port = content
                if path.name == 'upstream.json':
                    require(json.loads(content) == upstream, 'source inventory mismatch')
    require(all('upstream/' + name in seen for name in pinned), 'incomplete pinned source')
    require({'README.md', 'upstream.json', 'build_native.sh', 'build_production.sh', 'prepare_source.py',
             'pack_image.py', 'image.c', 'image_fat.c', 'lk_api.c'} <= sdk and port, 'incomplete port source')
    require({'emu/saturn/saturn_session.c', 'emu/saturn/saturn_session.h',
             'emu/saturn/saturn_kpa_owner.c', 'emu/saturn/saturn_kpa_owner.h',
             'emu/saturn/saturn_state_file.c', 'emu/saturn/saturn_state_file.h', 'emu/gba/fat_wr.c', 'emu/gba/fat_wr.h',
             'emu/gba/emu_ownership.c', 'emu/gba/core_file.c', 'include/stdint.h'} <= seen,
            'incomplete platform session source')
    return port


def prepare_saturn(bundle):
    bundle = Path(bundle)
    prod = bundle / 'production'
    data = read(prod / IMAGE, MAX_IMAGE + 64 + 65536 * 8)
    layout_bytes = read(prod / 'flat-layout.json', 16384)
    layout = json.loads(layout_bytes)
    descriptor = check_image(data, layout)
    elf = read(prod / ELF, 32 * 1024 * 1024)
    require(len(elf) >= 52 and elf[:7] == b'\x7fELF\x01\x01\x01' and
            struct.unpack_from('<HHI', elf, 16) == (3, 40, 1) and
            struct.unpack_from('<I', elf, 36)[0] == 0x05000200 and sha(elf) == layout['elf_sha256'],
            'ARM EABI5 soft-float ELF/build mismatch')
    require(not read(prod / 'production-imports.txt', 16384, empty=True).strip(), 'unresolved production imports')
    exports = read(prod / 'production-exports.txt', 16384).decode('ascii').splitlines()
    require(len(exports) == 1 and re.fullmatch(r'[0-9a-f]+ T saturn_lk_get_api', exports[0]), 'public API export')
    require(int(exports[0].split()[0], 16) == descriptor['entry_offset'], 'public API entry mismatch')
    production_sums = sums(read(prod / 'production-SHA256SUMS', 16384))
    require(production_sums.get(IMAGE) == sha(data) and production_sums.get(ELF) == sha(elf), 'production SHA256 mismatch')
    source = read(bundle / SOURCE, MAX_SOURCE)
    require(sums(read(bundle / 'SHA256SUMS', 16384)).get(SOURCE) == sha(source), 'corresponding source SHA256 mismatch')
    upstream_bytes = read(bundle / 'upstream.json', 512 * 1024)
    upstream = json.loads(upstream_bytes)
    pinned = json.loads(Path(__file__).with_name('upstream.json').read_bytes())
    require(upstream == pinned, 'different upstream revision/inventory')
    copying = read(bundle / 'COPYING', 128 * 1024)
    port = check_source(source, upstream, copying)
    descriptor.update(elf_sha256=sha(elf), api_version=2, path='/cores/saturn.img',
                      source_sha256=sha(source), upstream_commit=upstream['commit'])
    notices = 'licences/yabause-pico/'
    files = {'cores/saturn.img': data,
             'cores/saturn.json': (json.dumps(descriptor, indent=2) + '\n').encode(),
             notices + SOURCE: source, notices + 'COPYING': copying,
             notices + 'PORT.md': port, notices + 'upstream.json': upstream_bytes,
             notices + 'flat-layout.json': layout_bytes,
             'saves/saturn/README.txt': GUIDE.encode(),
             'states/saturn/README.txt': STATE_GUIDE.encode()}
    # Paths are relative to the SD root, so sha256sum -c works from that root.
    files[notices + 'SHA256SUMS'] = ''.join(f'{sha(content)}  {name}\n' for name, content in
                                          sorted(files.items())).encode()
    return files
