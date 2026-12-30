# Blockers

Keine externen Blocker dokumentiert.

- Kein `gh`-CLI, kein lokaler ARM-Cross-Compiler / QEMU in WSL; Python3 ist in WSL vorhanden. Umgehung: GitHub-API über Invoke-RestMethod, Host-Tests in WSL, ARM/QEMU über GitHub Actions.
- Historische CI-Artefakte (12.12.2026) ggf. abgelaufen → Baseline neu bauen, keine geratenen URLs.
