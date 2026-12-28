# Blockers

Keine externen Blocker dokumentiert.

- Kein `gh` / Python auf Windows; kein ARM-Linux-Cross-Compiler / QEMU in WSL. Umgehung: GitHub Actions (Linux) + WSL für Host-Tests, falls Cross-Toolchain dort nachweislich verfügbar wird.
- Historische CI-Artefakte (12.12.2026) ggf. abgelaufen → Baseline neu bauen, keine geratenen URLs.
