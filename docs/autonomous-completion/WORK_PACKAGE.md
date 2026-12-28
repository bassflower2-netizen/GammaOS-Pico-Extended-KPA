# Work Package — GammaOS Pico Extended KPA, Software-Abschluss P0–P8

Quelle: GLIMMER_STARTPROMPT.txt v1.0 (28.12.2026). Zielgerät ausschließlich KONKR Pocket Advance.
Referenzcommit `bedc004b60f98a65d6e7c3846f0ce6f5d26b5d33`, Branch `work/glimmer-completion`.

Pakete: P0 Vorprüfung/Checkout · P1 Saturn-Zustand-Audit (STATE_COVERAGE.md) ·
P2 Geprüftes Restore + Replay · P3 Worker-/ABI-/Dateiintegration ·
P4 Manuelle Slots 0..9 (beide Menüpfade) · P5 Automatisches Suspend/Resume ·
P6 Regression + vollständige CI · P7 KPA-Testpaket in `delivery/final/` ·
P8 Abschlussbelege.

Fertigkriterien: A vollständiger Saturn-Zustand inkl. Renderer/Timing beschrieben/erfasst/wiederherstellbar;
B Same-Build-Replay-/Reopen-Tests Host + ARM/QEMU am gepinnten Core; C Slots in beiden Menüpfaden geprüft;
D Suspend/Resume unabhängig inkl. Fehlerpfade; E alle bisherigen Systeme/Menüpacks bestehen Regression;
F vollständige KPA-Firmware + eigenständige Prüfungen grün für ausgelieferten SHA; G Lieferung vollständig,
gehasht, lizenziert, deutsch dokumentiert; H Übergabe/Manifest/Prüfbericht/Git-Stand übereinstimmend,
kein offener software-seitiger Pflichtblocker. Hardwaretests bleiben HARDWARE_PENDING.
