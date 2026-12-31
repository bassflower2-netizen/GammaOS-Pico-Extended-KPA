"""SPDX-License-Identifier: GPL-2.0-or-later
Exercise the real tested ARM bundle through the production SD-card entry point.
Only original generated C fixtures execute; no external BIOS/ROM is used.
"""
import argparse
import hashlib
import io
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import zlib

from package_sd import IMAGE, SOURCE, prepare_saturn

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser()
parser.add_argument('bundle', type=Path)
parser.add_argument('--execute-arm', action='store_true')
args = parser.parse_args()
expected = prepare_saturn(args.bundle)


def crc(data):
    data = bytearray(data)
    struct.pack_into('<I', data, 48, 0)
    struct.pack_into('<I', data, 48, zlib.crc32(data))
    return data


with tempfile.TemporaryDirectory() as work:
    work = Path(work)
    bundle, out, menu, legacy = work/'bundle', work/'card', work/'menu', work/'ra'
    shutil.copytree(args.bundle, bundle)
    menu.write_bytes(b'Original SD packaging fixture; no real media')
    legacy.write_bytes(struct.pack('<5I', 0x31414152, 1, 20, 512, 1024) + bytes(492))
    command = [sys.executable, str(root/'tools/ayaneo/gba/build_sdcard.py'), str(menu), str(out),
               '--core', f'ra-pico={legacy}']

    def invoke(saturn=True, ok=True):
        p = subprocess.run(command + (['--saturn-bundle', str(bundle)] if saturn else []),
                           capture_output=True, text=True, timeout=30)
        assert (p.returncode == 0) == ok, p.stdout + p.stderr

    invoke()
    for path, data in expected.items():
        assert (out/path).read_bytes() == data, path
    assert (out/'cores/ra-pico.blob').read_bytes() == legacy.read_bytes()
    assert not list((out/'roms/saturn').iterdir())
    assert [p.name for p in (out/'bios').iterdir()] == ['README.txt']
    assert [p.name for p in (out/'saves/saturn').iterdir()] == ['README.txt']
    assert [p.name for p in (out/'states/saturn').iterdir()] == ['README.txt']
    assert '22 banks' in (out/'states/saturn/README.txt').read_text()
    assert 'Manual slots and separate suspend: /states/saturn' in (out/'bios/README.txt').read_text()
    assert not (out/'cores/saturn.blob').exists()
    descriptor = json.loads((out/'cores/saturn.json').read_text())
    assert descriptor['path'] == '/cores/saturn.img' and descriptor['api_version'] == 2
    assert int(descriptor['identity_crc32'], 16) == struct.unpack_from('<I', expected['cores/saturn.img'], 48)[0]
    subprocess.run(['sha256sum', '-c', 'licences/yabause-pico/SHA256SUMS'], cwd=out,
                   check=True, capture_output=True, timeout=30)
    guide = (out/'saves/saturn/README.txt').read_text()
    assert 'both menu themes' in guide and 'BIOS selection' in guide and '512 KiB' in guide and 'No BIOS, ROM' in guide
    assert 'ISO/BIN/CUE' in guide and 'Ten manual slots (0-9)' in guide and 'separate suspend state' in guide and 'retained BIOS reset' in guide
    if args.execute_arm:
        # Re-execute the exact packaged bytes using the actual owner/session,
        # FAT16/32 BIOS reset, mixed CUE and original SH-2 machine fixtures.
        subprocess.run(['timeout', '120', 'qemu-arm', '-L', '/usr/arm-linux-gnueabi',
                        str(args.bundle.resolve()/'production/saturn-session-test'),
                        str(out/'cores/saturn.img')], check=True, timeout=125)
        subprocess.run(['timeout', '120', 'qemu-arm', '-L', '/usr/arm-linux-gnueabi',
                        str(args.bundle.resolve()/'production/saturn-worker-test'),
                        str(out/'cores/saturn.img'), 'normal'], check=True, timeout=125)
        subprocess.run(['timeout', '120', 'qemu-arm', '-L', '/usr/arm-linux-gnueabi',
                        str(args.bundle.resolve()/'production/saturn-lk-host-test'),
                        str(out/'cores/saturn.img'), 'normal'], check=True, timeout=125)
        subprocess.run(['timeout', '120', 'qemu-arm', '-L', '/usr/arm-linux-gnueabi',
                        str(args.bundle.resolve()/'production/saturn-card-host-test'),
                        str(out/'cores/saturn.img'), 'normal', str(out/'cores/saturn.json')], check=True, timeout=125)
    marker = out/'keep'
    marker.write_bytes(b'preserve prior card on invalid bundle')
    before = {str(p.relative_to(out)): p.read_bytes() for p in out.rglob('*') if p.is_file()}
    failures = 0

    def rejected(name, data):
        global failures
        path = bundle/name
        old = path.read_bytes()
        try:
            path.write_bytes(data)
            invoke(ok=False)
            after = {str(p.relative_to(out)): p.read_bytes() for p in out.rglob('*') if p.is_file()}
            assert before == after, name
            failures += 1
        finally:
            path.write_bytes(old)

    image_path = 'production/'+IMAGE
    image = (bundle/image_path).read_bytes()
    for offset, value in [(0, 0), (8, 2), (12, 63), (16, 62), (20, 64), (24, 0),
                          (24, 0x1000020), (24, 33), (28, 0), (32, 0), (32, 0xffffffff),
                          (36, 0), (36, 65537), (40, 65), (44, 64), (52, 0), (56, 1), (60, 1)]:
        data = bytearray(image)
        struct.pack_into('<I', data, offset, value)
        rejected(image_path, crc(data))
    for data in [image[:63], image[:-1], image+b'x', image[:-1]+bytes([image[-1]^1])]:
        rejected(image_path, data)
    for offset, value in [(64, 1), (64, 0xffffffff), (68, struct.unpack_from('<I', image, 24)[0]),
                          (72, struct.unpack_from('<I', image, 64)[0])]:
        data = bytearray(image)
        struct.pack_into('<I', data, offset, value)
        rejected(image_path, crc(data))
    layout = json.loads((bundle/'production/flat-layout.json').read_text())
    layout['image_sha256'] = '0'*64
    rejected('production/flat-layout.json', json.dumps(layout).encode())
    rejected('production/production-imports.txt', b' U malloc\n')
    rejected('production/production-exports.txt', b'00000004 T different_query\n')
    rejected('production/production-exports.txt', b'00000004 T saturn_lk_get_api\n')
    rejected('production/production-SHA256SUMS', b'0'*64+b'  '+IMAGE.encode()+b'\n')
    rejected('SHA256SUMS', b'0'*64+b'  '+SOURCE.encode()+b'\n')
    rejected('upstream.json', b'{}')
    rejected('COPYING', b'wrong notice')
    rejected(SOURCE, (bundle/SOURCE).read_bytes()[:-1])
    # Reach archive validation with a self-consistent outer checksum too.
    manifest_path = bundle/'SHA256SUMS'
    original_manifest = manifest_path.read_bytes()
    def rejected_source(data):
        try:
            manifest_path.write_text(hashlib.sha256(data).hexdigest()+'  '+SOURCE+'\n')
            rejected(SOURCE, data)
        finally:
            manifest_path.write_bytes(original_manifest)
    rejected_source(b'not a gzip source archive')
    stream = io.BytesIO()
    with tarfile.open(bundle/SOURCE, 'r:gz') as source, tarfile.open(fileobj=stream, mode='w:gz') as dest:
        for item in source:
            if item.name == 'upstream/yabause/AUTHORS':
                continue
            dest.addfile(item, source.extractfile(item) if item.isfile() else None)
    rejected_source(stream.getvalue())
    path = bundle/'production/flat-layout.json'
    path.rename(path.with_suffix('.missing'))
    try:
        invoke(ok=False)
        assert marker.exists() and (out/'cores/saturn.img').read_bytes() == image
        failures += 1
    finally:
        path.with_suffix('.missing').rename(path)
    invoke(saturn=False)
    assert (out/'cores/ra-pico.blob').read_bytes() == legacy.read_bytes()
    for p in ['cores/saturn.img', 'cores/saturn.json', 'roms/saturn', 'saves/saturn', 'states/saturn', 'licences/yabause-pico']:
        assert not (out/p).exists(), p
    assert 'Saturn' not in (out/'bios/README.txt').read_text()
print(f'Saturn exact ARM SD package, identity/source/notices, empty media, optional removal, {failures} rejected bundles and complete prior-output preservation passed')
