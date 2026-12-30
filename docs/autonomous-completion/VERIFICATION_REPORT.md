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
LAST_FULLY_GREEN_SHA / VALIDATED_SOURCE_SHA (RC): noch NICHT_ERMITTELT
(nach P2–P6-Implementierung mit vollständiger CI neu zu bestimmen).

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
| extended-kpa.yml | `58099a7c` | in_progress | [Lauf 52682113633](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52682113633) |
| geolith-pico.yml | `58099a7c` | success | [Lauf 52682113749](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52682113749) |
| extended-kpa.yml | `5eb34db3` | in_progress | [Lauf 52682841016](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52682841016) |
| geolith-pico.yml | `5eb34db3` | success | [Lauf 52682841153](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52682841153) |

Die vollständige Integration ist anhand der folgenden Lauf-IDs zu prüfen.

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

Kein Nachweis einer vollständigen P2-Abnahme, eines freigegebenen
Dateiimports oder eines physischen KPA-Tests. P3–P8 bleiben offen.
