# GammaOS Pico Extended KPA – Übergabe am 30.12.2026

Zielgerät ist ausschließlich KONKR Pocket Advance. Der Arbeitsbranch ist
`work/glimmer-completion` im Repository
`bassflower2-netizen/GammaOS-Pico-Extended-KPA`. Kein Force-Push, kein Merge
nach `extended/lynx`, kein Flashen. Den fremden lokalen Stand von
`dev/lcm/H070D_18DM/h070d_18dm.c` erhalten und aus allen Commits lassen.

## Wiedereinstieg

Aktiver sauberer Worktree: `C:\GB\GammaOS-CleanWork`, Branch
`work/glimmer-completion-clean` (Tracking `origin/work/glimmer-completion`).
Der alte Checkout `C:\GB\GammaOSPicoWork` ist veraltet und enthält die
fremde Änderung an `dev/lcm/H070D_18DM/h070d_18dm.c` — diese Datei aus
allen Commits lassen. Nach einem Kontextwechsel Git-Stand prüfen
(`git status --short --branch`, `git rev-parse HEAD`,
`git rev-list --left-right --count HEAD...origin/work/glimmer-completion`),
dann nur `PROJECT_HANDOVER.md` und `SPRINT_STATUS.md` lesen und mit dem
dokumentierten nächsten Schritt fortfahren. Lokale Builds: WSL Ubuntu-24.04,
`bash cores/yabause-pico/build_native.sh "$HOME/yab/yabause" "$HOME/yab/out-native" host`
(Pin liegt unter `~/yab/yabause`, HEAD `8926b0c…`). Kein lokaler ARM-
Compiler/QEMU — dafür GitHub Actions nutzen.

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
- **P2.13 (`bf9622a`)** ist lokal grün (Host-Build, 435 „passed") und auf
  GitHub gepusht; beide CI-Läufe erfolgreich (KPA 52821427622, Geolith
  52821427549). `saturn_cd_check` erzwingt die strikte Transferinvariante
  (count/current/first/available, ausgerichteter Offset; PUTSECTOR mit
  first=0). Der SCU-Preflight in `check_core` verlangt eindeutige
  Interrupt-Vektoren und Level ≤ 15. Video-Header-Prüfung war bereits über
  `saturn_state_envelope_validate` vorhanden — nicht dupliziert. Lehren:
  Nach Daten-Restore immer `saturn_state_seal` nachziehen (sonst lehnt die
  Envelope das Siegel ab). Die SCU-DMA-Register werden im Pin vor Verwendung
  maskiert; strenge Bounds-Ablehnung würde legitime Roundtrips ablehnen —
  daher keine DMA-Bounds-Prüfung. `SaturnVdp1RestoreMode` gibt `void` zurück.
- **P2.14 (`c13b237`)**: PUT-Invarianten in `saturn_cd_check` ergänzt
  (PUT ⇒ available == count und Blockgröße jedes der count Blöcke ==
  putsectsize; Ablehnungs-Tests für PUT available≠count, falsche
  Blockgröße sowie Info-Grenzwerte cursor==span 408/10/407 in `cd_test.c`).
  Host-Build grün (435 „passed"), CI erfolgreich: KPA 52839270876,
  Geolith 52839270799. Die Info-Transfer-Prüfung `< span` bleibt
  unverändert — die Arraygrenzen des Pins belegen sie (Typ 0/1/3/4;
  Typ 2 Modulo, aber cursor==3048 ⇒ fileinfo[256]-OOB). GET+DELETE:
  Read-Pfade nutzen `block[datanumsecttrans]` direkt; Free-Loop
  `[first, first+count)` ist durch `count<=available-first` abgedeckt —
  keine Codeänderung nötig.
- **P2.15 (`54af493`)**: Alle 32 SCSP-Stimmen gleichzeitig aktiv mit
  eigener Tonhöhe, Hüllkurvenraten und LFO; bytegenaues Replay in laufender
  und neu geöffneter Arena. Host-Build grün (436 „passed"), CI läuft:
  KPA 52844857950, Geolith 52844857916. Lehre: Registerfenster-Stride pro
  Stimme ist `0x20` (31·0x20 = 0x3e0); die serialisierte Struktur nutzt
  Stride 30 — beides nicht verwechseln.

## Wiedereinstieg in die Entwicklung

1. Für `54af493` (P2.15) laufen KPA 52844857950 und Geolith 52844857916;
   Ergebnis in `VERIFICATION_REPORT.md` eintragen, bei Rot Protokoll
   abrufen und Ursache beheben (kein Test abschwächen).
2. **Nächster Schritt — P2.16:** VDP-Moduswechsel (z. B. Auflösung/Interlace-
   Wechsel zwischen Capture und Replay bzw. Moduswechsel während der
   Sitzung) bytegenau nachweisen; danach Konsistenzprüfungen für
   beschädigte Spielstände (frühe Ablehnung erhält Gastzustand,
   kontrolliertes Parken bei späten Ladefehlern — teils schon in P2.9).
   P2 ist offen: der Import akzeptiert nur eigene, unveränderliche
   Speicherabbilder im nativen Test. CRC-32 und FNV-1a sind keine
   Authentifizierung fremder Dateien.
3. P3 umfasst die versionierte LK-Schnittstelle, Pairing-Prüfungen,
   Owner, Sitzung und Worker. Den vollständigen Medienvergleich auf dem
   pausierten Worker mit messbaren Kosten und Watchdog-Bedienung ausführen.
   Den laufenden Emulator bei einem Fehler vor der Mutation erhalten.
   Geprüfte FAT-Veröffentlichung, Remount und Fehlererholung durchtesten.
4. P4 umfasst zehn manuelle Slots in beiden Menüs, P5 ein unabhängiges
   Suspend/Resume. P6–P8 und Hardwaretests sind offen. Kein RC.
