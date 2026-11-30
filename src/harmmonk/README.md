# HarmMonk

Harmonic & Amplitude Tremolo for the Zoom MS-70CDR (and G1on / MS-50G / MS-60B), modeled after the Jam Pedals Harmonious Monk with Tempo Sync.

- **Category / ID**: `MOD` (`gid = 6`), `fxid = 524` (`0x020C`), `dsp_cost = 25`, `v1.05`
- **Output**: `dist/HarmMonk.ZDL` (8787 B) & `dist/HarmMonk.png` (489 B)

## Controls (8 Knobs across 3 Pages)

| Page | Knob 1 | Knob 2 | Knob 3 |
|------|--------|--------|--------|
| **1 (Core Monk)** | **Speed** (`0` = Pedal BPM, `1..100` = `0.20–14.00 Hz`, def `45`) | **Depth** (`0..100%`, def `65`) | **Mix** (`0..100%`, def `100`) |
| **2 (Mode & Sync)** | **Mode** (`Harm` / `Amp`, def `Harm`) | **Wave** (`Sine` / `Tri` / `Sq`, def `Sine`) | **Sync** (`Off`, `1/1`..`1/16`, def `Off`) |
| **3 (Output & Tone)** | **Level** (`0..150`, def `100` = unity, `150` = +6 dB) | **Tone** (`0..100`, def `50`) | — |

## Dokumentation

- Ausführliche Dokumentation / Technical Documentation: [Deutsch (HARMMONK-DOKUMENTATION.md)](../../docs/HARMMONK-DOKUMENTATION.md) | [English (HARMMONK-DOCUMENTATION.md)](../../docs/HARMMONK-DOCUMENTATION.md)

## Build

Requires Python 3 (with Pillow for `screen.png`) and the TI C6000 CGT (`cl6x`, set `TI_CGT_ROOT` or install under `C:/ti/`):

```bash
python -B src/harmmonk/build.py            # build -> dist/HarmMonk.ZDL
python -B src/harmmonk/build.py --headers  # regenerate harmmonk_params.h only
python -B src/harmmonk/screen.py           # check screen.png & RLE size
```
