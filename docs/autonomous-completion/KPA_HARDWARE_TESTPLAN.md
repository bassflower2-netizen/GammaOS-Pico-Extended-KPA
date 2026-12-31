# KONKR KPA / GammaOS Pico Extended – Testplan für Saturn-Spielstände

**HARDWARE_PENDING** · Nur für KONKR Pocket Advance. Diese Prüfliste setzt
eine zum Paket passende, bereits eingerichtete Testumgebung voraus. Sie
beauftragt keine Installation der Firmware. Eigene Medien verwenden.

## Vorbereitung

1. Bisherige SD-Karte vollständig sichern. Eine separate FAT32-Karte für
   den Test vorbereiten. Saturn unterstützt hier FAT16 und FAT32. Jede Datei
   kann 16 MiB plus 320 Byte belegen. Für die elf Plätze mit je zwei
   Generationen und eine temporäre Datei rund 370 MiB je Spiel zuzüglich
   Reserve für Dateisystem und Backups einplanen.
2. ZIP-Prüfsumme mit `delivery/final/SHA256SUMS` auf GitHub abgleichen.
   Im entpackten Testpaket `python PRUEFEN.py` ausführen. Die Dateien
   `/cores/saturn.img` und `/cores/saturn.json` müssen zusammenpassen.
3. Eigene 512-KiB-Saturn-BIOS-Datei unter /bios/ und eigene ISO/BIN/CUE
   unter /roms/saturn/ ablegen; zugehörige CUE-Tracks direkt daneben.
4. Normale interne Backup-Dateien unter /saves/saturn/ getrennt sichern.
   Die neuen vollständigen Zustände liegen unter /states/saturn/.

## Prüfmatrix auf dem Gerät

| ID | Ablauf | Erwartetes Ergebnis |
|---|---|---|
| KPA-S01 | Saturn-Titel mit passendem BIOS und NTSC öffnen, einige Frames spielen, Slot 0 speichern, weiterlaufen, Slot 0 laden. | Bild, Ton, Spielzustand und Eingaben setzen am gespeicherten Punkt fort. Kein Boot/Reset beim Laden. |
| KPA-S02 | Slot 9 mit anderem Zustand speichern; Slot 0 und 9 abwechselnd laden. | Slots bleiben unabhängig; manuelle Slots 0–9 stehen im pausierten Saturn-Menü zur Wahl. |
| KPA-S03 | Spiel über Exit sauber schließen, erneut öffnen und Suspend wählen. | Suspend ist getrennt von manuellen Slots; BIOS/Region/Cartridge werden aus seiner geprüften Auswahl übernommen. |
| KPA-S04 | Gerät über die vorgesehene Powertaste aus laufendem Spiel ausschalten, dann normal einschalten (Resume on Power On aktiviert). | Suspend wird vor Abschluss geprüft gespeichert; automatischer Einstieg in den gespeicherten Zustand. |
| KPA-S05 | Gleiches mit Resume on Open aus; Classic-Suspend-Karte und Current-Resume-Tab jeweils explizit auswählen. | Beide Wege öffnen das Spiel über die gemeinsame geprüfte Suspend-Route; B beim Start erzwingt frische Auswahl. |
| KPA-S06 | Auf separater Testkarte einen bereits gesicherten Slot mit abweichendem BIOS- oder Medieninhalt oder neuer Core-Version laden. | Abweisung oder frische Startoptionen, kein Laden eines inkompatiblen Gastzustands. Ursprünglichen Inhalt wiederherstellen. |
| KPA-S07 | Schreibgeschützte oder zu volle Testkarte bei Speicheranforderung. | Sichtbare Fehlermeldung; gesunder Gast bleibt pausiert, Wiederholung oder Rückkehr möglich. Kein erfolgreicher Suspend behauptet. |
| KPA-S08 | PAL, 1-MiB- und 4-MiB-RAM-Cartridge, CUE mit Audio-Tracks prüfen. | Passende Optionen und Audio-/Video-/Speicherzustände konsistent; Leistung separat messen. |
| KPA-S09 | Neo Geo, PS1, PC Engine und bisherige GBA/SNES/weitere Systeme sowie beide Hauptmenüs kurz durchspielen. | Die Spielstände der anderen Systeme bleiben unverändert. Der nächste Core kann den gemeinsamen Speicher nutzen. |
| KPA-S10 | Im deutschen Pausenmenü einen freien Platz wählen. Laden drücken und anschließend zweimal unterschiedliche Zustände dort sichern. | Laden eines leeren Platzes meldet „frei“. Der erste Speichervorgang zeigt „Belegt“. Beim zweiten erscheint die Nachfrage zum Überschreiben. |
| KPA-S11 | Bei der Nachfrage B drücken, dann erneut Speichern wählen und die Auswahl wechseln. Den ursprünglichen Stand laden. | Beide Wege brechen die Bestätigung ab. Der erste Stand bleibt erhalten. Nur erneutes A auf derselben Auswahl bestätigt. |
| KPA-S12 | Lange BIOS-Namen und Deutsch auf beiden Menüpfaden prüfen. Anschließend den Start mit B abbrechen. | Auswahl und Dateiende bleiben sichtbar. Kein Text überdeckt die Werte. Die Auswahl verändert kein Backup. |

Strom und SD-Karte während des Schreibens verbunden lassen. Der synthetische
Softwaretest simuliert kurze Schreibvorgänge, verlorene Bestätigungen,
Verzeichnis-Lesefehler, doppelte Dateieinträge und beschädigte FAT-Ketten.
Ein echter Stromausfall und die Zuverlässigkeit realer SD-Karten sind damit
nicht geprüft.

## Protokoll je Test

Commit-SHA, Paket-SHA256, Gerät/Panel, FAT-Format, BIOS-Dateiname (keine
BIOS-Datei veröffentlichen), Medienart, PAL/NTSC, Cartridge-Größe,
Spielname, Test-ID, Ergebnis PASS/FAIL sowie sichtbarer Fehlercode. Bei
Leistungsmessungen Zeit für erste vollständige Medienmessung, Speichern,
Laden, FPS und Audio-Aussetzer notieren. Fotos/Video nur aus eigenem Test.
Keine Hardwareergebnisse ohne tatsächlichen Gerätetest eintragen.
