# Sprint Status — Glimmer Completion (P0–P8)

| Paket | Status | Nachweis / Bemerkung |
|---|---|---|
| P0 Vorprüfung/Checkout | PASS | Clone `C:\GB\GammaOSPicoWork`, Branch `work/glimmer-completion`; Workflow-Filter erweitert (Commit `36e2d36`); Baseline-CI grün: Runs 52314089786 + 52314089930. |
| P1 Saturn-Zustand auditieren | PASS (Audit) | `STATE_COVERAGE.md` aus echtem Code abgeleitet; offene Detail-Punkte für P2 dort festgehalten. Keine Implementierung in P1. |
| P2 Geprüftes Restore / Replay | IN ARBEIT | Bis `71a4377f` native Wiederholung in laufender und neuer Sitzung. P2.9 prüft CD und HBlank-DMA sowie Fehler nach Teilimport. P2.10 prüft SCU-DSP und zwei SCSP-Stimmen. P2.11 prüft Sprites, Halbbilder und CRC. P2.12 prüft die Geräteuhr und alle Quelldateien einer CD. **P2.13 (`bf9622a`)**: strikte CD-Transferinvariante + SCU-Interrupt-Preflight; Host-Build grün (435 passed); KPA 52821427622 + Geolith 52821427549 erfolgreich. **P2.14 (`c13b237`)**: PUT-Invarianten + Info-Grenzwert-Tests; Host-Build grün (435 passed); KPA 52839270876 + Geolith 52839270799 erfolgreich. **P2.15 (`54af493`)**: alle 32 SCSP-Stimmen mit eigener Tonhöhe/Hüllkurve/LFO, bytegenaues Replay in laufender und neuer Arena; Host-Build grün (436 passed); KPA 52844857950 + Geolith 52844857916 laufen. Nächste: P2.16 VDP-Moduswechsel, danach Konsistenzprüfungen für beschädigte Spielstände. Restliche Gerätephasen und der echte Workerpfad sind offen. |
| P3 Worker-/ABI-/Dateiintegration | OPEN | |
| P4 Manuelle Speicherplätze 0..9 | OPEN | |
| P5 Automatisches Suspend/Resume | OPEN | |
| P6 Regression + vollständige CI | OPEN | |
| P7 KPA-Testpaket | OPEN | |
| P8 Abschlussbelege A–H | OPEN | HARDWARE_PENDING bis dahin. |

Kriterien A–H: siehe docs/autonomous-completion/WORK_PACKAGE.md. Kein Paket als PASS markieren ohne Befehl/Workflow, SHA, Exitcode/Conclusion und Log-/Runbeleg.
