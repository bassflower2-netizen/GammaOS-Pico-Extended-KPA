# State Coverage — Saturn (Yabause-Pin 8926b0c6c347f8c5c755911ddb0ac695420ffbf8)

## Fortschreibung bis P2.8 am 30.12.2026

Der aktuelle native Teststand `5eb34db3` verwendet SATCAP04 Build 3.
Der alte P1-Befund folgt weiter unten. Die LK-Schnittstelle exportiert
weiterhin nur die Aufnahme. Externe Spielstände sind noch nicht freigegeben.

| Bereich | Was der Teststand wiederherstellt | Prüfung und Grenze |
|---|---|---|
| IDNT und OSYS | Architektur, Formatstand, PAL, Cartridge, Bootstrap, Seed, BIOS-Inhalt, Mediengeometrie und Nutzdaten des ersten Sektors | Veränderte Produktkennung bei gleicher Belegung unter FAT16/32 abgelehnt. Kein Hash aller Sektoren. |
| SH-2 und Geräte | Neun Upstream-Komponenten mit Versionsprüfung, tatsächlicher Writer-Länge und je eigenem begrenztem Lesebereich. Prüfung ausgewählter Interrupt-, Block-, Selektor- und Portindizes | Beide CPU-Zähler, offener INTBACK, CD-Perioden, falsche CPU-Rolle und verschobene Chunk-Grenze geprüft. DMA und laufenden Datentransfer noch testen. |
| OSYS | Framezähler, Takt, Zeitreste, VBlank, SCSP-Zeile, CD-Zeit, Transferpartition per Index, Laufwerksstatus | Takt wird aus dem aktiven PAL-Profil und gespeichertem Taktmodus neu berechnet. Keine gespeicherte Host-Adresse. |
| OVID | VDP1-Front- und Rückpuffer, Steuerflags, Halbbild, VDP2-Zeilen und Zellscrollwerte | Nach VBlankOUT vorbereitete Software-Layer werden beim Laden neu aufgebaut. Der erste Bildhash war ohne diesen Schritt falsch. Weitere Sprite- und Interlace-Szenarien fehlen. |
| SCSP, OAUD und OM68 | Legacy-Slotdaten, laufende PCM-Ausgabe, noch ausstehende CD-DA-Bytes in Abspielreihenfolge, Musashi-Register, Stacks, STOP/HALT, IRQ, Vorabruf, Zyklusreste und Ausführungsmodus | Originaler 68000-Code, wechselnde STOP-Zustände, aktive Teststimme und nicht sektoral ausgerichtete Stereoausgabe geprüft. Vollständige DSP- und Slotabdeckung bleibt offen. |
| CRAM, WRAM und Dienste | Cartridge, beide Arbeitsspeicher, Backup, Padleitungen, RTC, Ticks und Rauschzustand | Keine Backup-Speicherung beim Laden. Dirty-Zustand bleibt bis Flush oder explizitem Verwerfen erhalten. |
| Fehlerbehandlung | Ablehnungen vor Mutation erhalten den Gast, späte Ladefehler parken die Sitzung | Fehler vor Mutation mit vollständiger Vergleichsaufnahme geprüft. Späten Fehler noch gezielt auslösen. |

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
