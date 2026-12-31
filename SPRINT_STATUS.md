# Sprint-Status

- HEAD: `1ff4007` (P2.13–P2.15 dokumentiert, CI grün).
- P2.16 (`vdp_mode_switch`, Mode-Switch-Restore): **in Arbeit** — Frame-0-Mismatch want=f800 vs got=7a08,
  Positionen/lit identisch. Diagnose eingegrenzt (SPCTL=0x20 → colormode an, spritetype 0, CRAM-Index 0x1f+coloroffset).
  Nächster Schritt: Roh-Eingaben (Front-Buffer, CRAM, SPCTL/CRAOFB) vor want[0]/got[0] drucken.
- P2.17+: offene Punkte aus STATE_COVERAGE.md (CS2-Grenzen, GET+DELETE/PUT, DMA, SCSP, Feldgrenzen,
  beschädigte Stände, Bindungen, frühe Ablehnung, spätes Parken).
- P3–P8: offen, autonom fortsetzen nach P2.
