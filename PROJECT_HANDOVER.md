# Project Handover — GammaOS Pico Extended KPA

- Clone (kanonisch): `C:\GB\GammaOSPicoWork` (Origin: https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA)
  WSL-Pfad für Projektänderungen: `/mnt/c/GB/GammaOSPicoWork`. Keine weiteren
  Projektkopien verwenden.
- Branch: `work/glimmer-completion`, HEAD: `b7123cc` (gepusht).
  origin/extended/lynx bleibt bei `bedc004…`.
- BASELINE_VALIDATED_SHA: `36e2d36` (CI-Runs 52314089786 geolith-pico +
  52314089930 extended-kpa, beide success). Diese Runs gehören zu 36e2d36;
  `9dc4aa0` ist reiner Dokumentationscommit.
- LETZT GRÜN: `b7123cc` (CI-Runs 52419424976 geolith-pico +
  52419424606 extended-kpa, beide completed/success). Enthält P2-Baustein 1
  inkl. Testfix (`fail=0` vor Ticks-Rebind in `service_capture_test.c`).
- LAST_FULLY_GREEN_SHA / VALIDATED_SOURCE_SHA (RC): noch NICHT_ERMITTELT
  (erst nach grüner Vollkette auf dem RC-SHA).
- Zielgerät: KONKR Pocket Advance (KPA) ausschließlich. Status-Ziel:
  SOFTWARE_RC / HARDWARE_PENDING.

## Bestätigte Fakten (28.–29.12., gegen Code verifiziert)

- Upstream-Yabause-Pin: `8926b0c6c347f8c5c755911ddb0ac695420ffbf8`.
  Gepinnter Checkout: WSL `/home/dennis_scheffler/yab/yabause` (Git-verifiziert;
  enthält z. B. top-level `AUTHORS`, Quellen direkt unter `src/`). Nicht /tmp.
- Build-Auswahl: Standard `USE_SCSP2=0` → `scsp.c` (nicht scsp2.c).
  Signaturen in vorbereitetem Baum bzw. Roh-Upstream:
  `int SoundSaveState(void ** stream)` (scsp.c, Header `"SCSP", 2`),
  `int SoundLoadState(const void * stream, int version, int size)`.
  Die FILE*-Varianten existieren nur in scsp2.c/h (nur bei USE_SCSP2=1).
- Upstream-Header-Versionen (`MemStateWriteHeader(stream, …)`):
  CART=1, CS2=2, SCU=1, SH1/MSH2/SSH2=1, SMPC=3, VDP1=1, VDP2=1, OTHR=1.
- `prepare_source.py` Aufruf exakt:
  `<Upstream-Repository-Root> <frischer, noch nicht existierender Zielordner>`
  (Exitcode + volle Fehlermeldung prüfen; keine Pfad-Raten/Symlink-Wrapper).
  Linux-Pfadoperationen/Vorbereitung vollständig in WSL.
- `IMPROVED_SAVESTATES` wird NICHT aktiviert (LK-Build nutzt Legacy-SavePaths).

## Erledigt

- P0: Werkzeuge geprüft (Windows: Git 2.56, Node, curl; kein gh/Python.
  WSL Ubuntu-24.04 aarch64: python3.12/gcc/make/git/curl; fehlt arm-linux-gcc,
  qemu-arm → primär GitHub Actions). Workflows um Arbeitsbranch erweitert.
  Baseline-CI grün (s. o.).
- P1: Saturn-Audit abgeschlossen → `docs/autonomous-completion/STATE_COVERAGE.md`.
  SCSP-Frage geklärt (s. Bestätigte Fakten); Restore-Ziel SATCAP04 mit
  IDNT-Chunk + Zweiphasen-Import (Design, noch nicht implementiert).
- P2 (Baustein 1, in diesem Commit): Owned-Restore-Setter
  `saturn_rtc_restore`, `saturn_ticks_restore`, `saturn_noise_restore`
  (Validierung, Ablehnung erhält Zustand) + reiner, nicht-mutierender
  SATCAP03-Hüllen-Vorprüfer `state_envelope.c/.h` (Reihenfolge/Versionen,
  Wertkonsistenz aller Owned-Chunks, Offset-Meldung für künftigen Import).
  Executable Test `state_envelope_test.c` in `build_native.sh` verdrahtet;
  lokaler WSL-Lauf mit UBSan grün (RUN_EXIT=0). **Dies ist KEIN vollständiger
  Maschinen-Restore** — nur Hüllen-Vorprüfung + Owned-Setter.

## Offene Pflichtpunkte

P2 weiter: SATCAP04-IDNT, Staging-Import über LK-API/Loader/Owner/Session/
Worker, Replay-/Reopen-Tests am gepinnten Core. Danach P3–P8. Details:
SPRINT_STATUS.md.

## Letzter ursächlicher Fehler

Keiner offen. (CI auf `6974f30` scheiterte am `service-capture-test`:
Test setzte globales `fail=1` für Fault-Injection und setzte es nie zurück;
Fix in `b7123cc` — 1 Zeile, nur Test. Danach beide Runs grün.)

## Uncommittete Änderungen

Nach diesem Commit nur noch: fremde, vorbestehende Dirty-Datei
`dev/lcm/H070D_18DM/h070d_18dm.c` — NICHT anfassen/committen.

## Entscheidungen

- Arbeitsbranch nur exakter Name zu den zwei Workflows; kein Force-Push,
  keine Merge in extended/lynx.
- Build/Test primär über GitHub Actions + WSL. SATCAP03 bleibt internes
  Capture-Bring-up, kein ladbarer Spielstand.
- Manuelle Slots 0..9 strikt getrennt vom automatischen Suspend/Resume.

## Nächste konkrete Aktion

P2 Baustein 2: SATCAP04-Envelope mit IDNT-Chunk (Build-/Medien-/BIOS-
Bindung aus vorhandenen Mechanismen ableiten — `bios.h`/`fat_cd.h`
bieten nur present/fault/bind; keine Hash-Accessoren) + Staging-Import
und Replay-Test am gepinnten Core. Erst dann P3–P8.
