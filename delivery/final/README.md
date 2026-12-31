# KPA-Testpaket für GammaOS Pico Extended

**Vorbereitet, noch kein ausgeliefertes ZIP.** Der Softwarestand ist
[`23dc692ed648f9df4b47c42dd708752721ef6d4a`](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/commit/23dc692ed648f9df4b47c42dd708752721ef6d4a).
Beim Abgleich war der [letzte Firmware-Job](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52979335393/job/164037902427)
noch im Lauf. Die Dateien in diesem Ordner bereiten die private Lieferung vor.
Der physische Gerätetest steht aus. Keine Installation oder Flash-Aktion.

## Paket fertigstellen und verifizieren

Aus einem unveränderten Checkout dieses Übergabestands mit Python 3.10+
und der für das Repository angemeldeten GitHub CLI im Projektstamm ausführen.
Die Eingabeordner müssen neu sein. Die Skripte laden ausschließlich die
festgelegten GitHub-Artefakte und Hinweise. Nur `collect.py` braucht Netzwerk.

```bash
set -e
work=$(mktemp -d)
kit=delivery/final
python3 "$kit/collect.py" "$work/in"
for pass in a b; do
    python3 "$kit/build_package.py" "$work/in" "$work/in/notices" "$work/$pass"
done
zip=GammaOS-Pico-KPA-23dc692-ALPHA.zip
cmp "$work/a/$zip" "$work/b/$zip"
python3 "$kit/test_package.py" "$work/a/$zip"
(cd "$work/a" && sha256sum "$zip") > "$kit/SHA256SUMS"
```

Der Sammler prüft beide Lauf-IDs, Commit, Abschluss und Artefakt-Hashes.
Er bricht bei unfertigen oder abgelaufenen Läufen ab. Die Lizenzdateien
werden gegen die Git-Objekt-IDs in `notices.json` geprüft. Der Offline-Bau
vergleicht das getestete ARM-Modul samt Quellarchiv, Neo Geo, PS1 und Hinweise
mit dem KPA-Archiv und prüft die Core-Header, Menüressourcen und den deutschen
Textbestand. Das separate Firmware-Abbild bleibt außerhalb der SD-Vorlage.
Die ZIPs enthalten keine Spiele oder Konsolen-BIOS.

Nach bestandenem Test das ZIP aus dem Ausgabeverzeichnis privat übergeben.
Die Prüfsumme, Paketgröße und Nachweise in
`docs/autonomous-completion/DELIVERY_MANIFEST.json` und der Übergabe ergänzen.
Im Git-Repository bleiben die Werkzeuge und Nachweise. Keine Release-Freigabe
und kein Hochladen der Binärdateien in den öffentlichen Quellbaum.

Die Anwenderanleitung `LIESMICH.txt` und die Vorlage `TESTPROTOKOLL.txt`
erhalten beim Bau den tatsächlichen Software-SHA. `PRUEFEN.py` benötigt im
entpackten Paket die dort erzeugte `BUILD.json` und die internen Prüfsummen.
