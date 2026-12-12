"""Check the actual generated packs consumed by both KPA menu themes."""
from pathlib import Path
import struct
import sys
import zlib

current = Path(sys.argv[1]).read_bytes()
magic, raw_size, packed_size = struct.unpack_from("<4sII", current)
assert magic == b"SNSZ" and len(current) == 12 + packed_size
raw = zlib.decompress(current[12:], -15)
assert len(raw) == raw_size and raw_size <= 0x01000000
magic, version, count, screen = struct.unpack_from("<4sIII", raw)
assert magic == b"PCUR" and version == 1
entries = {}
for i in range(count):
    name, kind, flags, width, height, offset, size = struct.unpack_from("<32sHHHHII", raw, 16 + 48 * i)
    name = name.split(b"\0", 1)[0].decode()
    assert offset + size <= len(raw)
    entries[name] = (kind, width, height, size)
for name in ("hw_neo", "logo_neo", "slogo_neo", "llogo_neo", "alogo_neo",
             "hw_ps1", "logo_ps1", "slogo_ps1", "llogo_ps1", "alogo_ps1", "hw_saturn", "logo_saturn", "slogo_saturn", "llogo_saturn", "alogo_saturn", "ic_system"):
    kind, width, height, size = entries[name]
    assert kind in (1, 2) and width and height and size

classic = Path(sys.argv[2]).read_bytes()
magic, version, size = struct.unpack_from("<III", classic)
assert magic == 0x534E4553 and version == 1 and size == len(classic)
resource_offset, resource_count, image_offset, image_count = struct.unpack_from("<IIII", classic, 24)
found = set()
for i in range(resource_count):
    hash_value, name_offset, kind, index = struct.unpack_from("<IIHH", classic, resource_offset + 12 * i)
    if not hash_value:
        continue
    name = classic[name_offset:classic.index(0, name_offset)].decode()
    if name in ("logo_neo", "logo_ps1", "logo_saturn"):
        assert kind == 2 and index < image_count
        width, height = struct.unpack_from("<HH", classic, image_offset + 12 * index)
        assert width and height
        found.add(name)
assert found == {"logo_neo", "logo_ps1", "logo_saturn"}
print("Neo Geo, PS1 and Saturn resources present in both generated menu packs")
