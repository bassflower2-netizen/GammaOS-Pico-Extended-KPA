# Project Handover — GammaOS Pico Extended KPA

- Clone (kanonisch): `C:\GB\GammaOSPicoWork` (Origin: https://github.com/bassflower2-netizen/GammaOS-Pico-Extended-KPA)
- Branch: `work/glimmer-completion`, HEAD: `bedc004b60f98a65d6e7c3846f0ce6f5d26b5d33` (= Referenz / origin/extended/lynx)
- BASELINE_VALIDATED_SHA: `bedc004…` (historische Runs 49035388368 + 49035388392, 12.12.2026; Artefakte ggf. abgelaufen → Baseline neu prüfen)
- LAST_FULLY_GREEN_SHA / VALIDATED_SOURCE_SHA: NICHT_ERMITTELT
- Zielgerät: KONKR Pocket Advance (KPA) ausschließlich. Status-Ziel: SOFTWARE_RC / HARDWARE_PENDING.

## Erledigt (P0 begonnen)
- Werkzeuge geprüft: Windows Git 2.56, Node, curl; kein `gh`, kein Python. WSL Ubuntu-24.04 aarch64: python3.12/gcc/make/git; fehlt arm-linux-gcc, qemu-arm.
- Workflows `.github/workflows/extended-kpa.yml` + `geolith-pico.yml`: Push-Filter um `work/glimmer-completion` erweitert (uncommittet).
- Audit begonnen: `engine.c` vollständig gelesen; Capture ist einseitig SATCAP03 (Upstream SaveState für Cart/Cs2/SH2×2/Sound/Scu/Smpc/Vdp1/Vdp2 + eigene CRAM/ORTC/OTIM/ONOI/OPAD/WRAM); kein Import/Restore in `lk_api`/`state_io`/`saturn_lk_host`. Upstream-Pin Yabause `8926b0c…`; LoadState-Pendants vorhanden, Sicherheitsverhalten ungeprüft.

## Offene Pflichtpunkte
P0: Fortschrittsdateien (dieses Paket), Workflow-Commit, Baseline-CI. P1–P8: offen (siehe SPRINT_STATUS.md).

## Letzter ursächlicher Fehler
Keiner (kein Build/CI noch ausgeführt in dieser Arbeitslinie).

## Uncommittete Änderungen
- `.github/workflows/extended-kpa.yml`, `geolith-pico.yml` (Arbeitsbranch-Filter)
- Fremde, vorbestehende Dirty-Datei `dev/lcm/H070D_18DM/h070d_18dm.c` — NICHT anfassen/committen.
- Fortschrittsdateien aus diesem Paket.

## Entscheidungen
- Arbeitsbranch nur exakter Name zu den zwei Workflows; kein Force-Push, keine Merge in extended/lynx.
- Build/Test primär über GitHub Actions + WSL. SATCAP03 bleibt internes Capture-Bring-up.
- Manuelle Slots 0..9 strikt getrennt vom automatischen Suspend/Resume.

## Nächste konkrete Aktion
Workflow-Änderungen committen/pushen → Baseline-CI beobachten; parallel Rest-Audit (`state_io`, `lk_api`, Tests, `emu/saturn/*`, Upstream LoadState) und `STATE_COVERAGE.md` aus echtem Code ableiten.
