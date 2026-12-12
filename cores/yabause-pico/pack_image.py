"""SPDX-License-Identifier: GPL-2.0-or-later
Extract a closed little-endian ARM32/x86-64 ELF into checked relative flat data.
No external ELF Python package, native loader or ROM/BIOS input is used.
"""
import hashlib
import json
from pathlib import Path
import struct
import sys
import zlib


def pack(source, destination):
    elf = Path(source).read_bytes()
    def require(ok, message):
        if not ok:
            raise ValueError(message)
    def read(fmt, offset):
        size = struct.calcsize('<'+fmt)
        require(0 <= offset <= len(elf)-size, 'ELF record outside file')
        return struct.unpack_from('<'+fmt, elf, offset)
    require(len(elf) >= 64 and elf[:4] == b'\x7fELF' and elf[5:7] == b'\x01\x01', 'ELF identity/endian/version')
    bits = {1: 32, 2: 64}.get(elf[4])
    require(bits in (32, 64), 'ELF class')
    eh = read('HHIIIIIHHHHHH' if bits == 32 else 'HHIQQQIHHHHHH', 16)
    kind, machine, version, _, phoff, shoff, elf_flags, ehsize, phsize, phnum, shsize, shnum, _ = eh
    require((bits, machine) in ((32, 40), (64, 62)) and kind == 3 and version == 1, 'closed production ELF target/type')
    require(elf_flags == (0x05000200 if bits == 32 else 0), 'ELF ABI flags (ARM EABI5 soft-float required)')
    require(ehsize == (52 if bits == 32 else 64) and phsize == (32 if bits == 32 else 56) and shsize == (40 if bits == 32 else 64), 'ELF record size')
    require(0 < phnum <= 32 and 0 < shnum <= 512, 'ELF record count')
    loads = []
    for i in range(phnum):
        p = read('IIIIIIII' if bits == 32 else 'IIQQQQQQ', phoff+i*phsize)
        if bits == 32:
            typ, off, va, pa, files, memory, flags, alignment = p
        else:
            typ, flags, off, va, pa, files, memory, alignment = p
        require(typ not in (3, 7), 'native interpreter/TLS segment')
        if typ != 1:
            continue
        require(files <= memory and off <= len(elf) and files <= len(elf)-off, 'load file bounds')
        require(pa == va and memory and va+memory <= 16*1024*1024, 'load memory bounds')
        require(alignment and not alignment & (alignment-1) and alignment <= 65536 and va % alignment == off % alignment, 'load alignment')
        require(not flags & ~7 and not (flags & 3 == 3), 'writable executable segment')
        loads.append((va, files, memory, off, flags))
    loads.sort()
    require(loads and loads[0][0] == 0, 'flat base must be zero')
    for before, after in zip(loads, loads[1:]):
        require(before[0]+before[2] <= after[0], 'overlapping load segments')
    memory_bytes = (max(v+m for v, f, m, o, fl in loads)+31) & ~31
    data_bytes = max(v+f for v, f, m, o, fl in loads)
    payload = bytearray(data_bytes)
    for va, files, memory, off, flags in loads:
        payload[va:va+files] = elf[off:off+files]
    sections = []
    for i in range(shnum):
        sh = read('IIIIIIIIII' if bits == 32 else 'IIQQQQIIQQ', shoff+i*shsize)
        _, typ, flags, addr, off, size, link, info, alignment, entsize = sh
        require(typ == 8 or off <= len(elf) and size <= len(elf)-off, 'section file bounds')
        sections.append((typ, flags, addr, off, size, link, entsize))
    def contained(address, length, flag=0, initialized=False):
        return any(fl & flag == flag and va <= address and address+length <= va+(f if initialized else m)
                   for va, f, m, off, fl in loads)
    exports = []
    relocations = []
    for typ, flags, addr, off, size, link, entsize in sections:
        if typ == 6:  # SHT_DYNAMIC
            step = 8 if bits == 32 else 16
            require(entsize == step and size % step == 0, 'dynamic record size')
            for i in range(0, size, step):
                tag, value = read('II' if bits == 32 else 'QQ', off+i)
                require(tag not in (1, 12, 13, 15, 22, 25, 26, 29, 32) and not (tag == 30 and value & 4), 'native runtime/startup dependency')
        if typ == 11:  # SHT_DYNSYM: exactly one defined public function
            step = 16 if bits == 32 else 24
            require(entsize == step and size % step == 0 and link < len(sections), 'dynamic symbol size/link')
            strings = sections[link]
            require(strings[0] == 3, 'dynamic symbol strings')
            names = elf[strings[3]:strings[3]+strings[4]]
            for i in range(0, size, step):
                sym = read('IIIBBH' if bits == 32 else 'IBBHQQ', off+i)
                if bits == 32:
                    name, value, nbytes, info, other, index = sym
                else:
                    name, info, other, index, value, nbytes = sym
                require(name < len(names), 'symbol name bounds')
                end = names.find(b'\0', name)
                require(end >= name, 'unterminated symbol name')
                text = names[name:end]
                if not text:
                    continue
                require(text == b'saturn_lk_get_api' and index and info == 0x12 and other == 0 and nbytes, 'unexpected export/import')
                require(contained(value & ~1 if bits == 32 else value, nbytes, 1, True), 'query outside executable data')
                exports.append(value)
        if typ in (4, 9) and flags & 2:  # allocated RELA/REL records
            step = (12 if bits == 32 else 24) if typ == 4 else (8 if bits == 32 else 16)
            require(entsize == step and size % step == 0, 'relocation size')
            for i in range(0, size, step):
                record = read(('IIi' if bits == 32 else 'QQq') if typ == 4 else ('II' if bits == 32 else 'QQ'), off+i)
                target, info = record[:2]
                require(info == (23 if bits == 32 else 8), 'non-relative or symbolic fixup')
                width = bits//8
                require(target % width == 0 and contained(target, width, 2, True), 'fixup destination not initialized writable data')
                addend = record[2] if typ == 4 else int.from_bytes(payload[target:target+width], 'little')
                require(contained(addend, 1), 'fixup addend outside image')
                relocations.append((target, addend))
    require(len(exports) == 1 and 0 < len(relocations) <= 65536, 'query/fixup count')
    relocations.sort()
    require(all(b[0] >= a[0]+bits//8 for a, b in zip(relocations, relocations[1:])), 'duplicate/overlapping fixups')
    records = b''.join(struct.pack('<II', *r) for r in relocations)
    header = b'SATFLAT1'+struct.pack('<14I', 1, 64, machine, bits, memory_bytes, data_bytes,
                                  exports[0], len(relocations), 64, 64+len(records), 0, 1, 0, 0)
    image = bytearray(header+records+payload)
    identity = zlib.crc32(image)
    struct.pack_into('<I', image, 48, identity)
    out = Path(destination)
    out.mkdir(parents=True, exist_ok=True)
    out.joinpath('saturn-flat-NOT-FOR-FLASHING.image').write_bytes(image)
    out.joinpath('flat-identity.h').write_text('/* Generated checked build identity; CRC is not authentication. */\n'
        f'#define SATURN_TEST_IMAGE_CRC UINT32_C(0x{identity:08x})\n')
    layout = dict(version=1, machine=machine, pointer_bits=bits, image_bytes=memory_bytes,
                  data_bytes=data_bytes, entry_offset=exports[0], relocations=len(relocations),
                  identity_crc32=f'{identity:08x}', elf_sha256=hashlib.sha256(elf).hexdigest(),
                  image_sha256=hashlib.sha256(image).hexdigest(), segments=loads)
    out.joinpath('flat-layout.json').write_text(json.dumps(layout, indent=2)+'\n')
    print(f'Saturn flat image packed: {bits}-bit, image={memory_bytes}, data={data_bytes}, fixups={len(relocations)}, identity={identity:08x}')
    return layout


if __name__ == '__main__':
    try:
        pack(*sys.argv[1:])
    except (ValueError, OSError, struct.error) as error:
        raise SystemExit(f'Saturn flat image rejected: {error}') from error
