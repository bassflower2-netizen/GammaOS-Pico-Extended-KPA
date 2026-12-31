# Übergabe: GammaOS Pico Extended KPA — Saturn Restore / Slots / Suspend

Stand: 31.12.2026. Branch `work/glimmer-completion`. Ausgangscommit
`690b7f48ff6e099fbf06190d63dc5b8e7db20474`; der neue Stand ist der Commit,
der diese Übergabe enthält. Kein Merge nach `extended/lynx`, kein Force-Push,
kein Flashen. Fremde Datei `dev/lcm/H070D_18DM/h070d_18dm.c` unangetastet.

## Erreicht
- P2.16: Der alte Mode-Switch-Replay-Fehler lag an bereits vorbereiteten
  Titan-Layern, deren Geometrie und Farbe beim Neuaufbau aus neueren
  VDP-Registern nicht reproduziert wurden. SATCAP04 **Build 8** enthält
  OTIT v1 (kompakt, pointerfrei: sechs Layer, Back-/Line-Screens und
  Sprite-Window) und tatsächliche VDP2-Kompositionsgeometrie. Echt getestete
  VDP1-/VDP2-Moduswechsel einschließlich Interlace 704×512 laufen exakt in
  derselben und neu geöffneten Arena. Synthetischer Maximaltest sechs
  vollständige Layer + 4 MiB Cartridge: 15.389.760 Bytes, bytegenauer
  Capture-Restore-Capture-Roundtrip, unter 16 MiB.
- P2.17/18: CS2-Datenport, DMA T1/T2, GET+DELETE ab Nichtnull-Index,
  PUTSECTOR-Append und Terminalcursor, TOC/File-Info/Q/R-W-Grenzen, zyklische
  Filter, vollständige globale Blockbesitz-Invarianten und READ FILE
  einschließlich EFLS-IRQ. OCD2 v2 speichert R-W-Gruppenzähler und playtype.
  Echte FAT16/32-Kommandoreplays und frühe Abweisung korrupter Zustände.
- P2.19: MSH2/SSH2 v2 enthält WDT-Divider/Rest/Enable/Mode und Sleep;
  vorbereitende Prüfung von IRQ-Tabelle, CPU-Rolle, Timing und VDP2-Mode.
  Echte Master-/Slave-WDT-Replays einschließlich maskierter Pending-IRQ.
- P3: LK-ABI v2, vertrauensgebundene Measure/Restore-API im realen
  Produktionsmodul, Worker-only, pausiert. Private Stagingregion aus
  bestehendem 20-MiB-Owner-Pool, keine neue Arena. Fehler vor Mutation,
  spätes Parken, keine ungeprüften Host-Pointer oder Callback-Rekonstruktion.
  FAT-Dateiformat SATSLT02, 320-Byte-Header, CRC, genaue Build-/Game-Bindung,
  zwei alternierende Banken mit Generation/readback. Beschädigter neuester
  Stand fällt auf vorherige verifizierte Bank zurück; zyklische/gekreuzte
  Bankketten werden nicht überschrieben. Keine allgemeine FAT-Reparatur.
- P4: gemeinsame Saturn-IGM-Route für Classic und Current, zehn manuelle
  Slots 0–9 inkl. Wrap, Save/Load, Fehlerstatus und read-only-Schutz.
- P5: separater automatischer Suspend-Punkt bei sauberem Exit/Power-off;
  kein Resume-Marker vor verifiziertem Schreiben und sauberem Abschluss.
  Schreibfehler hält den Gast pausiert für Retry, Cancel oder expliziten
  Discard. Cold Resume übernimmt BIOS/Region/Cartridge/Backup-Profil,
  lädt noch vor dem ersten Frame; frische Startoptionen bei Inkompatibilität.
  Hold B erzwingt frischen Start. Classic-Suspend-Karte ohne Screenshot;
  Current-Resume-Tab nutzt explizit denselben Suspendweg.
- P6 vorbereitet: Native-/Produktions-/Datei-/Frontend-Tests im CI-Skript,
  KPA-Build prüft neues Objekt und SD-State-README. SD-Paket enthält getrennte
  `/states/saturn/` und `/saves/saturn/`, mit Platz-/Kompatibilitätshinweisen.

## Was tatsächlich geprüft wurde
Lokaler x86_64-Host: gepinnte Yabause-Quellen (211 zum Hostbuild benötigte
exakt verifizierte Git-Blobs; nicht die vollständige 1226-Dateien-Inventarliste),
UBSan beim nativen Core, vollständige Host-Produktionssuite mit realem Flat
Module, Besitzer/Worker/FAT16/32/Slot/Resume-Fixtures; Replay, Kapazitäts- und
Datei-Fehlerfälle. Letztes Hostimage 6.556.352 Bytes, CRC 4b25bdcf, nur
`saturn_lk_get_api` exportiert, keine nicht aufgelösten Imports/DT_NEEDED/CRT-Hooks.
**64-Bit-Hostimage ist NICHT zum Flashen.** Alle 12 Rewind/Owner-Szenarien,
Neo Geo FAT16/32-Scanner, Moduspersistenz und Legacy-NES-Isolation bestanden.
Eingabe ASan/UBSan bestanden (LeakSanitizer wegen ptrace-Umgebung deaktiviert).
PS1-Frontend-Lifecycle (Slots, Suspend, beide Menüs, Fehler) bestand, vollständige
PS1-Suite hier wegen fehlender AVB-Quelldateien nicht ausgeführt. PC Engine
FAT-Regression benötigt dosfstools/mtools, hier nicht verfügbar.

## Nächster Schritt
1. GitHub Actions für exakt den neuen Commit prüfen: Saturn ARM/QEMU,
   Geolith, PS1 und vollständiger KPA-Build samt SD-Paket.
2. Falls rot: den tatsächlichen Fehler anhand der Job-Logs korrigieren,
   nie Tests abschwächen/überspringen. Insbesondere ARM-Pointerbreite,
   LK-Minimalheader, Menü-Compile, native Quellinventar/Archiv,
   QEMU-Laufzeit und Pakettest prüfen.
3. P6 erst als vollständig abgeschlossen markieren, wenn alle Pflichtjobs
   grün für exakt denselben SHA sind. P7 die dazu gehörenden Artefakte
   nach `delivery/final/` liefern, Hashes/Anleitungen/Lizenzen prüfen.
   P8 Manifest/Prüfbericht/Handover synchronisieren.
4. Physische Hardware, echte Spiele, Performance, SD-Latenz und
   Watchdog-Verhalten: HARDWARE_PENDING. Testplan:
   `docs/autonomous-completion/KPA_HARDWARE_TESTPLAN.md`.

Zustandsdateien sind nur innerhalb des exakten Build-/BIOS-/Medien-/
Launchprofils kompatibel. Frühere SATCAP04-Inkubationsstände sind inkompatibel;
ein 64-KiB-Backup ist kein vollständiger Spielstand. Beide Banken gemeinsam
sichern; genügend freien FAT16/32-Platz einplanen; exFAT ist nicht freigegeben.
