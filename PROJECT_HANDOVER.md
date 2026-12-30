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

## Fortschritte bis P2.12

Der letzte Codecommit ist `71a4377f077c453cf9f4b1fe4f78d19a12053d59`.
Danach können reine Änderungen der Dokumentation folgen. Die Messwerte,
Workflows und Quellstände stehen im Prüfbericht.

- P2.8 (`5eb34db3`) ergänzt OM68 und den Laufwerkszustand für laufenden
  68000, STOP und CD-DA. Die Gesamtprüfungen für P2.7 und P2.8 sind grün.
- P2.9 (`601caeb5`) speichert den fehlenden CD-Zeitzähler und die tatsächlichen
  Filterwege in OCD2. Ein unterbrochener GET über zwei Sektoren läuft nach
  HBlank-DMA bytegenau weiter. Ein Lesefehler im letzten VDP2-Block hält
  die Sitzung mit weiterhin lesbarem, geändertem Backup an.
- P2.10 (`3b7dc52f`) korrigiert die SCSP-Registerfenster für 32 Stimmen,
  den Übergang inaktiver Stimmen und den SCU-Datenport. ODSP speichert die
  Registerbänke des Sound-DSP. Der SCU-DSP führt ein eigenes Testprogramm aus.
- P2.11 (`1e02b3a0`) ergänzt in OVID v2 das für die Zeichnung verwendete
  Pixelformat und die RGB565-Ausgabe für Halbbilder. ICRC prüft den gesamten
  Inhalt bis einschließlich des ICRC-Headers. Änderungen für Negativtests
  mit `saturn_state_seal` neu versiegeln, wenn die Feldprüfung erreicht werden soll.
- P2.12 (`71a4377f`) verwendet SATCAP04 Build 7 und OSYS v2. Die Geräteuhr
  bleibt lokal. Zeitdifferenzen werden zur geladenen Gastzeit addiert.
  Bei eingelegter CD vor einer wiederherstellbaren Aufnahme sowie nach
  jedem Öffnen vor dem ersten Import `saturn_engine_measure_media()` ausführen.
  Diese explizite Operation liest alle ISO/BIN-Dateien einmal. Erfolg wird
  nur für die unveränderte Sitzung gespeichert. Leseabbruch erlaubt Retry.
  Die Aufnahme und das Laden selbst lösen keine Medienlesevorgänge aus.

## Wiedereinstieg in die Entwicklung

1. GitHub-Branch mit diesem Stand vergleichen. Alle acht Workflows von
   P2.9 bis P2.12 sind erfolgreich abgeschlossen. Für 71a4377f sind
   KPA 52711339729 und Geolith 52711339701 grün. Die ARM-Prüfung umfasst
   das gepackte Modul mit BIOS/CD unter QEMU. Keine Wiederholung für
   reine Änderungen der Dokumentation erforderlich.
2. P2 ist offen. Der aktuelle Import akzeptiert nur eigene, unveränderliche
   Speicherabbilder im nativen Test. Vor einem öffentlichen Dateipfad die
   ausstehenden Feldgrenzen und Laufzeitbindungen absichern. Insbesondere
   CS2-Infoübertragungen an der Längengrenze, GET+DELETE und PUT, weitere
   DMA-Zustände, SCSP-Stimmen und VDP-Moduswechsel mit echten Frames testen.
   CRC-32 und FNV-1a sind keine Authentifizierung fremder Dateien.
3. P3 umfasst die versionierte LK-Schnittstelle, Pairing-Prüfungen,
   Owner, Sitzung und Worker. Den vollständigen Medienvergleich auf dem
   pausierten Worker mit messbaren Kosten und Watchdog-Bedienung ausführen.
   Den laufenden Emulator bei einem Fehler vor der Mutation erhalten.
   Geprüfte FAT-Veröffentlichung, Remount und Fehlererholung durchtesten.
4. P4 umfasst zehn manuelle Slots in beiden Menüs, P5 ein unabhängiges
   Suspend/Resume. P6–P8 und Hardwaretests sind offen. Kein RC.
