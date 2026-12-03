# Billow

Harmonic & Amplitude Stereo Tremolo for the Zoom MS-70CDR (and G1on / MS-50G / MS-60B) with Tempo Sync, Phaser/Uni-Vibe harmonic sweep, EA/Diamond optical amplitude mode, 5 waveforms (`Sine`, `Tri`, `Sq`, `Ramp`, `Bump`), and stereo `Pan` spread.

- **Category / ID**: `MOD` (`gid = 6`), `fxid = 524` (`0x020C`), `dsp_cost = 25`, `v2.05`
- **Output**: `dist/Billow.ZDL` (9867 B) & `dist/Billow.png` (128×96 RGBA cover mask with `SPEED` / `DEPTH` / `WAVE` knobs for Zoom Effect Manager)

## Controls (9 Knobs across 3 Pages)

| Page | Knob 1 | Knob 2 | Knob 3 |
|------|--------|--------|--------|
| **1 (Core)** | **Speed** (`0` = `"Pedal"` `1/4` BPM + Tap Tempo, `1..100` = `0.20–14.00 Hz`, only active when `Sync = Off`, def `45`) | **Depth** (`0..100%`, def `65`) | **Mix** (`0..100%`, def `100`) |
| **2 (Mode & Sync)** | **Mode** (`Harm` / `Amp`, def `Harm`) | **Wave** (`Sine` / `Tri` / `Sq` / `Ramp` / `Bump`, def `Sine`) | **Sync** (`Off` = use `Speed`, or 9 note glyphs `1/1`..`1/16` overriding `Speed` with pedal BPM, def `Off`) |
| **3 (Output & Stereo)** | **Level** (`0..150`, def `100` = unity, `150` = +6 dB) | **Tone** (`0..100`, def `50`) | **Pan** (`0..100`, def `0` = dual-mono, `100` = 180° stereo) |

## Documentation

- Technical Documentation: [English (BILLOW-DOCUMENTATION.md)](../../docs/BILLOW-DOCUMENTATION.md) | [Deutsch (BILLOW-DOKUMENTATION.md)](../../docs/BILLOW-DOKUMENTATION.md)

## Build

Requires Python 3 (with Pillow for `screen.png` / `dist/Billow.png`) and the TI C6000 CGT (`cl6x`, set `TI_CGT_ROOT` or install under `C:/ti/`):

```bash
python -B src/billow/build.py            # build -> dist/Billow.ZDL (auto-bumps fxid_version)
python -B src/billow/build.py --no-bump  # build without bumping fxid_version
python -B src/billow/build.py --headers  # regenerate billow_params.h only
python -B src/billow/screen.py           # check screen.png & RLE size
```
