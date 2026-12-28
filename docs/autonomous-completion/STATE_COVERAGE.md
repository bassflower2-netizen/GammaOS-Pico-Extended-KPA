# State Coverage — Saturn (Yabause-Pin 8926b0c…)

Entwurf aus bisherigem Audit; Vollständigkeit erst nach Rest-Audit zu bestätigen.

| Komponente | Veränderlicher Zustand | Export (Capture SATCAP03) | Import/Restore | Testnachweis |
|---|---|---|---|---|
| SH-2 MSH2 / SSH2 | CPU-, Interpreter-/Scheduler-Zustand | `SH2SaveState` je CPU | FEHLT | offen |
| Cart / Cs2 | Cartridge, CS2 | `CartSaveState`, `Cs2SaveState` | FEHLT | offen |
| Sound (SCSP/68000) | Audio, CDDA-FIFO | `SoundSaveState` | FEHLT | offen |
| SCU/DMA/DSP | Bus-/DMA-Zustand | `ScuSaveState` | FEHLT | offen |
| SMPC/Controller | Eingabe/Pad | `SmpcSaveState` + OPAD (256 B je Port) | FEHLT | offen |
| VDP1 / VDP2 / Titan | Video, Framebuffer, Renderer | `Vdp1SaveState`, `Vdp2SaveState` | FEHLT | offen |
| CD-Controller/Medien | Position/Zustand | über Upstream SaveState-Pfade (zu verifizieren) | FEHLT | offen |
| RAM-Cartridge | DRAM 0/1/4 MiB | CRAM | FEHLT | offen |
| RTC / Timing / Noise | ORTC, OTIM, ONOI | eigene Header-Komponenten | FEHLT | offen |
| Backup-/WRAM | BupRam + High/Low Wram je 1 MiB | WRAM | FEHLT (Backup separat persistent) | offen |

Regeln: Kein memcpy der Arena; keine Host-/Callback-Pointer als Datei-Daten; Import erst nach Vollvalidierung in Staging; Restore nur pausiert im serialisierten Worker.
