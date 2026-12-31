# Verification Report — Glimmer Completion

Alle Einträge nur mit Befehl/Workflow, Source-SHA, Exitcode/Conclusion und
Run-/Logbeleg. Ausstehende Läufe gelten niemals als PASSED.

## Baseline (vor Implementierung)

| Prüfung | Befehl/Workflow | SHA | Conclusion | Run-Beleg |
|---|---|---|---|---|
| Neo Geo Geolith port probes | `geolith-pico.yml` (Push) | `36e2d36474e2dd74046fb2d3b1054789a3dde7ce` | success | https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52314089786 |
| Extended KPA integration build | `extended-kpa.yml` (Push) | `36e2d36474e2dd74046fb2d3b1054789a3dde7ce` | success | https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52314089930 |

Historische Referenzbasis (12.12.2026, vor diesem Auftrag):
extended-kpa Run 49035388368, geolith-pico Run 49035388392 auf
`bedc004b60f98a65d6e7c3846f0ce6f5d26b5d33` — Artefakte ggf. abgelaufen,
daher Baseline in dieser Arbeitslinie neu geprüft (s. o.).

BASELINE_VALIDATED_SHA: `36e2d36474e2dd74046fb2d3b1054789a3dde7ce`
Historisch grün (Baustein 1): `b7123cca7aefd4d03bf0a9e4499dac7229b2ac18`
(P2-Baustein 1 + Testfix; Runs s. u.).
LAST_FULLY_GREEN_SHA / VALIDATED_SOURCE_SHA (RC):
`23dc692ed648f9df4b47c42dd708752721ef6d4a` — beide Workflows
`completed/success`: Extended KPA
[52979335393](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52979335393)
(7 Jobs, inkl. Build-Job 164037902427) und Geolith Port Probes
[52979335428](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52979335428)
(2 Jobs). Die jeweils übersprungenen Gegenjobs liefen im anderen Workflow.

## P1 — Saturn-Zustand auditieren

Audit auf Grundlage des gelesenen Codes dokumentiert in
`docs/autonomous-completion/STATE_COVERAGE.md` (Export SATCAP03,
LoadState-Verfügbarkeit, `IMPROVED_SAVESTATES` nicht definiert).
Kein Code geändert. Offene Detail-Punkte für P2 sind dort unter
„Offene Audit-Punkte“ aufgelistet.

## P2 — Building Block 1 (Capture-Hülle + Owned-Setter)

| Prüfung | Befehl/Workflow | SHA | Conclusion | Run-Beleg |
|---|---|---|---|---|
| Neo Geo Geolith port probes | `geolith-pico.yml` (Push) | `b7123cca7aefd4d03bf0a9e4499dac7229b2ac18` | success | https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52419424976 |
| Extended KPA integration build | `extended-kpa.yml` (Push) | `b7123cca7aefd4d03bf0a9e4499dac7229b2ac18` | success | https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52419424606 |

Inhalt: Owned-Restore-Setter (`rtc/ticks/noise`), reiner SATCAP03-
Hüllen-Vorprüfer `state_envelope.c`, Test `state_envelope_test.c`
(in `build_native.sh` verdrahtet). Lokale WSL-Verifikation beider neuer
Testblöcke mit exakten Skript-Flags grün (RUN_EXIT=0). **Kein vollständiger
Maschinen-Restore** — nur Vorprüfung + Owned-Setter. CI auf Vorgänger
`6974f30`: extended-kpa Run 52415207439 failure, Ursache Test-Bug
(`fail`-Flag in `service_capture_test.c`), Fix in `b7123cc`.

## P2 ab Baustein 4

Baustein 4 kam mit 0bc553a9 und der OPAD-Korrektur 9689760f.
Baustein 5 erreichte auf 1e182be69a9fc874340cc7b3e7d528321eb4db79
erfolgreich beide Workflows.
Baustein 6 war bei der Übernahme der letzte gesicherte Quellstand.

| Workflow | Quellstand | Ergebnis | Beleg |
|---|---|---|---|
| extended-kpa.yml | 1e182be6 | success | [52562943224](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52562943224) |
| geolith-pico.yml | 1e182be6 | success | [52562943006](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52562943006) |
| extended-kpa.yml | 11df60d7 | success | [52579496765](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52579496765) |
| geolith-pico.yml | 11df60d7 | cancelled | [52579496772](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52579496772) |
| extended-kpa.yml | `58099a7c` | success | [Lauf 52682113633](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52682113633) |
| geolith-pico.yml | `58099a7c` | success | [Lauf 52682113749](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52682113749) |
| extended-kpa.yml | `5eb34db3` | success | [Lauf 52682841016](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52682841016) |
| geolith-pico.yml | `5eb34db3` | success | [Lauf 52682841153](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52682841153) |
| geolith-pico.yml | 601caeb5 | success | [Lauf 52708811739](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52708811739) |
| extended-kpa.yml | 601caeb5 | success | [Lauf 52708811740](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52708811740) |
| geolith-pico.yml | 3b7dc52f | success | [Lauf 52709542291](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52709542291) |
| extended-kpa.yml | 3b7dc52f | success | [Lauf 52709542542](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52709542542) |
| geolith-pico.yml | 1e02b3a0 | success | [Lauf 52710394323](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52710394323) |
| extended-kpa.yml | 1e02b3a0 | success | [Lauf 52710394409](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52710394409) |
| geolith-pico.yml | 71a4377f | success | [Lauf 52711339701](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52711339701) |
| extended-kpa.yml | 71a4377f | success | [Lauf 52711339729](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52711339729) |

Alle acht Läufe der Bausteine P2.9 bis P2.12 sind abgeschlossen und
erfolgreich. Lauf 52711339729 für 71a4377f bestätigt die Saturn-Tests
auf dem Host und unter ARM/QEMU einschließlich der BIOS/CD-Sitzung
mit dem gepackten ARM-Modul. Der KPA-Build einschließlich SD-Paket
und Artefakt-Upload war erfolgreich. Der separate Geolith-Lauf
52711339701 war ebenfalls erfolgreich. Die nachfolgenden Änderungen
betreffen ausschließlich die Dokumentation.

### Lokale Host-Prüfungen

Die Testumgebung verwendete 211 anhand der Git-Blob-IDs und Dateimodi
geprüfte Dateien aus dem Pin 8926b0c6c347f8c5c755911ddb0ac695420ffbf8.
Die vollständige Prüfung des unveränderten Upstream-Manifests läuft in
GitHub Actions. Lokale Läufe nutzten die Host-Schritte der Skripte in
getrennten temporären Verzeichnissen. Die unabhängigen Geolith- und
Frontendprüfungen gehören zur CI.

- 58099a7c50c797a76e22ad9310c47ab23600c080, native Host-Tests mit
  UBSan und Werror, Exit 0. Vor dem Neuaufbau des vorbereiteten VDP2-Bilds
  wich der Hash des ersten Bilds ab. Mit der Korrektur stimmen alle sechs
  Folgebilder einschließlich Bild 1 in beiden Sitzungen überein.
- 5eb34db3f7ced7b2869c3e1a330e577f7412f5a4, Host-Schritte aus
  build_native.sh bis einschließlich lk_api_test, Exit 0. replay_test
  vergleicht pro Frame beide SH-2-RAM-Zähler, M68K, Bild, PCM, Pads,
  SMPC, Zeitreste, CD-Takt und Rauschzustand. Beim Test mit
  zwischenzeitlichem STOP blieb der M68K-Zähler vor der Korrektur bei
  11081 statt 16621 stehen. Nach der Korrektur bestehen alle sechs
  Profile mit aktiver SCSP-Stimme in derselben und einer anderen Arena.
  Snapshot-Größen ohne CD sind 4.967.727, 6.016.303 und 9.162.031 Bytes
  für 0, 1 und 4 MiB Cartridge unter PAL und NTSC auf dem x86-64-Host.
- Gleicher Quellstand, cd_test, Exit 0. Die FAT16/32-Fälle prüfen
  Stereo-CD-DA nach einem teilweise abgespielten Sektor, BIOS-Reset und
  Ablehnung geänderter Produktdaten bei gleichem Dateilayout. Das Laden
  löst keine Medienlesevorgänge oder Audio-/Videocallbacks aus.
- Produktionsprofil von build_production.sh auf dem Host, Exit 0.
  ELF ohne offene Imports, Flat-Image, FAT, Owner, Session, Boot, LK-Dienste,
  Worker, Kartenstart und Fehlerpfade. Nur die native Testbibliothek
  enthält den neuen Restore-Einstieg.

### Lokale Fortsetzung am 30.12.2026

Für die folgenden vier Quellstände wurden die Host-Schritte aus
`build_native.sh` bis einschließlich `lk_api_test` sowie das Hostprofil
von `build_production.sh` ausgeführt. Beide endeten pro Stand mit Exit 0.
Die Eingrenzung des lokalen Upstream-Bestands auf 211 anhand des Pins
geprüfte Dateien gilt weiterhin. Die vollständigen CI-Läufe stehen oben.

| Baustein | Quellstand | Test und Beobachtung |
|---|---|---|
| P2.9 | `601caeb566450873ef40f0692c6afde5d73c3454` | `cd_test` verglich in zwei FAT-Profilen alle 993 Wörter eines ausstehenden Transfers. Vor der Korrektur wich der CD-Statuszähler ab. Zehn ungültige Kombinationen wurden vor jeder Mutation abgewiesen. |
| P2.10 | `3b7dc52fe55f9eb7267f172673f7fc2677ded52c` | `replay_test` prüfte zwei aktive SCSP-Stimmen, DSP-Bänke und verzögerten SCU-Sprung. Vor der Korrektur des Registerfensters wich der erste PCM-Hash ab (2147633225 statt 520133857). Nach der Korrektur stimmten alle sechs Folgeframes überein. |
| P2.11 | `1e02b3a039d146e7dc00d2dbf611a87797983406` | `replay_test` prüfte VDP1-Sprite und Halbbilder über vier Folgeframes. Vorher 0 statt 64 bzw. 96 statt 128 sichtbare Spritepixel im ersten Bild. Danach exakter Vergleich. CRC-32-Prüfvektor und Einzelbitfehler bestanden. |
| P2.12 | `71a4377f077c453cf9f4b1fe4f78d19a12053d59` | `service_capture_test`, `replay_test` und `cd_test` prüften Zeitdifferenzen, frische Sitzung, vollständige Medienbindung, Cache, fehlgeschlagenen Leseversuch und erneute Messung. |
| P2.13 | `bf9622a` (Push auf `work/glimmer-completion`) | Host-Build `build_native.sh … host`: Exit 0, 435 „passed", keine Fehlerzeilen. Die strikte CD-Transferinvariante und der SCU-Interrupt-Preflight werden durch `cd_test` (inkl. `reject_scu_interrupts`, Re-Seal nach Daten-Restore) geprüft. CI: extended-kpa [Lauf 52821427622](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52821427622) — completed/success, geolith-pico [Lauf 52821427549](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52821427549) — completed/success. |
| P2.14 | `c13b2372fc2cacb5f7b18964f54d1a02b2b46b81` (Push auf `work/glimmer-completion`) | Host-Build: Exit 0, 435 „passed". PUT-Invarianten (available == count, Blockgröße == putsectsize) und Info-Grenzwert-Ablehnungen (cursor == span für Typen 0/1/2) durch `cd_test` geprüft. CI: extended-kpa [Lauf 52839270876](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52839270876) — completed/success, geolith-pico [Lauf 52839270799](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52839270799) — completed/success. |
| P2.15 | `54af4939003a6fab62ad5b211d49d68b034b3782` (Push auf `work/glimmer-completion`) | Host-Build: Exit 0, 436 „passed". Alle 32 SCSP-Stimmen mit eigener Tonhöhe/Hüllkurvenrate/LFO bytegenau in laufender und neu geöffneter Arena wiederholt. CI: geolith-pico [Lauf 52844857916](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52844857916) — completed/success; extended-kpa [Lauf 52844857950](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52844857950) — completed/success. |

Beim letzten Stand traten vor der Uhrkorrektur im ersten Folgeframe
183513 statt 66732 Mikrosekunden auf. Mit neuer Zeitquelle ab null wurde
der erste Frame verweigert. Beide Fälle funktionieren nach dem Fix unter
PAL und NTSC. Wirklich rückläufige Messwerte sperren weiterhin die Sitzung.

Auf FAT16 und FAT32 werden geänderte Produktdaten, ein gekipptes Bit im
letzten ISO-Byte sowie ein geändertes letztes Byte der zweiten CUE-Quelle
abgewiesen. Ein Byte im Sektor hinter dem Dateiende bleibt ohne Einfluss.
Nach Umzug auf eine andere Clusterkette mit erneutem Mount ist der Import
des identischen Abbilds möglich. Verkürzte und zyklische Ketten erzeugen
keinen gültigen Mediennachweis. Der Cache gilt für die Dauer einer
unveränderten Einbindung. Reale Latenz und Watchdog-Verhalten bei großen
Medien wurden noch nicht gemessen.

Die Aufnahmen aus den sechs Hostprofilen ohne eingelegte CD belegen
5.692.410, 6.740.986 und 9.886.714 Bytes bei 0, 1 und 4 MiB RAM-Cartridge.
Diese Stichproben liegen unter dem 16-MiB-Limit. Sie belegen keine allgemeine
Obergrenze. Ungültige Gerätedaten wurden auch mit neu berechneter Prüfsumme
abgewiesen. Die erzwungene verkürzte VDP2-Lesung nach Teilimport parkte
den Gast. Das 65.536 Byte große Backup blieb vor dem expliziten Schließen
bytegenau erhalten und weiterhin als geändert markiert.

P2 bleibt offen. Der Import und die Medienmessung sind im nativen Test
verfügbar. Der Produktionsbuild enthält keinen freigegebenen Import über
die LK-Schnittstelle. P3–P8 und physische KPA-Tests stehen aus.


## Historischer Hostnachweis P2.16–P6 (31.12.2026)

Die älteren Aussagen über offenen P2-/Produktionsrestore sind historische
Stände. Ausgangscommit des neuen Änderungssatzes:
`690b7f48ff6e099fbf06190d63dc5b8e7db20474`.

- P2.16: VDP1-Mode-Switch und realer VDP2 Pending-Layer-Switch
  320×224 -> 704×512 + 4 MiB in gleicher und neu geöffneter Arena bestanden.
  Synthetischer sechs-Layer-Maximalzustand 15.389.760 B bytegenau gerundet.
- P2.17–18: echte CS2-Kommandotransfers in FAT16/32 inkl. terminalem Offset,
  GET+DELETE/PUT, TOC/Info/Subcode, READ FILE-EFLS und globalem
  Partitions-Preflight bestanden. P2.19: beide SH-2-WDTs inkl. Rest und IRQ
  replaygenau; beschädigte Felder vor Gastmutation abgewiesen.
- P3: reale x86_64-Produktions-ABI v2, wirkliche Flat-Image-Ladung, Worker
  und privates pausiertes Restore; FAT16/32-Dateischreiben, Rücklesen und
  Wiederöffnung, beschädigte bzw. CRC-neuversiegelte inkompatible Stände
  und Wiederholung/Bank-Fallback bestanden. Das lokale Flat-Image war
  6.556.352 B, CRC 4b25bdcf; geschlossenes ELF ohne Imports, DT_NEEDED
  oder CRT-Hooks; nur LK-Query exportiert. 64-Bit, NICHT ZUM FLASHEN.
- P4/P5: Host-Frontend-Zustandsmaschine (Slots 0–9, Reserve-Suspend,
  Marker-/Close-Reihenfolge, Retry/Discard, Kaltstart mit Profil und
  Fallback), KPA/andere und FAT16/32 Scanner bestanden. Classic/Current
  integrierte Einstiegspunkte müssen noch im vollständigen KPA-Build
  kompiliert und am Gerät geprüft werden.
- P6: Host-Produktionssuite Exit 0; native Core-/Replay-/CD-Tests mit
  gepinnten exakt verifizierten Quellen (211 der 1226 inventarisierten
  Dateien für lokalen Testbuild). 12 gemeinsame Speicherarena-Szenarien
  Neo Geo/PS1/Saturn bestanden. Neo Geo 4 Scannerfälle und AES/MVS-/
  Legacy-NES-Persistenz bestanden. Eingabe ASan/UBSan bestanden
  (LeakSanitizer mit detect_leaks=0 wegen ptrace-Umgebung).
  PS1-Frontend-Lifecycle bestanden, weitere Tests wegen fehlender
  AVB-Quelldateien nicht vollständig; PCE-FAT-Regr. benötigt mtools/dosfstools.
- SD-Paketprüfungen und CI-Objektnachweis aktualisiert, aber vollständiges
  ARM-Quellarchiv, Pakettest und KPA-Firmware erst auf GitHub nachzuweisen.
  Keine vollständige CI für den neuen Commit behauptet. P7/P8 offen,
  kein Hardwaretest, keine Flash-Freigabe.

## Abgleich vom 31.12.2026

Der vorherige Stand `4fd37284efeb51f6edfdea843116e8a7b8112329` bestand
[Extended 52930944676](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52930944676)
und [Geolith 52930944654](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52930944654).
Diese Ergebnisse gelten ausschließlich für diesen früheren Commit.

Aktueller Quellstand `23dc692ed648f9df4b47c42dd708752721ef6d4a`

| Prüfung | Ergebnis beim Abgleich | Beleg |
|---|---|---|
| Saturn Host mit 1.226 Pin-Dateien, Produktionsmodul, FAT und Menü | success | [Job 164034355635](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52979335393/job/164034355635) |
| Saturn ARM Linux, QEMU, ABI v2, Replay und Pakettest | success | [Job 164034355445](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52979335393/job/164034355445) |
| PS1 Host, ARM, natives Overlay und Geolith-Engine | 4 × success | [Extended](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52979335393) |
| Geolith Host und ARM | 2 × success | [Geolith](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52979335428) |
| Firmware, Menüpacks und komplettes SD-Artefakt | success | [Job 164037902427](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52979335393/job/164037902427) — Artefakt-ID 18336099667, SHA256 `bfaec81a01cd2a75e9c77e1bbcf8388e452f9aeb108ef0d439608fae36ee6ade` (48.174.423 Bytes) |

Die beiden bedingten Gegenjobs liefen jeweils im anderen Workflow. Sie zählen
als übersprungen. ARM erzielte bytegenau 15.389.760 Bytes im Titan-Maximaltest.
VDP2 320×224 auf 704×512, SH-2-Watchdog, Slot-/Suspend-Wiederanlauf, doppelte
Einträge und Verzeichnisfehler auf FAT16/32 bestanden. `package_test.py` lehnte
38 ungültige Pakete ab. Die lokal erneut geprüfte ARM-Datei hat 1.105.876 Bytes
und die Core-ID `12997892`. SHA256-Werte der drei heruntergeladenen ZIPs und des
Images stehen in `DELIVERY_MANIFEST.json`. Das Quellarchiv enthält 1.226
Upstream-Dateien und 159 unverändert abgeglichene Projektdateien.

Lokal jeweils Exit 0 für `build_native.sh <upstream> <out> host`, die
Frontend-Tests von Saturn, PS1 und Geolith, `package_test.py <ARM-Bundle>`
sowie `ASAN_OPTIONS=detect_leaks=0 bash emu/gba/pico_input_test.sh`.
Die Breitenprüfung des deutschen Packs maß 423 Texte ohne Warnung.
Der lokale Kartenprüfer akzeptierte synthetische Slots 0, 9 und Suspend,
erkannte veränderte Kopf- und Nutzdaten sowie eine fremde Core-ID.
**P7 abgeschlossen (31.12.2026, lokal):** Die vier Originalartefakte
von Run 52979335393 wurden per REST-API/`gh`-Shim gesammelt und
geprüft (KPA `bfaec81a…`, ARM `515c2d98…`, PS1 `fa2c8928…`, Neo Geo
`01b0884c…`; volle Hashes in `DELIVERY_MANIFEST.json`). `build_package.py`
baute das Testpaket zweimal unabhängig; beide ZIPs sind byte-identisch
(`cmp`-Exit 0): `GammaOS-Pico-KPA-23dc692-ALPHA.zip`, SHA256
`9524753c46f199968abb7350e7c63948847707ddbfc3bf0b76a02791211ee618`,
62.001.373 Bytes, 159 Dateien, 21 Ordnerblätter. `test_package.py`
PASS (Archiv- und SD-Prüfung, nested Sums, sechs Ablehnungen,
Nutzer-Spielstand erhalten). `delivery/final/SHA256SUMS` erzeugt.
Paket dauerhaft lokal unter
`C:\GB\GammaOS-PackageWork\delivered\GammaOS-Pico-KPA-23dc692-ALPHA.zip`
gesichert (außerhalb des Repos, Rückfallstand). Windows-Anpassungen
der Paketwerkzeuge ohne geschwächte Prüfungen: `collect.py` nutzt
`shutil.which("gh")` (PATHEXT), `test_package.py` erzwingt UTF-8 für
das Kind und druckt über `sys.stdout.buffer`, `PRUEFEN.py` reconfigurt
stdout/stderr auf UTF-8. Echte KPA-Hardwaretests bleiben
HARDWARE_PENDING (`docs/autonomous-completion/KPA_HARDWARE_TESTPLAN.md`).
