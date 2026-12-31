# Übergabe: GammaOS Pico Extended KPA — P2.16 Diagnose (Zwischenstand)

## Status
- Branch: `work/glimmer-completion-clean` (Tracking `origin/work/glimmer-completion`), HEAD `1ff4007`.
- Aktiver Baustein: **P2.16** (`vdp_mode_switch()` in `cores/yabause-pico/replay_test.c`) — NICHT abgeschlossen.
  Temporäre Pixel-Diagnose im Test uncommitted (wird mit diesem Zwischenstand gesichert, vor Abschluss zu entfernen).
- Fremde Änderung an `dev/lcm/H070D_18DM/h070d_18dm.c` unangetastet. CRLF-Rauschen in vielen `.sh` ist harmlos.
- Speicherformat: SATCAP04 Build 7, OSYS v2, OVID v2.

## Reproduzierter Fehler (lokal, WSL, `~/saturn-native/saturn-replay-test`)
```
mode-switch mismatch reopen=0 frame=0 hash d4e27401/c454de01 lit 64/64
  diff 48,36 want=f800 got=7a08   (alle 8x8 Pixel uniform)
```
Positionen identisch (x=48..55, y=36..43), lit count 64/64. Nur die Farbe weicht ab.
Build: `bash cores/yabause-pico/build_native.sh ~/prep4/yabause ~/saturn-native host` (~35 s).

## Diese Sitzung geklärt (Upstream Pin 8926b0c6, `~/prep4/yabause`)
- `vidsoft.c` Z. 3556: `colormode = vdp2_regs->SPCTL & 0x20`; Z. 3602: `vdp1spritetype = SPCTL & 0xF`.
  Test schreibt `0x05f800e0 = 0x0020` → **SPCTL=0x20** (Offset 0xe0 bestätigt in `vdp2.h`: SPCTL 0x25F800E0, CRAOFB 0x25F800E6).
  Also colormode=1, spritetype=0.
- ps==2-Zweig (`vidsoft.c` ab Z. 3694): Pixel `0x801f` → Colorbank-Pfad: `Vdp1GetSpritePixelInfo(type 0)`: priority=2,
  colorcalc=4, Index `*pixel & 0x7FF = 0x1f`. Dann `dot = Vdp2ColorRamGetColor(vdp1coloroffset + 0x1f, ...)`,
  `vdp1coloroffset` (Z. 3601) aus CRAOFB: `(CRAOFB & 0x70) << 4`.
- Restore-Dispatch (`engine.c` `apply_core`, Z. ~540): Case 8 ruft korrekt `Vdp2LoadState`; OVID danach
  (SaturnVdp1RestoreMode, Front/Back-Buffer memcpy). VDP2-Register inkl. SPCTL/CRAOFB und CRAM werden also
  grundsätzlich wiederhergestellt — Ursache noch offen (vermutlich Eingabe-Differenz: CRAOFB-Wert,
  Front-Buffer-Bytewerte oder colorcalc/PostPixelFetchCalc).
- `Vdp2SaveState`/`Vdp2LoadState` (`vdp2.c` Z. 1108/1131) speichern/laden Vdp2Regs, Vdp2Ram und CRAM (0x1000 B).

## Nächster Schritt (exakt)
In `vdp_mode_switch()` unmittelbar vor `want[0]`- und `got[0]`-Frame über den Gastbus drucken:
Front-Buffer-Wörter bei y=36, x=48 (Offset 36*1024+96), CRAM-Wörter für Indizes
0x1f / 0x80 / 0x21f / 0x280 (Adresse 0x05f00000 + 2*i), VDP2-Register 0x05f800e0 (SPCTL) und 0x05f800e6 (CRAOFB).
Vergleichen → Ursache finden, Fix umsetzen (Test- oder Emulatorseite), Diagnose entfernen, lokal grün,
nur explizite Pfade committen/pushen, CI prüfen, Doku aktualisieren. Danach restliche P2-Punkte
(CS2-Längengrenzen, GET+DELETE/PUT, weitere DMA-Zustände, weitere SCSP-Stimmen/Kombinationen,
Feldgrenzen/Konsistenz, beschädigte Stände, Laufzeitbindungen, früher Ablehnung, spätes Parken),
dann P3–P8 ohne Rückfrage.

## Arbeitsumgebung
- Aktiver Worktree: `C:\GB\GammaOS-CleanWork` (alter Checkout `C:\GB\GammaOSPicoWork` veraltet).
- Gepinnter Upstream: `~/prep4/yabause` auf Pin `8926b0c6c347f8c5c755911ddb0ac695420ffbf8`.
