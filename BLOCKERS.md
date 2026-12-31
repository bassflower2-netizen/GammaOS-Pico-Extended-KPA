# Noch offene Nachweise

Software-seitig abgeschlossen (31.12.2026, Softwarestand
`23dc692ed648f9df4b47c42dd708752721ef6d4a`): Extended-Run 52979335393 und
Geolith-Run 52979335428 sind `completed/success`; das Testpaket
`GammaOS-Pico-KPA-23dc692-ALPHA.zip` (SHA256
`9524753c46f199968abb7350e7c63948847707ddbfc3bf0b76a02791211ee618`) wurde
zweimal byte-identisch gebaut und besteht `test_package.py`. Die früheren
Blocker „KPA-Integrationsjob läuft“ und „fertiges KPA-Artefakt / ZIP-Hashes
fehlen“ sind damit erledigt.

Verbleibend, nur am physischen Zielgerät entscheidbar (HARDWARE_PENDING):

- Start, Menüführung Classic/Current, Saturn-/PS1-/Neo-Geo-/PCE-Laufzeit,
  Suspend/Resume und Spielstände auf dem KPA.
- Spielekompatibilität, Leistung (FPS), Audio-/Video-Synchronisation,
  SD-Latenz und Watchdog-Verhalten mit echten Medien.

Kein Flashen. Die fremde Datei `dev/lcm/H070D_18DM/h070d_18dm.c` bleibt unberührt.
