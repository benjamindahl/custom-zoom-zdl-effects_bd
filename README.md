# Custom Zoom ZDL Effects

Benutzerdefinierte `.ZDL`-Effekte für Zoom-MultiStomp-Pedale (MS-70CDR, MS-50G, MS-60B, G1on/G1Xon).

## Effekte

- **[Billow](src/billow/README.md)** (`gid = 6` / `MOD`, `fxid = 524`, `v1.09`, 8 Parameter auf 3 Seiten) — Harmonic & Amplitude Tremolo mit Phaser-/Uni-Vibe-Sweep, EA/Diamond-Opto-Amp-Modus und Pedal-Tempo-Sync (`dist/Billow.ZDL` & `dist/Billow.png`).
  - Ausführliche Dokumentation (Herangehensweise & Umsetzung): [Deutsch (BILLOW-DOKUMENTATION.md)](docs/BILLOW-DOKUMENTATION.md) | [English (BILLOW-DOCUMENTATION.md)](docs/BILLOW-DOCUMENTATION.md)

## Roadmap (`Billow` v2.0)

Inspiriert vom **Walrus Audio Monumental Harmonic Stereo Tremolo** sind für Version 2.0 folgende Erweiterungen geplant:
- **Weitere Wellenformen (`Wave = 0..4`)**: `Ramp` (steigende Rampe mit Anti-Click-Slew) und `Bump` (weiche, druckvolle Kuppel) zusätzlich zu `Sine`, `Tri` und `Sq`.
- **Stereo Panning (`Pan`, Seite 3 / Knob 3, `0..100`, Default `0`)**: Stufenloser L/R-LFO-Phasenversatz bis 180° — von Dual-Mono (`0`, kein Panning) bis zu breitem Stereo-Auto-Panning (`Amp`) bzw. 3D-Stereo-Harmonic-Swirl (`Harm`).


