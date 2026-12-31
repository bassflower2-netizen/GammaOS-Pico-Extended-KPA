# State Coverage — Saturn (Yabause-Pin 8926b0c6c347f8c5c755911ddb0ac695420ffbf8)

## Fortschreibung P2.16–P5 am 31.12.2026

Der aktuelle Entwicklungsstand verwendet SATCAP04 **Build 8**; LK-ABI v2
enthält Measure/Restore. Vorherige Entwicklungsstände sind inkompatibel.
Host und ARM/QEMU sind für `23dc692ed648f9df4b47c42dd708752721ef6d4a`
bestanden. Die ARM-Image-ID lautet `12997892`. Die abschließende
KPA-Integration ist nachträglich erfolgreich geprüft:
[Extended-Run 52979335393](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52979335393)
completed/success (Build-Job 164037902427, Artefakt-ID 18336099667).
Das Testpaket aus den vier Originalartefakten dieses Laufs ist gebaut
und getestet (SHA256 `9524753c…`, `test_package.py` PASS). Die Tabelle
trennt Software und Gerätetest; physische Hardwaretests bleiben offen.

| Bereich | Gespeicherter Zustand und Wiederaufbau | Prüfung und Grenze |
|---|---|---|
| IDNT / OSYS v2, FAT-CD | Architektur, Build, PAL, Cartridge, Bootstrap, Seed, BIOS-Inhalt, Mediengeometrie und vollständiger FNV-1a-64-Byteinhalt aller Quellen/Tracks; keine Cluster-/Hostpointer. | FAT16/32, andere Ketten, letztes geändertes Byte, Retrys und kurze/zyklische Ketten. Reale Medienlatenz noch nicht vermessen. |
| MSH2/SSH2 v2, SMPC | Zwei CPU-Zustände, IRQs, FRC, WDT (Divider, Modus, Enable, Fraction), Sleep, Portdaten/INTBACK. CPU-Rolle, Timingreste, IRQ-Level/Sortierung/Einzigartigkeit geprüft. | Dual-WDT-Replay im laufenden und neu geöffneten Gast, maskierte Pending-IRQ und RAM. Korrupte Grenzen früh abgewiesen. |
| CS2 / OCD2 v2 | Laufwerk, CD-Zeitzähler, Arbeitsblock, Unterkanäle, Verzeichnisse, Filter-/Partitionsindizes, R-W-Gruppenzähler und READ FILE playtype. Global eindeutiger Blockbesitz, Größen/Summen/freie Blöcke geprüft. Transferindex first+current inkl. GET+DELETE und PUT-Append; legitimer Terminalcursor. | Echte FAT16/32 GET, GET+DELETE, PUT, TOC, File Info, Q/R-W, READ FILE mit EFLS-Timing und DMA. End-of-transfer erneutes Lesen ohne OOB; resealed ungültige Daten abgelehnt. |
| SCU | Programm, DSP-Datenbänke, PC, Sprungziel, Zähler, IRQ-Tabelle; DMA-Register entsprechend Pin-Maskierung. | Verzögerter DSP-Sprung, Daten, HBlank-DMA, doppelte Vektoren / Level > 15 früh abgewiesen. |
| SCSP, ODSP, OAUD und OM68 | 32 Stimmen, Hüllkurve, LFO, DSP, PCM/CD-DA-Reste, Musashi-Register/Stacks/STOP/HALT/IRQ/Prefetch/Zyklusreste. | Alle 32 Stimmen mit eigener Tonhöhe/Hüllkurve/LFO; CD-DA ab Teilsektor; bytegenaues Same-/Reopen-Replay. Inaktiver neuer SCSP-Effektpfad wird nicht beansprucht. |
| OVID v2 / OTIT v1 | VDP1-Front-/Rückpuffer, aktives Pixelformat, Flags, Halbbild, VDP2-Zeilen/Scroll/RGB565 und exakt vorbereitete sechs Titan-Layer, Back-/drei Line-Screens, Sprite-Window, aktuelle Geometrie und Blending. Pointerfreies kompaktes Format mit Grenzen. | 16->8-Bit VDP1 und 320×224->704×512 VDP2 Interlace exakt, Captures 10.341.440/10.884.160 B. Synthetischer Kapazitäts-Roundtrip mit sechs Voll-Layern plus 4 MiB Cartridge 15.389.760 B, unter 16 MiB; kein Nachweis aller echten Spielkombinationen. |
| CRAM, WRAM und Dienste | Cartridge, Arbeitsspeicher, Backup, Padleitungen, RTC, Gastzeit mit Bruchteil, Rauschzustand. | Externe Uhr, Überlauf/Rücksprung, beide Pads, Backup ohne implizite Schreiboperation. |
| ICRC / FAT-Slot-Envelope | CRC bis zum ICRC-Header; Private Staging, Preflight vor Mutation, später Fehler parkt. SATSLT02 mit Build-/Spiel-/Profilbindung, 2 Banken, Generation und Readback; CRC ist keine Authentifizierung. | Beschädigte Payload/CRC, resealed falsche IDNT, FAT-Zyklen/Kreuzlinks der Banken, Schreibfehler, Fallback; echte Produktions-ABI/Worker und FAT16/32, ohne neue Arena. |
| Menü / Suspend | Slots 0–9 und davon getrennter Slot 10, verifizierter Suspend vor Abschlussmarker. Cold Profile aus bounded Header, vollständiges geprüftes Restore vor erstem Frame. | Gemeinsames Saturn-IGM und Fehlerpfade, beide Menu-Eintrittspunkte. KPA-Build erfolgreich (Classic/Current-Menü kompiliert, Run 52979335393); Gerätetest auf physischem KPA noch offen (HARDWARE_PENDING). |

## Historischer P1-Befund

Stand: P1-Audit abgeschlossen, vor P2-Implementierung. Quelle ist ausschließlich der
tatsächlich gelesene Code: `cores/yabause-pico/{engine.c, engine.h, lk_api.c/.h,
state_io.c/.h, prepare_source.py}`, `emu/saturn/{saturn_session.c, saturn_worker.c,
saturn_lk_host.c}` sowie die Upstream-`SaveState`/`LoadState`-Köpfe im gepinnten
Yabause-Checkout (`~/yab/yab/yabause/src/`, Pin per `git rev-parse HEAD` bestätigt).
Export = SATCAP03-Capture in `engine.c:capture()` (Zeilen 191–238). SATCAP03 ist
internes Capture-Bring-up, **kein** ladbarer Spielstand.

## Grundregeln (aus Audit abgeleitet)

- Kein `memcpy` der gesamten Arena; kein Stack-/Funktions-/Callback-/Host-Pointer als
  ladbare Datei-Daten. Import nur in getrennte Staging-/Record-Bereiche, erst nach
  Vollvalidierung (Längen, Offsets, Versionen, Wertebereiche, gegenseitige
  Geräte-/Scheduler-Beziehungen). Upstream-`LoadState`-Routinen lesen per
  `MemStateRead`/`yread` direkt in globale Strukturen **ohne** Größen-/Wertebereichs-
  Prüfung am Funktionskopf (verifiziert an SH2/VDP1/VDP2/SCSP/SCU/SMPC/Cs2/Cart) –
  unüberprüfte Aufrufe auf fremde Bytes sind verboten.
- Alle Core-Aufrufe bleiben auf dem serialisierten Worker mit exklusiver
  Eigentümerschaft (`saturn_worker.c`); Capture/Import/Restore nur im pausierten
  Zustand. Kein Gastframe vor erfolgreicher Wiederherstellung.
- `IMPROVED_SAVESTATES` ist in den Build-Skripten **nicht** definiert → die
  nicht-IMPROVED-Varianten gelten (reduzierter M68K-/SCSP-Zustand, kein
  VDP1-Back-Framebuffer). Dies ist eine dokumentierte Lücke, keine Annahme.
- Laufzeitzeiger und rekonstruierbare Ableitungen werden **nicht** gespeichert;
  sie werden nach Restore aus eigenen geprüften Strukturen neu gebunden
  (z. B. SCSP `einc`/`enxt`-Pointer aus Index-Werten, VDP1-/VDP2-Framebuffer-Puffer,
  `CartridgeArea->dram` nur über die CRAM-Größenbindung).
- READ-Pfad von `state_io.c` existiert bereits (`MemStateRead`,
  `MemStateCheckRetrieveHeader`, Fault-Latch) – bisher ohne Aufrufer.
- Audio-CD / CD-Position / DMA-Zustand liegt im Cs2/CD-Drive, nicht in `fat_cd.c`
  (read-only FAT-Sektorquelle, bind-once). Medienbindung muss daher über die
  Session-/LK-API reproduzierbar sein, nicht über `fat_cd`-Interna.

## Tabelle

| Komponente | Veränderlicher Zustand | Export (Capture SATCAP03) | Fehlende Felder / Lücken | Restore-/Rebind-Regel | Testnachweis |
|---|---|---|---|---|---|
| SH-2 MSH2 / SSH2 | Register, Interpreter-/Scheduler-Zustand (`delay`, `cycles`, `isslave`, `isIdle`, `instruction`, DataArray 0x1000) | `SH2SaveState(MSH2/SSH2)` je CPU | Keine offensichtliche Lücke im Export; Import unvalidiert (direktes Schreiben in `sh2regs_struct`/Context). Dynarec-Pfad nicht aktiv (Interpreter). | Nur nach Validierung der Header-Länge und Scheduler-Beziehungen (Slave/Idle-Konsistenz) via Staging; danach `SH2LoadState`. Keine Pointer speichern. | Offen – P2 Replay-Test mit festem Eingabeverlauf |
| Cart / Cs2 | Cartridge-Typ, CS2-Register, CD-/DMA-/Audio-Zustand, Medienposition (Cs2/CD-Drive) | `CartSaveState`, `Cs2SaveState` | `Cs2LoadState` prüft den gelesenen `carttype` nicht gegen die allokierten Bereiche – fremde Bytes könnten falsche Typen erzwingen. CD-Audio-/DMA-Ausstehende Vorgänge sind im Cs2-Zustand, aber ohne eigenen Testnachweis. | Vor Import: `carttype` gegen `host.cart_ram_mib` und CRAM-Bindung prüfen; nur bei Übereinstimmung importieren. Medienidentität (BIOS, CUE-Tracks) an den Envelope binden. | Offen – P2: mindestens ein ausstehender CD-/DMA-/Audio-Vorgang im Replay |
| Sound / SCSP / 68000 | M68K-Register (D/A/SR/PC), `scsp_reg` 0x1000, SoundRam 0x80000, Slot-Zustand (key/fcnt/ecnt/ecmp/ecurp …), LFO/Noise-Tabellen | `SoundSaveState` (MemState-Wrapper in `scsp.c`; FILE*-Varianten in `scsp2.c` sind legacy) | Nicht-IMPROVED-Variante: keine `M68K->SaveState`-Vollzustands-Sicherung, Slot-Felder `swe/sdir/pcm8b/sbctl/ssctl/lpctl/keyx/finc/finct/env` fehlen; `buf8/16` werden neu erzeugt. CDDA-Queues über SCSP/Cs2 zu verifizieren. | Pointer-Felder (`einc`, `enxt`) nur als Index-Werte importieren und neu binden (Upstream-Switches zeigen das Muster). Noise-Seed separat über ONOI. | Offen – P2 Replay mit PCM-Ergebnissen |
| SCU / DMA / DSP | SCU-Register, DMA-Kanäle, DSP-Zustand | `ScuSaveState` | Import unvalidiert; DMA-Ausstehende Transfers ohne eigenen Nachweis. | Nach Validierung via `ScuLoadState`; DMA-/Scheduler-Beziehungen gegen SH2-Zustand prüfen. | Offen – P2 Replay (DMA-Vorgang) |
| SMPC / Controller | SMPC-Register (IREG/COMREG/OREG/SR/SF/PDR/DDR/IOSEL), Pad-Ports, 256 B je Port (`PORTDATA1/2` offset/size/data) | `SmpcSaveState` + OPAD (532 B: ports u32, je Port offset/size + 256 B data) | Import unvalidiert. | OPAD-Offsets/Sizes gegen Grenzen prüfen; `host.pad_ports` aus dem Envelope, nicht aus Datei-Inhalt allein ableiten. | Offen – P2 Replay mit Eingabeverlauf |
| VDP1 / VDP2 / Titan | Register, VRAM/RAM, Framebuffer, Renderer-/Titan-Zustand | `Vdp1SaveState`, `Vdp2SaveState` | Nicht-IMPROVED: kein VDP1-Back-Framebuffer (0x40000) im Export; Renderer-Zustand nur über die Upstream-Funktionen. | Nach Validierung via `Vdp1LoadState`/`Vdp2LoadState`; Framebuffer-Puffer neu binden, keine Puffer-Pointer speichern. Video-Timing/PAL-NTSC an Envelope binden. | Offen – P2 Replay mit Video-Ergebnissen |
| CD-Controller / Medien | CD-Drive-Zustand, Track-/Sektorposition, DMA/Audio-FIFOs (im Cs2/CD-Drive) | Über `Cs2SaveState` (zu verifizieren im Detail in P2) | `fat_cd.c` ist read-only und zustandslos – keine Medienposition dort. CUE-Track-Identität muss extern reproduziert werden. | Restore nur mit identischem Medium (BIOS + tatsächliche CUE-Tracks + Region). FAT-/CD-Faults vor/nach Import prüfen (`saturn_fat_cd_fault`). | Offen – P2 Replay mit CD-Vorgang |
| RAM-Cartridge | DRAM 0/1/4 MiB (`CartridgeArea->dram`) | CRAM (MiB u32, ram_bytes u32, DRAM-Bytes) + `CartSaveState` (Typ allein) | Import unvalidiert; DRAM-Pointer ist Laufzeitzeiger. | Nur bei Übereinstimmung von Typ (CART_DRAM8MBIT/CART_DRAM32MBIT/CART_NONE), MiB und ram_bytes mit der Session-Bindung importieren; Pointer neu binden. | Offen – P2 Reopen-/Import-Test je Größe |
| RTC / Timing / Noise | RTC-Sekunden/Fraktion, monotoner Tick + `timing[3]`, Noise-Seed (`SaturnOwnedNoise`) | ORTC (12 B), OTIM (20 B), ONOI (4 B) – eigene Header-Komponenten, ohne Callback-Aufrufe | Import fehlt; Clock-/Scheduler-Konsistenz zwischen OTIM und SH2-Zustand zu prüfen. | Aus Staging übernehmen; keine Host-Zeit (`time(NULL)` ist im SMPC-Pfad durch Patch ersetzt). Noise-Seed deterministisch setzen. | Offen – P2 Replay (Tick-/RTC-Ergebnisse) |
| Backup-RAM / WRAM | `BupRam` 64 KiB (eigenständig persistent!), HighWram/LowWram je 1 MiB | WRAM (65536 + 2×0x100000 B) | Snapshot-Import darf vorhandene Backup-Datei nicht unbemerkt überschreiben; Dirty-Flag-Regeln zu definieren. | Snapshot-Import trennt Backup-Persistenz von WRAM-Restore; Dirty-/Save-/Restore-Regeln in P3 testen. | Offen – P2/P3 Dirty-Backup-Tests |
| Laufzeitzeiger / Ableitungen (global) | Callback-/Datei-/Worker-Bindungen, Arena-Puffer, `host`-Kontext | Explizit **nicht** exportiert (Capture-Schutz: Overlap-Prüfung gegen Arena/`host`) | — | Nach Restore ausschließlich neu binden; laufzeitgültige Bindungen bleiben unangetastet. | Offen – P2 Replay + Close/Reopen |

## Ursprünglich offene Audit-Punkte aus P1

1. Detail-Inventar `Cs2SaveState` / `CartSaveState` / `ScuSaveState` /
   `Vdp1SaveState` / `Vdp2SaveState` (Header-Typen, Versionen, Längen) im Pin –
   für Envelope-/Staging-Validierung.
2. `SoundLoadState`-Verhalten ohne IMPROVED_SAVESTATES (Regeneration von
   `buf8/16`, Slot-Felder) und CDDA-FIFO-Zustand (SCSP vs. Cs2).
3. Größen-/Stack-Budget: SATCAP03-Grenze (`SATURN_STATE_MAX` 16 MiB),
   Worker-Stack `EMU_STACK_SATURN`; Envelope/Staging darf das Budget nicht
   stillschweigend erhöhen.
4. Bestehende Tests als Ausgangslage: `service_capture_test.c/.h` ( prüft
   SATCAP03-Magic/Version 3 + ORTC/OTIM/ONOI/OPAD), `native_test.c`,
   `session_test.c` – keine Restore-Tests vorhanden.
