"""SPDX-License-Identifier: GPL-2.0-or-later; malformed real production ELF tests."""
from pathlib import Path
import struct
import sys
import tempfile
from pack_image import pack

original = Path(sys.argv[1]).read_bytes()
bits = 32 if original[4] == 1 else 64
phoff = struct.unpack_from('<I' if bits == 32 else '<Q', original, 28 if bits == 32 else 32)[0]
phsize = 32 if bits == 32 else 56
shoff = struct.unpack_from('<I' if bits == 32 else '<Q', original, 32 if bits == 32 else 40)[0]
shsize = 40 if bits == 32 else 64
shnum = struct.unpack_from('<H', original, 48 if bits == 32 else 60)[0]
cases = [(0,b'FAIL'), (4,b'\0'), (5,b'\2'), (6,b'\2'), (16,struct.pack('<H',2)),
         (18,struct.pack('<H',0)), (36 if bits == 32 else 48,struct.pack('<I',0xffffffff))]
# A truncated file and corrupt section table must never yield a partial image.
mutations = [original[:63], original[:-1]]
for offset, replacement in cases:
    value = bytearray(original);value[offset:offset+len(replacement)] = replacement;mutations.append(value)
for i in range(struct.unpack_from('<H', original, 44 if bits == 32 else 56)[0]):
    off = phoff+i*phsize
    if struct.unpack_from('<I',original,off)[0] == 1:
        value = bytearray(original)
        struct.pack_into('<I',value,off+(24 if bits == 32 else 4),7)  # W+X
        mutations.append(value);break
for i in range(shnum):
    off = shoff+i*shsize
    typ = struct.unpack_from('<I',original,off+4)[0]
    if typ in (4,9):
        data = struct.unpack_from('<I' if bits == 32 else '<Q',original,off+(16 if bits == 32 else 24))[0]
        value=bytearray(original)
        struct.pack_into('<I' if bits == 32 else '<Q',value,data+(4 if bits == 32 else 8),1)  # symbolic, not relative
        mutations.append(value);break
with tempfile.TemporaryDirectory() as temporary:
    root=Path(temporary)
    for i, value in enumerate(mutations):
        source=root/f'bad-{i}.elf';source.write_bytes(value);dest=root/f'out-{i}'
        try:
            pack(source,dest)
        except (ValueError,struct.error):
            assert not dest.exists(), 'invalid ELF published partial files'
        else:
            raise AssertionError(f'accepted corrupt production ELF case {i}')
print(f'Saturn flat packer rejected {len(mutations)} malformed real ELF identity/type/segment/section/fixup cases without publishing images')
