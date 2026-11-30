# Billow

Harmonic & Amplitude Tremolo for the Zoom MS-70CDR (and G1on / MS-50G / MS-60B) with Tempo Sync, Phaser/Uni-Vibe harmonic sweep, and EA/Diamond optical amplitude mode.

- **Category / ID**: `MOD` (`gid = 6`), `fxid = 524` (`0x020C`), `dsp_cost = 25`, `v1.09`
- **Output**: `dist/Billow.ZDL` (8723 B) & `dist/Billow.png` (128×64 monochrome cover with live `SPD` / `DPT` / `WAV` rotary knobs)

## Controls (8 Knobs across 3 Pages)

| Page | Knob 1 | Knob 2 | Knob 3 |
|------|--------|--------|--------|
| **1 (Core)** | **Speed** (`0` = Pedal BPM, `1..100` = `0.20–14.00 Hz`, def `45`) | **Depth** (`0..100%`, def `65`) | **Mix** (`0..100%`, def `100`) |
| **2 (Mode & Sync)** | **Mode** (`Harm` / `Amp`, def `Harm`) | **Wave** (`Sine` / `Tri` / `Sq`, def `Sine`) | **Sync** (`Off`, `1/1`..`1/16`, def `Off`) |
| **3 (Output & Tone)** | **Level** (`0..150`, def `100` = unity, `150` = +6 dB) | **Tone** (`0..100`, def `50`) | — |

## Dokumentation

- Ausführliche Dokumentation / Technical Documentation: [Deutsch (BILLOW-DOKUMENTATION.md)](../../docs/BILLOW-DOKUMENTATION.md) | [English (BILLOW-DOCUMENTATION.md)](../../docs/BILLOW-DOCUMENTATION.md)

## Build

Requires Python 3 (with Pillow for `screen.png`) and the TI C6000 CGT (`cl6x`, set `TI_CGT_ROOT` or install under `C:/ti/`):

```bash
python -B src/billow/build.py            # build -> dist/Billow.ZDL
python -B src/billow/build.py --headers  # regenerate billow_params.h only
python -B src/billow/screen.py           # check screen.png & RLE size
```

## Roadmap (v2.0)

Inspired by the **Walrus Audio Monumental Harmonic Stereo Tremolo**:
- **Additional waveforms (`Wave = 0..4`)**: `Ramp` (rising saw with anti-click slew) and `Bump` (smooth, punchy dome) alongside `Sine`, `Tri`, and `Sq`.
- **Stereo Panning (`Pan`, Page 3 / Knob 3, `0..100`, default `0`)**: Continuous L/R LFO phase offset up to 180° — from dual-mono (`0`) to wide stereo auto-panning (`Amp`) or 3D stereo harmonic swirl (`Harm`).
