# KONKR KPA / GammaOS Pico Extended – Testplan für Saturn-Spielstände

**Status: HARDWARE_PENDING.** Erst nach grüner vollständiger CI am identischen
Git-Commit ein Testpaket ausliefern. Dieser Plan ist kein Flash-Auftrag und
enthält keine Firmware oder fremden Spiel-/BIOS-Dateien.

## Vorbereitung

1. SD-Karte sichern und eine FAT16-/FAT32-Testkarte verwenden. Für Saturn wird
   exFAT aktuell nicht unterstützt. Für einen Spielstand sind bis zu 16 MiB
   plus Dateikopf nötig; zwei Kopien je Slot und temporäre Schreibreserve
   einplanen (mindestens 353 MiB für die elf logischen Slots eines Spiels).
2. Nur das zum geprüften Commit gehörende KPA-Testpaket verwenden. Manifest
   und SHA256SUMS abgleichen. /cores/saturn.img und /cores/saturn.json
   müssen aus demselben Paket stammen.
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
| KPA-S06 | Auf separater Testkarte einen bereits gesicherten Slot mit seitlich verändertem BIOS-/Medieninhalt oder neuer Core-Version laden. | Abweisung oder frische Startoptionen, kein Laden eines inkompatiblen Gastzustands. Ursprünglichen Inhalt wiederherstellen. |
| KPA-S07 | Schreibgeschützte oder zu volle Testkarte bei Speicheranforderung. | Sichtbare Fehlermeldung; gesunder Gast bleibt pausiert, Wiederholung oder Rückkehr möglich. Kein erfolgreicher Suspend behauptet. |
| KPA-S08 | PAL, 1-MiB- und 4-MiB-RAM-Cartridge, CUE mit Audio-Tracks prüfen. | Passende Optionen und Audio-/Video-/Speicherzustände konsistent; Leistung separat messen. |
| KPA-S09 | Neo Geo, PS1, PC Engine und bisherige GBA/SNES/weitere Systeme sowie beide Hauptmenüs kurz durchspielen. | Keine geänderte Zustandsdatei der anderen Kerne, kein blockierter Core-Owner. |

Nicht absichtlich die Stromversorgung während eines Schreibvorgangs an der
einzigen produktiv genutzten Karte unterbrechen. Die Softwaretests decken
bereits kurze Schreibvorgänge, beschädigte Payloads, zyklische und zwischen
den Slot-Kopien gekreuzte FAT-Ketten ab.

## Protokoll je Test

Commit-SHA, Paket-SHA256, Gerät/Panel, FAT-Format, BIOS-Dateiname (keine
BIOS-Datei veröffentlichen), Medienart, PAL/NTSC, Cartridge-Größe,
Spielname, Test-ID, Ergebnis PASS/FAIL sowie sichtbarer Fehlercode. Bei
Leistungsmessungen Zeit für erste vollständige Medienmessung, Speichern,
Laden, FPS und Audio-Aussetzer notieren. Fotos/Video nur aus eigenem Test.
Keine Hardwareergebnisse ohne tatsächlichen Gerätetest eintragen.
