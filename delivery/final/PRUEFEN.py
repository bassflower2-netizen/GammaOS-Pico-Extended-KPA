#!/usr/bin/env python3
"""PicoOS KPA. Nur lesen. Keine Netzwerkverbindung und keine Gerätebefehle."""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import struct
import sys
import zlib

# German output must not depend on the host console code page (cp1252
# would corrupt umlauts and break downstream UTF-8 decoding).
try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass

ROOT = Path(__file__).resolve().parent
ROMS = "gb gbc gba snes genesis sms gg sg nes lynx pce pcecd neo ps1 saturn".split()
DIRS = ["roms/" + name for name in ROMS]
DIRS += [base + "/" + mode for base in ("saves/neo", "states/neo", "states/neo/index")
         for mode in ("AES", "MVS")]
REQUIRED = {"BUILD.json", "LIESMICH.txt", "PRUEFEN.py", "firmware/lk_a_kpa_signed.img",
            "sdcard/cores/saturn.img", "sdcard/cores/saturn.json", "sdcard/gammaos/menu.pack",
            "sdcard/gammaos/lang-de-960x640.pack", "sdcard/gammaos/current-960x640.pack",
            "sdcard/licences/yabause-pico/corresponding-source-NOT-FOR-FLASHING.tar.gz"}


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as source:
        for part in iter(lambda: source.read(1024 * 1024), b""):
            h.update(part)
    return h.hexdigest()


def member(base, name):
    rel = PurePosixPath(name)
    if not name or rel.is_absolute() or ".." in rel.parts or str(rel) != name or re.search(r'[\\:\x00-\x1f]', name):
        raise ValueError(f"Unzulässiger Pfad {name!r}")
    path = (base / name).resolve()
    path.relative_to(base)
    return path


def slot(path, expected_crc):
    """Prüft die beiden Dateihüllen. Die vollständige Prüfung bleibt beim Core."""
    match = re.fullmatch(r"([0-9a-f]{16})-([0-9s])([ab])\.sts", path.name.lower())
    if not match:
        raise ValueError("unbekannter Dateiname")
    key, label, bank = match.groups()
    index = 10 if label == "s" else int(label)
    with path.open("rb") as f:
        header = f.read(320)
        if len(header) != 320 or header[:8] != b"SATSLT02":
            raise ValueError("unbekanntes Format oder unvollständiger Kopf")
        if zlib.crc32(header[:316]) != struct.unpack_from("<I", header, 316)[0]:
            raise ValueError("Prüfsumme des Dateikopfs weicht ab")
        size, length, image, number, game, generation, crc, reserved = struct.unpack_from("<IIIIQQII", header, 8)
        if (size != 320 or number != index or not game or game != int(key, 16) or
                not generation or reserved or not 68 <= length <= 16*1024*1024):
            raise ValueError("Slot, Pfadkennung oder Größe unplausibel")
        if image != expected_crc:
            raise ValueError(f"andere Core-Kennung {image:08x}, erwartet {expected_crc:08x}")
        if index < 10 and any(header[48:316]):
            raise ValueError("unerwartetes Startprofil im manuellen Slot")
        if index == 10:
            bios, sep, rest = header[48:304].partition(b"\0")
            pal, cart, backup = struct.unpack_from("<III", header, 304)
            if (not sep or any(rest) or not bios.startswith(b"/bios/") or len(bios) <= 10 or
                    not bios.lower().endswith(b".bin") or bios[6] == 32 or
                    any(c < 32 or c == 127 or c in b'/\\:"*?<>|' for c in bios[6:]) or
                    pal > 1 or cart not in (0, 1, 4) or backup > 1):
                raise ValueError("ungültiges Startprofil")
        first = f.read(32)
        if first != struct.pack("<8sII4sIII", b"SATCAP04", 4, 32, b"IDNT", 1, 24, 8):
            raise ValueError("Saturn-Format, Architektur oder Build abweichend")
        computed = zlib.crc32(first)
        remaining = length - 48
        while remaining:
            part = f.read(min(remaining, 1024*1024))
            if not part:
                raise ValueError("verkürzter Spielstand")
            computed = zlib.crc32(part, computed)
            remaining -= len(part)
        tail = f.read(16)
        if (tail != struct.pack("<4sIII", b"ICRC", 1, 4, crc) or
                zlib.crc32(tail[:12], computed) != crc or f.read(1)):
            raise ValueError("Dateilänge oder Prüfsumme der Spieldaten weicht ab")
    return (key, label), bank, generation, (crc, length, header[48:316])


def check_states(base, expected_crc):
    folder = member(base, "states/saturn")
    if not folder.is_dir():
        raise ValueError("states/saturn fehlt")
    banks, errors = {}, 0
    for path in sorted(folder.iterdir()):
        if path.suffix.lower() != ".sts":
            continue
        try:
            if path.is_symlink() or not path.is_file():
                raise ValueError("unerwarteter Dateityp")
            pair, bank, generation, identity = slot(member(folder, path.name), expected_crc)
            seen = banks.setdefault(pair, {})
            if bank in seen:
                raise ValueError("doppelter Bankname")
            if any(gen == generation and other != identity for gen, other in seen.values()):
                raise ValueError("widersprüchliche Daten derselben Generation")
            seen[bank] = (generation, identity)
            print(f"{path.name}  Generation {generation}  Dateiprüfung OK")
        except (ValueError, OSError) as exc:
            errors += 1
            print(f"{path.name}  Hinweis  {exc}")
    if not banks and not errors:
        print("Keine Saturn-Spielstände gefunden.")
    print("Nur Dateiprüfung. Das Gerät prüft BIOS, Medien, Startprofil und die Wiederherstellung.")
    return errors


def verify(card=None, states=False):
    base = card.resolve() if card else ROOT / "sdcard"
    if not base.is_dir():
        raise ValueError("SD-Ordner fehlt. Verzeichnis prüfen oder ZIP vollständig entpacken.")
    entries = {}
    seen = set()
    for line in (ROOT / "SHA256SUMS").read_text(encoding="utf-8").splitlines():
        checksum, sep, name = line.partition("  ")
        if not sep or not re.fullmatch("[0-9a-f]{64}", checksum) or name.casefold() in seen:
            raise ValueError("Ungültige oder doppelte Zeile in SHA256SUMS")
        seen.add(name.casefold())
        entries[name] = checksum
    if not REQUIRED <= set(entries):
        raise ValueError("Die Prüfliste ist unvollständig.")
    build = json.loads((ROOT / "BUILD.json").read_bytes())
    if build["source_sha"] != "@SOURCE_SHA@" or len(entries) != build["checked_files"]:
        raise ValueError("Build und Prüfliste passen nicht zusammen.")
    failures, checked = [], 0
    for name, checksum in entries.items():
        if card and not name.startswith("sdcard/"):
            continue
        file = member(base, name[7:]) if card else member(ROOT, name)
        checked += 1
        if not file.is_file():
            failures.append("Datei fehlt  " + name)
        elif digest(file) != checksum:
            failures.append("Abweichung   " + name)
    for folder in DIRS:
        if not member(base, folder).is_dir():
            failures.append("Ordner fehlt " + folder)
    if failures:
        for line in failures:
            print(line)
        print(f"Prüfung fehlgeschlagen. {len(failures)} Abweichung(en).")
        return 1
    if states and check_states(base, int(build["saturn"]["identity_crc32"], 16)):
        print("Paketdateien stimmen überein. Hinweise zu den Saturn-Dateien beachten.")
        return 1
    print(f"OK. {checked} Dateien und {len(DIRS)} Ordner geprüft. Build {build['source_sha'][:7]}.")
    print("Zielgerät KONKR Pocket Advance. Der Hardwaretest steht aus.")
    return 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sd", type=Path, help="Stammordner der separaten Testkarte prüfen")
    parser.add_argument("--staende", action="store_true", help="Saturn-Dateien auf der Testkarte mitprüfen")
    args = parser.parse_args()
    try:
        sys.exit(verify(args.sd, args.staende))
    except (OSError, KeyError, ValueError, RuntimeError) as error:
        print("Prüfung abgebrochen.", error, file=sys.stderr)
        sys.exit(2)
