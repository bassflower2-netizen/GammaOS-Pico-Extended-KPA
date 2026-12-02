"""Empty synthetic FAT16/FAT32 cards; test content is created by the real writer."""
import struct
import sys

path, bits = sys.argv[1], int(sys.argv[2])
total, reserved, fat_sectors, roots = (32768, 1, 128, 512) if bits == 16 else (131072, 32, 1024, 0)
boot = bytearray(512)
boot[:3] = b"\xeb\x3c\x90"
boot[3:11] = b"NEOTEST "
struct.pack_into("<HBHBHHBHHHII", boot, 11, 512, 1, reserved, 1, roots,
                 total if total < 65536 else 0, 0xF8, fat_sectors if bits == 16 else 0,
                 32, 64, 0, total if total >= 65536 else 0)
if bits == 32:
    struct.pack_into("<IHHIHH", boot, 36, fat_sectors, 0, 0, 2, 1, 6)
boot[510:] = b"\x55\xaa"
fat = bytearray(fat_sectors * 512)
if bits == 16:
    struct.pack_into("<HH", fat, 0, 0xFFF8, 0xFFFF)
else:
    struct.pack_into("<III", fat, 0, 0x0FFFFFF8, 0xFFFFFFFF, 0x0FFFFFFF)
with open(path, "wb") as stream:
    stream.truncate(total * 512)
    stream.seek(0)
    stream.write(boot)
    stream.seek(reserved * 512)
    stream.write(fat)
