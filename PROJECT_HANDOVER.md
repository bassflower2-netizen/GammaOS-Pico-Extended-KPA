# Übergabe: GammaOS Pico Extended KPA — Saturn Restore / Slots / Suspend

Stand 31.12.2026 auf `work/glimmer-completion`. Der Software-Build gehört zu
`23dc692ed648f9df4b47c42dd708752721ef6d4a`. Die nachfolgende Übergabe ändert
nur Nachweise, Testplan und Paketwerkzeuge. Kein Merge nach `extended/lynx`,
kein Force-Push, kein Flashen. Die fremde Datei
`dev/lcm/H070D_18DM/h070d_18dm.c` bleibt unangetastet.

## Aktueller Prüfstand
- [Neo Geo](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52979335428) ist grün.
  [Extended KPA](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52979335393)
  hat sechs erfolgreiche Vorprüfungen einschließlich beider Saturn-Jobs.
  Beim Abgleich lief der abschließende Build. Das ZIP ist noch nicht geliefert.
- Bei Ordner-Lesefehlern und doppelten Einträgen verweigert die Software
  das Überschreiben des betroffenen Saturn-Slots. Neue FAT16/32-Tests decken
  auch verlorene Schreibbestätigungen und unterbrochenes Verzeichniswachstum ab.
- Die gemeinsame Saturn-Oberfläche zeigt frei, belegt oder unbekannt.
  Erneutes A bestätigt das Überschreiben, B oder Richtungswechsel brechen
  ab. Die Anzeigen für Speichern, Prüfen und Spielpause gibt es auf Deutsch.
- 423 deutsche Einträge lokal ohne Breitenwarnung. Der SD-Build kopiert
  beide zusätzlichen PS1-Quellhinweise mit.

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

## Nachweise und nächster Schritt
Der vollständige lokale Saturn-Hostlauf mit 1.226 geprüften Upstream-Dateien
und die lokalen PS1-, Neo-Geo- und Eingabetests bestanden. Der ARM-Lauf
prüfte unter QEMU den geladenen Core. Alle 159 Projektdateien im
ARM-Quellarchiv entsprachen dem lokalen Quellstand. Die Paketprüfung wies
38 fehlerhafte Eingaben zurück und ließ vorige Ausgaben intakt.
Die neue 32-Bit-Core-ID ist `12997892`. Die vorherige ID `ca29e15d`
gehört zu `4fd3728`. Alte Stände und beide Generationen getrennt sichern.

1. Zuerst den [KPA-Job](https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA/actions/runs/52979335393/job/164037902427)
   prüfen. Bei einem Fehler den tatsächlichen Fehler anhand des Logs beheben.
2. Nach Erfolg anhand von `delivery/final/README.md` die vier ZIPs desselben
   Laufs prüfen, das Testpaket erzeugen, zweimal vergleichen und testen.
3. Manifest, ZIP-Hash, Bericht und Übergabe erst nach erfolgreicher Prüfung
   auf den ausgelieferten Stand setzen. Den Code-SHA vom Dokumentationscommit
   unterscheiden. Kein automatischer Firmware-Eingriff.
4. Echte Hardware, Spiele, Leistung, Audio, SD-Latenz und Watchdog bleiben
   HARDWARE_PENDING. Testplan in `docs/autonomous-completion/KPA_HARDWARE_TESTPLAN.md`.
