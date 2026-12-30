# GammaOS Pico Extended KPA – Übergabe am 30.12.2026

Zielgerät ist ausschließlich KONKR Pocket Advance. Der Arbeitsbranch ist
`work/glimmer-completion` im Repository
`bassflower2-netizen/GammaOS-Pico-Extended-KPA`. Kein Force-Push, kein Merge
nach `extended/lynx`, kein Flashen. Den fremden lokalen Stand von
`dev/lcm/H070D_18DM/h070d_18dm.c` erhalten und aus allen Commits lassen.

## Wiedereinstieg

Glimmers Windows-Checkout liegt unter `C:\GB\GammaOSPicoWork`.
Die Fortsetzung erfolgte über GitHub in einer getrennten Linux-Umgebung.
Die Cloud hat den lokalen PC nicht synchronisiert. Vor dem Weiterarbeiten
im Windows-Checkout Branch, Origin, Status und Differenz zu
`origin/work/glimmer-completion` prüfen. Nur bei kompatibler Historie und
ohne Überschreiben lokaler Änderungen per Fast-Forward aktualisieren.
Nach einem Kontextwechsel zählt der echte Git-Stand vor dieser Notiz.

## Erreichter Stand

- P0 und P1 sind als Baseline und Audit dokumentiert. Die P1-Tabelle in
  `docs/autonomous-completion/STATE_COVERAGE.md` zeigt den historischen
  Ausgangspunkt. Aktuelle Änderungen stehen darüber.
- Bausteine 1–6 umfassen Hülle, Identität, Dienste, Pads, RAM und
  Komponenten-Staging bis `11df60d73fee0c3cd4847723658f1c66bf13deea`.
- **P2.7** ist im Quellstand `58099a7c50c797a76e22ad9310c47ab23600c080`
  implementiert. Die native Testbibliothek kann echte eigene In-Memory-
  Captures in der laufenden und einer neu geöffneten Sitzung laden.
  `saturn_engine_restore_native` bleibt auf `SATURN_ARENA_TESTING` beschränkt.
  Das unveränderte LK-ABI bietet noch keinen Spielstandimport.
- `SATCAP04` Build 2 ergänzt OSYS, OVID und OAUD. Der 32-Bit-Seed wird vor
  dem Schreiben auf 64 Bit erweitert. Ladefehler nach Beginn der Mutation
  parken den Emulator. Geänderte Backupdaten bleiben bis zur expliziten
  Veröffentlichung als geändert markiert.
- Pin `8926b0c6c347f8c5c755911ddb0ac695420ffbf8` von libretro/yabause.
  Aktiv sind Interpreter, Musashi, Software-VDP und scsp.c. Die
  FILE-Variante aus scsp2.c ist unbenutzt. IMPROVED_SAVESTATES nicht
  pauschal aktivieren. Musashis SaveState/LoadState sind am Pin leer.
- Die lokalen Prüfungen verwendeten die benötigten hashgeprüften
  Pin-Dateien. Die vollständige Manifestprüfung gehört zu den CI-Läufen.
  Nachweise, Grenzen und Run-IDs in
  `docs/autonomous-completion/VERIFICATION_REPORT.md`.

## Aktueller Quellstand

**P2.8** liegt auf `5eb34db3f7ced7b2869c3e1a330e577f7412f5a4`.
Ein späterer Dokumentationscommit ändert den getesteten Quellstand nicht.
`SATCAP04` Build 3 ergänzt OM68 und den Laufwerkszustand in OSYS.
Der Test mit laufendem 68000, dazwischen STOP und anschließendem Restore
ergab zuerst einen stehen gebliebenen Zähler. Mit OM68 stimmen beide
Richtungen und die aktive SCSP-Stimme in allen sechs Hostprofilen.
Der Medienvergleich umfasst Geometrie und den beim Öffnen bereits geprüften
ersten Datensektor. Er ist kein vollständiger Datenträger-Hash.

## Offene Arbeit

P2 bleibt in Arbeit. Zuerst die beiden Läufe 52682841016 und 52682841153
für den genannten Quellstand prüfen. Bei Fehlern den ersten fehlschlagenden
Schritt untersuchen. Bei Erfolg als nächsten Test eine laufende SCU-DMA
und eine unterbrochene CD-Datenübertragung wiederherstellen. Prüfungen
für SCSP-Hüllkurven und DSP sowie einen erzwungenen späten Ladefehler ergänzen. Vor Freigabe fremder Bytes die inhaltliche
Medienbindung, alle relevanten Feldgrenzen, Abhängigkeiten, Integrität und
Fehlerpfade vervollständigen. Die native Testfunktion darf keine offenen
Dateien entgegennehmen. Danach P3 für LK-ABI, Besitzer, Sitzung, Worker und
begrenzte FAT-Pfade, P4 für zehn manuelle Slots und P5 für getrenntes
Suspend/Resume. P6–P8 bleiben offen. Noch kein RC oder Hardwaretest.
