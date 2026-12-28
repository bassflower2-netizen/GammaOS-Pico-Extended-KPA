# Project Handover — GammaOS Pico Extended KPA

- Clone (kanonisch): `C:\GB\GammaOSPicoWork` (Origin: https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA)
- Branch: `work/glimmer-completion`, HEAD: `36e2d36474e2dd74046fb2d3b1054789a3dde7ce`
  (= Baseline, gepusht; origin/extended/lynx bleibt bei `bedc004…`)
- BASELINE_VALIDATED_SHA: `36e2d36` (CI-Runs 52314089786 geolith-pico +
  52314089930 extended-kpa, beide success)
- LAST_FULLY_GREEN_SHA / VALIDATED_SOURCE_SHA: NICHT_ERMITTELT
- Zielgerät: KONKR Pocket Advance (KPA) ausschließlich. Status-Ziel:
  SOFTWARE_RC / HARDWARE_PENDING.

## Erledigt
- P0: Werkzeuge geprüft (Windows: Git 2.56, Node, curl; kein gh/Python.
  WSL Ubuntu-24.04 aarch64: python3.12/gcc/make/git/curl; fehlt arm-linux-gcc,
  qemu-arm → primär GitHub Actions). Workflows um Arbeitsbranch erweitert.
  Baseline-CI grün (s. o.).
- P1: Saturn-Audit abgeschlossen → `docs/autonomous-completion/STATE_COVERAGE.md`.
  Kernergebnisse: Export ist einseitig SATCAP03 (Upstream SaveState
  Cart/Cs2/SH2×2/Sound/Scu/Smpc/Vdp1/Vdp2 + eigene CRAM/ORTC/OTIM/ONOI/OPAD/WRAM);
  kein Import/Restore in `lk_api`/`state_io`/`emu/saturn`; `IMPROVED_SAVESTATES`
  nicht definiert; Upstream-LoadStates vorhanden, aber unvalidiert (kein
  Größen-/Wertebereichs-Schutz am Funktionskopf). Gepinnter Upstream-Yabause:
  WSL `~/yab/yab` @ `8926b0c…` (nicht /tmp — verschwindet zwischen Aufrufen).

## Offene Pflichtpunkte
P2 (Restore/Replay) IN ARBEIT; P3–P8 offen. Details: SPRINT_STATUS.md.

## Letzter ursächlicher Fehler
Keiner (Baseline-CI grün; kein Implementierungsfehler bisher).

## Uncommittete Änderungen
- `docs/autonomous-completion/{STATE_COVERAGE,VERIFICATION_REPORT}.md`,
  `PROJECT_HANDOVER.md`, `SPRINT_STATUS.md` (Stand-Sync).
- Fremde, vorbestehende Dirty-Datei `dev/lcm/H070D_18DM/h070d_18dm.c` —
  NICHT anfassen/committen.

## Entscheidungen
- Arbeitsbranch nur exakter Name zu den zwei Workflows; kein Force-Push,
  keine Merge in extended/lynx.
- Build/Test primär über GitHub Actions + WSL. SATCAP03 bleibt internes
  Capture-Bring-up, kein ladbarer Spielstand.
- Manuelle Slots 0..9 strikt getrennt vom automatischen Suspend/Resume.

## Nächste konkrete Aktion
1. Stand-Sync committen/pushen (nur die 4 Fortschrittsdateien).
2. P2: Offene Audit-Punkte aus STATE_COVERAGE.md abschließen
   (Detail-Inventar Cs2/Cart/Scu/Vdp1/Vdp2 SaveState, SoundLoadState ohne
   IMPROVED_SAVESTATES, Größen-/Stack-Budget), dann Restore-Design und
   Implementierung mit Replay-/Reopen-Tests.
