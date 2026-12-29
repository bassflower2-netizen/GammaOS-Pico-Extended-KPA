# Project Handover — GammaOS Pico Extended KPA

- Clone (kanonisch): `C:\GB\GammaOSPicoWork` (Origin: https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA)
  WSL-Pfad für Projektänderungen: `/mnt/c/GB/GammaOSPicoWork`. Keine weiteren
  Projektkopien verwenden.
- Branch: `work/glimmer-completion`, HEAD: `17b556e` (gepusht, CI grün:
  Runs 52470270458 extended-kpa + 52470270288 geolith-pico, beide
  completed/success). origin/extended/lynx bleibt bei `bedc004…`.
- BASELINE_VALIDATED_SHA: `36e2d36` (CI-Runs 52314089786 geolith-pico +
  52314089930 extended-kpa, beide success). Diese Runs gehören zu 36e2d36;
  `9dc4aa0` ist reiner Dokumentationscommit.
- LETZT GRÜN: `17b556e455c61f1837e54fcfbd909d7e3a689076`
  (CI-Runs 52470270458 extended-kpa + 52470270288 geolith-pico, beide
  completed/success). Enthält P2-Baustein 3 (staged Owned-Service-Restore).
  Vorher grün: `b278924` (Baustein 2, SATCAP04/IDNT) und `b7123cc`
  (Baustein 1).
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
- P2 Baustein 1 (`6974f30`+Fix `b7123cc`): Owned-Restore-Setter
  (rtc/ticks/noise) + reiner SATCAP03-Hüllen-Vorprüfer. Test grün.
- P2 Baustein 2 (`1f2340b`, Tests `b278924`): SATCAP04 mit IDNT-Chunk
  (build_id, PAL, cart_mib, media_present+fingerprint FNV-1a über Skalar-
  Geometrie via `saturn_fat_cd_identity()`, bios_present, noise_seed);
  Envelope validiert IDNT + CRAM-Kreuzcheck. Alle Capture-Tests auf v4.
- P2 Baustein 3 (`17b556e`): staged Restore der Owned-Services
  `saturn_state_restore()` — Phase 1 Hüllen-Validierung, Phase 2
  Identitätsbindung, Phase 3 Staging/Preflight (inkl. `*_restore_check`-
  Trennungen in rtc/ticks), Phase 4 Apply; Ablehnung erhält alle Dienste.
  Neuer Test `state_restore_test.c` (Happy, 6 Identitätsvarianten, ONOI-0,
  Magic, Clock-Bindung, externer Pfad) in `build_native.sh`. Zusätzlich
  Envelope-Magic jetzt voll 8 Bytes (`magic_is`) — SATCAP03 mit falscher
  Version-Feld-Tarnung wird abgelehnt. Lokal UBSan grün (alle 3 Tests).
  **KEIN vollständiger Maschinen-Restore**: noch keine OPAD/CRAM/WRAM-
  und keine Upstream-Chunk-Restores.

## Offene Pflichtpunkte

P2 weiter: Baustein 4 (OPAD-Restore über `saturn_pad_restore` mit
Preflight-Validierung gegen die Publish-Invarianten, in
`saturn_state_restore` verdrahtet), danach CRAM/WRAM und Upstream-
LoadState-Staging, LK-API/Loader/Owner/Session/Worker-Verdrahtung,
Replay-/Reopen-Tests am gepinnten Core. Danach P3–P8. Details:
SPRINT_STATUS.md.

## Letzter ursächlicher Fehler

Keiner offen. (Restore-Test scheiterte anfangs an Clock-Bindung und
Envelope-Magic: `name_is` verglich nur 4 Bytes, SATCAP03 passierte;
behoben durch volles 8-Byte-`magic_is` in state_envelope.c.)

## Uncommittete Änderungen

Nur noch die fremde, vorbestehende Dirty-Datei
`dev/lcm/H070D_18DM/h070d_18dm.c` — NICHT anfassen/committen.

## Entscheidungen

- Arbeitsbranch nur exakter Name zu den zwei Workflows; kein Force-Push,
  keine Merge in extended/lynx.
- Build/Test primär über GitHub Actions + WSL. SATCAP03 bleibt internes
  Capture-Bring-up, kein ladbarer Spielstand.
- Manuelle Slots 0..9 strikt getrennt vom automatischen Suspend/Resume.

## Nächste konkrete Aktion

P2 Baustein 4: OPAD-Restore in `pad.c/.h` (`saturn_pad_restore_check`
+ `saturn_pad_restore`, Wire-Konsistenz gegen `publish()` prüfen,
pressed-Bits dekodieren, erst dann `PORTDATA1/2` neu publizieren),
Verdrahtung in `state_restore.c`, Test-Erweiterung in
`state_restore_test.c`, lokaler UBSan-Lauf, Commit + Push, CI abwarten.
Erst dann P3–P8.
