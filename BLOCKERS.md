# Blocker / offene Nachweise

- P2.16 früherer RGB-Mode-Switch-Mismatch lokal behoben; exaktes Replay und
  Reopen bestanden. P2.17–19 und P3–5 haben bestandene Hostprüfungen.
- Vollständige ARM/QEMU-Saturn-CI, PS1/Geolith/PCE-Regression und
  tatsächlicher KPA-Firmware-/SD-Paketbuild für diesen Commit sind erforderlich.
  In der lokalen Scratch-Umgebung fehlen ARM/QEMU, vollständiges
  Upstream-Inventar, AVB-Teile für PS1 und dosfstools/mtools für PCE.
  Das ist eine Nachweisgrenze, kein als behoben behaupteter Buildfehler.
- Physisches Zielgerät nicht getestet. Kein Flashen, keine Freigabe zur
  produktiven Benutzung/Spiellistenkompatibilität. Hardware-Testplan vorhanden.
- Fremde Dirty-Datei `dev/lcm/H070D_18DM/h070d_18dm.c` nicht anfassen.
