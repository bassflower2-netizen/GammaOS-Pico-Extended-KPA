#!/usr/bin/env python3
"""Offline, deterministic assembly of the tested KPA card and separate LK image."""
import argparse
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import re
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path[:0] = [str(ROOT / "cores/yabause-pico"), str(ROOT / "tools/ayaneo/gba")]
import build_sdcard as card
from package_sd import prepare_saturn

LK = "lk_a_kpa_signed.img"
PREFIX = {"kpa": "Extended-KPA-", "arm": "Saturn-native-arm-linux-",
          "ps1": "PCSX-native-CPU-", "neo": "Geolith-native-engine-"}
EMPTY = ["sdcard/roms/" + n for n in card.ROM_DIRS + ["neo", "ps1", "saturn"]]
EMPTY += ["sdcard/" + d + "/" + mode for d in ("saves/neo", "states/neo", "states/neo/index")
          for mode in ("AES", "MVS")]


def require(test, why):
    if not test:
        raise ValueError(why)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def safe(name):
    p = PurePosixPath(name)
    require(name and not p.is_absolute() and ".." not in p.parts and str(p) == name and
            not re.search(r'[\\:*?"<>|\x00-\x1f]', name) and
            all(not part.endswith((" ", ".")) for part in p.parts), "invalid path " + name)
    return name


def archive(path, meta):
    require(path.stat().st_size == meta["bytes"] and meta["bytes"] <= 100*1024**2,
            "wrong size " + path.name)
    data = path.read_bytes()
    require(sha(data) == meta["sha256"], "wrong digest " + path.name)
    result, known = {}, set()
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        require(sum(i.file_size for i in z.infolist()) < 160*1024**2, "oversized archive")
        for i in z.infolist():
            name = safe(i.filename.rstrip("/"))
            require(name.casefold() not in known, "duplicate " + name)
            known.add(name.casefold())
            require((i.external_attr >> 28) in (0, 4, 8), "not a regular member " + name)
            if not i.is_dir():
                result[name] = z.read(i)
    return result


def raw_pack(data):
    tag, count, size = struct.unpack_from("<4sII", data)
    require(tag == b"SNSZ" and size == len(data)-12 and 0 < count <= card.RAW_MAX, "pack header")
    stream = zlib.decompressobj(-15)
    raw = stream.decompress(data[12:], count+1)
    require(stream.eof and not stream.unused_data and len(raw) == count, "pack size")
    return raw


def check_packs(sd, tmp):
    menu = {k[8:]: v for k, v in sd.items() if k.startswith("gammaos/") and k.endswith(".pack")}
    classic = tmp / "classic.bin"
    classic.write_bytes(raw_pack(menu["menu.pack"]))
    current = tmp / "current.pack"
    current.write_bytes(menu["current-960x640.pack"])
    subprocess.run([sys.executable, "-I", ROOT / "cores/geolith-pico/check_menu_assets.py",
                    current, classic], check=True)
    require(b"boot=sd" in sd["gammaos/boot.cfg"].splitlines(), "boot.cfg")
    language = json.loads((ROOT / "tools/ayaneo/pico_current/i18n/de.json").read_bytes())
    wanted = {}
    for key, value in language.items():
        forms = value if isinstance(value, dict) else {"other": value}
        for plural, text in forms.items():
            name = key if plural == "other" else key + "#" + plural
            token = 2166136261
            for octet in name.encode("utf-8"):
                token = ((token ^ octet) * 16777619) & 0xffffffff
            require(token not in wanted, "duplicate language key")
            wanted[token] = text
    for resolution in ("960x640", "960x720", "1280x960"):
        w, h = map(int, resolution.split("x"))
        for key in ("current", "current-igm", "lang-de"):
            raw = raw_pack(menu[f"{key}-{resolution}.pack"])
            tag, version, n, screen = struct.unpack_from("<4sIII", raw)
            require((tag, version, screen) == (b"PCUR", 1, w + (h << 16)), key + " screen")
            entries = {}
            for i in range(n):
                title, kind, _, _, _, off, size = struct.unpack_from("<32sHHHHII", raw, 16+48*i)
                title = title.split(b"\0")[0]
                require(title not in entries and off >= 16+48*n and off+size <= len(raw), key + " entry")
                entries[title] = (kind, raw[off:off+size])
            if key == "lang-de":
                kind, text = entries[b"strings"]
                count, = struct.unpack_from("<I", text)
                require(kind == 5 and 4+count*8 <= len(text), "language table")
                actual = {}
                for i in range(count):
                    token, pos = struct.unpack_from("<II", text, 4+8*i)
                    require(pos >= 4+8*count and pos < len(text), "language offset")
                    require(token not in actual, "duplicate language entry")
                    actual[token] = text[pos:text.index(0, pos)].decode("utf-8")
                require(actual == wanted, "German language pack differs from the checked source")
    return count


def validate(inputs, tmp):
    kpa, arm, ps1, neo = (inputs[name] for name in ("kpa", "arm", "ps1", "neo"))
    require(len(kpa[LK]) == 2097152 and all(k == LK or k.startswith("sdcard/") for k in kpa),
            "KPA firmware/card layout")
    sd = {k[7:]: data for k, data in kpa.items() if k.startswith("sdcard/")}
    require(not any(k.startswith("roms/") or
                    (k.startswith(("saves/", "states/")) and not k.endswith("/README.txt")) or
                    (k.startswith("bios/") and not k.startswith("bios/connsys/") and
                     k not in ("bios/README.txt", "bios/certs/roots.der")) for k in sd),
            "unexpected user data, BIOS or game")
    expected = {"cores/" + k + ".blob" for k in card.CORE_MAGIC} | {"cores/saturn.img", "cores/saturn.json"}
    require({k for k in sd if k.startswith("cores/")} == expected, "different core roster")
    for name in card.CORE_MAGIC:
        card.check_core(name, sd["cores/" + name + ".blob"])
    for sub, digest in [(line.split()[1], line.split()[0]) for line in
                        (ROOT / "tools/release/connsys/SHA256SUMS").read_text().splitlines() if line.strip()]:
        require(sha(sd["bios/connsys/" + sub]) == digest, sub)
    require(sd["cores/pcsx-rearmed-pico.blob"] == ps1["pcsx-flat-NOT-FOR-FLASHING.blob"], "PS1 binary")
    require(sd["cores/geolith-pico.blob"] == neo["geolith-probe-NOT-FOR-FLASHING.blob"], "Neo Geo binary")
    for item in ("COPYING", "upstream.json", "Shinonome-font-source-and-notice.h", "zlib-license-and-api.h",
                 "SHA256-header-and-notice.h", "SHA256-source-and-notice.c"):
        require(sd["licences/pcsx-rearmed-pico/" + item] == ps1[item], item)
    bundle = tmp / "arm"
    for path, data in arm.items():
        dest = bundle / safe(path)
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)
    for path, data in prepare_saturn(bundle).items():
        require(sd.get(path) == data, "not the same ARM bundle: " + path)
    words = check_packs(sd, tmp)
    descriptor = json.loads(sd["cores/saturn.json"])
    print(f"Checked {len(kpa)} original files, {len(card.CORE_MAGIC)} blobs, Saturn ARM {descriptor['identity_crc32']}, "
          f"PS1, Neo Geo, Classic, Current and {words} German strings.")
    return descriptor


def notices(folder, pins):
    result = {}
    for item in pins["files"]:
        name = safe(item["name"])
        data = (folder / name).read_bytes()
        header = f"blob {len(data)}\0".encode()
        require(hashlib.sha1(header + data).hexdigest() == item["sha"], "notice changed: " + name)
        dest = name if name.startswith(("fonts/", "GammaOS/")) else "cores/" + name
        require(dest not in result, "duplicate notice")
        result[dest] = data
    modules = pins["submodules"]
    require(len(modules) == 18, "submodule manifest")
    for module in modules:
        if module["path"].count("/") == 1:
            name = safe(module["path"])
            require(name + "/LICENSE" in result and name + "/THIRD_PARTY_NOTICES.md" in result, name)
            url = f'https://github.com/{module["repository"]}/tree/{module["sha"]}'
            result[name + "/SOURCE.txt"] = (url + "\n").encode()
    origin = f'https://github.com/{pins["repository"]}/tree/{pins["source_sha"]}/cores/'
    for name in ("geolith-pico", "pce-fast-pico", "ra-pico", "handy-pico"):
        result["cores/" + name + "/SOURCE.txt"] = (origin + name + "\n").encode()
    result["GammaOS/QUELLEN.json"] = (HERE / "notices.json").read_bytes()
    return {"sdcard/licences/" + name: data for name, data in result.items()}


def build(folder, notice_dir, output):
    # The input evidence belongs to the CI run, never to an unverified draft.
    if not __debug__:
        raise ValueError("use Python without -O")
    evidence = json.loads((folder / "build.json").read_bytes())
    pins = json.loads((HERE / "notices.json").read_bytes())
    commit = evidence["source_sha"]
    require(commit == pins["source_sha"] and re.fullmatch("[a-f0-9]{40}", commit), "source revision")
    require(len(evidence["runs"]) == 2 and all(r["conclusion"] == "success" and
            r["head_sha"] == commit for r in evidence["runs"]), "green CI for this source required")
    inputs = {}
    for key, prefix in PREFIX.items():
        info = evidence["artifacts"][key]
        require(info["name"].startswith(prefix) and info["head_sha"] == commit and
                info["run_id"] == evidence["runs"][0]["id"], "mixed artifacts")
        inputs[key] = archive(folder / (key + ".zip"), info)
    with tempfile.TemporaryDirectory() as d:
        descriptor = validate(inputs, Path(d))
    files = inputs["kpa"].copy()
    files["firmware/" + LK] = files.pop(LK)
    extra = notices(notice_dir, pins)
    require(not files.keys() & extra.keys(), "notice collision")
    files.update(extra)
    files["KPA-HARDWARETEST.md"] = (ROOT / "docs/autonomous-completion/KPA_HARDWARE_TESTPLAN.md").read_bytes()
    for name in ("LIESMICH.txt", "PRUEFEN.py", "TESTPROTOKOLL.txt"):
        files[name] = (HERE / name).read_bytes().replace(b"@SOURCE_SHA@", commit.encode())
    evidence["checked_files"] = len(files) + 1
    evidence["saturn"] = descriptor
    files["BUILD.json"] = (json.dumps(evidence, indent=2, sort_keys=True) + "\n").encode()
    files["SHA256SUMS"] = "".join(f"{sha(data)}  {name}\n" for name, data in sorted(files.items())).encode()
    directories = set(EMPTY)
    for name in [*EMPTY, *files]:
        directories.update(str(d) for d in PurePosixPath(safe(name)).parents if str(d) != ".")
    require(len({p.casefold() for p in [*directories, *files]}) == len(directories)+len(files), "FAT collision")
    dest = output / f"GammaOS-Pico-KPA-{commit[:7]}-ALPHA.zip"
    output.mkdir(parents=True, exist_ok=True)
    # Stored members, normalized dates and modes produce identical bytes without
    # depending on the host's deflater, filesystem order, or local time zone.
    with tempfile.TemporaryDirectory(dir=output) as temp:
        draft = Path(temp) / dest.name
        with zipfile.ZipFile(draft, "w", compression=zipfile.ZIP_STORED) as z:
            for name in sorted(directories) + sorted(files):
                directory = name in directories
                info = zipfile.ZipInfo(name + ("/" if directory else ""), (2026, 12, 31, 0, 0, 0))
                info.create_system = 3
                info.external_attr = (0o40755 << 16 | 16) if directory else (0o100644 << 16)
                z.writestr(info, b"" if directory else files[name])
        with zipfile.ZipFile(draft) as z:
            require(z.testzip() is None and all(z.read(k) == v for k, v in files.items()), "ZIP readback")
            require(all(z.getinfo(n + "/").is_dir() for n in EMPTY), "lost empty directory")
        digest = sha(draft.read_bytes())
        if dest.exists():
            require(sha(dest.read_bytes()) == digest, f"refusing to overwrite {dest}")
        else:
            draft.replace(dest)
    print(f"{len(files)} files, {len(EMPTY)} empty leaves, {dest.stat().st_size} bytes, "
          f"ARM {descriptor['image_sha256']}")
    print(f"{digest}  {dest.name}")
    return dest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inputs", type=Path, help="directory with kpa.zip, arm.zip, ps1.zip, neo.zip")
    parser.add_argument("notices", type=Path, help="local notice files as listed in notices.json")
    parser.add_argument("output", type=Path, help="destination directory")
    args = parser.parse_args()
    build(args.inputs, args.notices, args.output)
