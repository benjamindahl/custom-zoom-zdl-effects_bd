# Billow — Technical Documentation (Approach & Implementation)

**Billow** is a custom stereo **Harmonic & Amplitude Tremolo** effect in Zoom `.ZDL` format for the **Zoom MS-70CDR** (as well as compatible pedals such as the MS-50G, MS-60B, and G1on/G1Xon/B1on/B1Xon). It is modeled after the **Jam Pedals Harmonious Monk**, extended with a **Tempo Sync** system featuring 9 musical note divisions and automatic detection of the pedal's internal tempo.

---

## 1. Goal & Sonic Reference

The *Harmonious Monk* combines two classic tremolo topologies:

1. **Harmonic Tremolo (`Mode = Harm`, `0`, Default)**:
   The input signal is split by a complementary 2nd-order Linkwitz-Riley crossover (`LR2`, 12 dB/oct, `200..900 Hz`) into low and high bands modulated by two **180° phase-opposed LFOs**. At higher `Depth` (scaled by `depth^2`), the LFO also sweeps the crossover frequency (`gMod`) and feeds a 2-stage unity-gain all-pass Vibe network (`~250..1600 Hz`) for rich Phaser/Uni-Vibe movement at the extremes.
2. **Amplitude Tremolo (`Mode = Amp`, `1`)**:
   Classic full-band amplitude tremolo inspired by EA/Diamond optical circuits (asymmetric Sine curve with subtle `+20% * depth` loudness compensation) and a full-range `Tone` control (LPF below 50, transparent at 50, presence shelf above 50).
3. **Tempo Sync**:
   With `Speed = 0` (`Sync = Off`), the LFO follows the pedal's global BPM (`1/4` note); `Speed = 1..100` provides a cubic free rate from `0.20 Hz` to `14.00 Hz`. `Sync` locks the LFO to 9 musical note divisions (`1/1` down to `1/16`, including dotted and eighth-note triplet values; `120 BPM` fallback).

---

## 2. Approach & Hardware / ZDL Constraints

Zoom `.ZDL` files are dynamically linked ELF shared libraries targeting the **Texas Instruments TMS320C674x (C6740)** DSP inside MultiStomp and G1on pedals. Development followed strict hardware and firmware rules:

### 2.1 DSP Architecture & Audio Callback
- **Sample rate & block size**: `44100 Hz`, processed in blocks of `HM_BLOCK = 8` samples per channel.
- **Buffer layout**: `ctx[5]` points to `float *fxBuf` containing 16 floats: `fxBuf[0..7]` = Left channel (L), `fxBuf[8..15]` = Right channel (R).
- **Magic Shuttle**: On *every* call to `Fx_MOD_Billow(unsigned int *ctx)`, the Zoom firmware requires copying the magic value:
  ```c
  unsigned int *magicSrc = (unsigned int *)(uintptr_t)ctx[12];
  unsigned int *magicDst = (unsigned int *)(uintptr_t)(*(unsigned int *)(uintptr_t)ctx[11]);
  *magicDst = *magicSrc;
  ```

### 2.2 Memory Management (`ctx[3]` Arena Instead of `.bss` / `.fardata`)
- **No mutable global/static variables**: The firmware loads `.ZDL` modules without guaranteed `.bss` zero-initialization and with tight static RAM limits. All persistent state (LFO phase, filter delays, smoothed parameters) therefore resides in the host-provided DSP arena `ctx[3]`.
- **Arena layout & safety checks**:
  `volatile unsigned int *desc = (volatile unsigned int *)(uintptr_t)ctx[3];` provides `base = desc[0]` and `end = desc[1]`.
  `HmState` is placed at the end of the arena (`(HmState *)(end - sizeof(HmState))`), after validating active bypass (`params[0] >= 0.5f`), non-null pointers, 4-byte alignment (`& 3u == 0`), and sufficient arena size (`end > base + sizeof(HmState)`).
- **Magic & version initialization**: On the first call (or after an effect swap), `st->magic != HM_MAGIC` (`0x484D4F4B` = `'BLOW'`) or `st->version != HM_VERSION` (`3u`) triggers `hm_init_state(st)` to initialize all fields cleanly.

### 2.3 Forbidden Operations & Real-Time Rules (`SPLOOP`)
- **No `libm`, no `double`**: All math uses `float` (`32-bit`) or `int32_t`/`uint32_t` exclusively, because `libm` functions (`sinf`, `expf`, `tanf`) are not available in the ZDL runtime linker and `double` precision wastes cycles on the C674x.
- **No integer or float division in audio/UI code**: Divisions are replaced by precomputed reciprocals (multiplication) or compare-and-subtract, since the C674x lacks a hardware divide instruction and compiler runtime helpers (`__c6xabi_divf`, etc.) can disable interrupts or be absent in firmware.
- **Interruptible pipeline (`SPLOOP`)**:
  Using `#pragma FUNC_INTERRUPT_THRESHOLD(Fx_MOD_Billow, 1)` (under `__TI_COMPILER_VERSION__`) and a completely **branch-free 8-sample inner loop**, `cl6x --opt_level=2 --opt_for_space=3` generates an interruptible software-pipelined loop (`SPLOOP`) with no `DINT`/`RINT`.
- **`GetString_*` callbacks in `.text`**: UI string callbacks live explicitly in `.text` (`CODE_SECTION(..., ".text")`) and contain no function calls, no loops, and no divisions.

### 2.4 Size & Initialization Constraints
- **Flash limit**: `.text + .const + .fardata <= 30,104` bytes (Billow stays well under this limit; `dsp_cost = 25.0`).
- **Parameter materialization on load (`materialize_init` & `init_param_setup`)**:
  `src/billow/build.py` enables `link_common()` (`materialize_init=True, init_param_setup=True`) along with `init_call_loop=True`, `drop_ti_abs_symbols=True`, `dynamic_entries=17`, and `anon_edit_syms=True`. This ensures the generated `_init` routine calls `ctx[34](params, zeros, 52)` and all 8 knob edit handlers on patch load, so saved patch values reach `params[]` immediately.

---

## 3. Implementation Details

### 3.1 Project Structure & Build Pipeline

```text
├── build/                          # Shared ZDL build & linker toolchain
│   ├── zdl_build.py                # TI cl6x wrapper, RLE encoder, link_common()
│   ├── linker.py                   # ELF/ZDL linker (LinkerConfig, params_from_manifest)
│   ├── manifest_params.py          # Generates *_params.h from manifest.json
│   ├── screen_image.py             # 128x64 Canvas & Zoom RLE encoding
│   ├── init_param_setup.asm        # _init setup for ctx[34]
│   ├── init_call_loop.asm          # Compact loop for knob handlers in _init
│   └── own_handlers.asm            # Shared edit-handler body for knobs
├── dist/
│   ├── Billow.ZDL                # Linked effect binary (8723 B, v1.09)
│   └── Billow.png                # Copied 128x64 cover bitmap
├── docs/
│   ├── BILLOW-DOCUMENTATION.md   # English technical documentation (this file)
│   └── BILLOW-DOKUMENTATION.md   # German technical documentation
└── src/billow/
    ├── manifest.json               # Effect metadata, IDs & 8 parameter definitions
    ├── billow_params.h           # Auto-generated C defines (slots 5..12)
    ├── billow.c                  # C99 DSP implementation & GetString_* callbacks
    ├── screen.py                   # Generator & checker for the 128x64 effect icon
    ├── screen.png                  # Rendered 1-bpp bitmap (RLE: 524 B)
    ├── build.py                    # Build script for headers, compile, ZDL link & PNG
    └── README.md                   # Quick overview & controls reference
```

**Build pipeline data flow**:
1. `src/billow/manifest.json` defines `effect_name: "Billow"`, `gid: 6` (`0x06` = `MOD`, `audio_func_name: "Fx_MOD_Billow"`), `fxid: 524` (`0x020C`, unused under `1023`), `dsp_cost: 25`, and all 8 parameters.
2. `build/manifest_params.py` (`write_param_header`) generates `src/billow/billow_params.h` with `BILLOW_<NAME>_SLOT` (`5..12`), UI bounds, and `DEFAULT_NORM` values.
3. `src/billow/screen.py` loads `screen.png`, validates the clear knob slots (`KNOB_SLOTS`), and produces the RLE-compressed 128×64 image via `encode_rle(draw())`.
4. `build/zdl_build.py` (`compile_c(..., space=3)`) compiles `billow.c` with `cl6x` (`--c99 --opt_level=2 --opt_for_space=3 --disable_push_pop -mv6740 --abi=eabi --mem_model:data=far`).
5. `build/linker.py` (`link(cfg)`) links the object file, screen RLE, parameter descriptors, and `.init` stubs into `dist/Billow.ZDL`; `build.py` then copies `src/billow/screen.png` to `dist/Billow.png`.

---

### 3.2 Parameter Design (8 Knobs across 3 Pages)

Zoom firmware stores raw knob values in `params[5 + idx]` as `raw = knob_int / 100.0f` (even for enum knobs; enums are therefore decoded in DSP via `(int)(params[slot] * 100.0f + 0.5f)`).

| Page | Knob | Name | UI Range | Default | Scaling / `getstr` | Function |
|---|---|---|---|---|---|---|
| **1** | 1 | `Speed` | `0..100` | `45` | `0` = Pedal BPM; `1..100` cubic (`0.20..14.00 Hz`) | Pedal BPM (`1/4`) or free LFO rate (when `Sync = Off`) |
| **1** | 2 | `Depth` | `0..100` | `65` | linear (`0.00..1.00`) | Modulation depth (`0..100%`) |
| **1** | 3 | `Mix` | `0..100` | `100` | linear (`0.0..1.0`) | Dry/wet blend |
| **2** | 4 | `Mode` | `0..1` | `0` | enum / `GetString_HmMode` | `0 = Harm` (default), `1 = Amp` |
| **2** | 5 | `Wave` | `0..2` | `0` | enum / `GetString_HmWave` | `0 = Sine`, `1 = Tri`, `2 = Sq` |
| **2** | 6 | `Sync` | `0..9` | `0` | enum / `GetString_HmSync` | `Off`, `1/1`, `1/2.`, `1/2`, `1/4.`, `1/4`, `1/8.`, `1/8`, `1/8T`, `1/16` |
| **3** | 7 | `Level` | `0..150` | `100` | piecewise linear (`0.0..2.0`) | Output level (`100` = unity, `150` = +6 dB) |
| **3** | 8 | `Tone` | `0..100` | `50` | quadratic / dual | LR2 crossover (`200..900 Hz`) in `Harm`; LPF / shelf in `Amp` |

**`GetString_*` & Combined Speed/Sync details**:
- **`GetString_HmMode`, `GetString_HmWave`, `GetString_HmSync`**: Share the inline helper `hm_name()` over 5-byte NUL-padded lookup tables (`hm_mode_names`, `hm_wave_names`, `hm_sync_names`) — zero loops and zero division.
- **Combined Speed/Sync**: The separate `Tempo` knob was removed. When `Sync = Off` and `Speed = 1..100`, `Speed` controls the free rate without reading firmware memory; when `Speed = 0` (`Sync = Off`) or `Sync != Off`, the DSP automatically reads the pedal's global BPM.

---

### 3.3 DSP Architecture in `billow.c`

#### State Structure `HmState`
All persistent state lives in `HmState` (96 bytes, 4-byte aligned):
- `magic`, `version`: Integrity check (`0x424C4F57u`, `3u`).
- `phase`: 32-bit unsigned phase accumulator (`0 .. 2^32 - 1` = one cycle).
- `lp1L`, `lp2L`, `hp1L`, `hp2L`, `lp1R`, `lp2R`, `hp1R`, `hp2R`: Cascaded 1-pole states for the 2nd-order Linkwitz-Riley (`LR2`) crossover in `Harm` mode.
- `ap1L`, `ap2L`, `ap1R`, `ap2R`: States for the 2-stage 1st-order all-pass Vibe network in `Harm` mode.
- `ampToneL`, `ampToneR`: Low-pass filter states for the full-range Tone filter in `Amp` mode.
- `sqSlew`: State of the ~3 ms slew limiter (`0.045f`) for the Square waveform.
- `depth`, `mix`, `level`, `gXover`, `gAmpTone`, `ampBright`: Smoothed parameter and filter coefficients.

#### Tempo Sync & 4-OS Fingerprint Table (`hm_f_fw`)
When `syncIdx == 0` (`Off`):
- At `Speed = 0` (`speedKnob < 0.005f`), the LFO follows the quarter note of the pedal's BPM (`bpm * hm_sync_hz_per_bpm[5]`).
- At `Speed = 1..100`, with $s = \max(0, (\text{speedKnob} - 0.01) \cdot 1.0101010)$, the free-running rate follows a cubic curve (`0.20..14.00 Hz`, default `Speed = 45` ≈ `1.98 Hz`):
$$\text{freqHz} = 0.20 + 1.60 \cdot s + 12.20 \cdot s^3$$
In this case, `hm_fw()` is **not** called (no firmware memory reads).
When `syncIdx` is in `1..9` (or `Speed = 0`), `bpm = hm_pedal_bpm(hm_fw())`:
- `hm_fw()` scans the 4-OS fingerprint table `hm_f_fw` (3 address/value pairs each for **G1on/G1Xon 1.21 / B1on/B1Xon 1.30**, **MS-70CDR 2.10**, **MS-50G 3.10**, **MS-60B 2.10**). On match, `hm_pedal_bpm()` reads the OS tempo word (`0x1181BB2C`, `0xC009C06C`, `0xC009C06C`, `0xC008C75C`) if within `40..250`; otherwise (or on unknown firmware / host simulation) it safely falls back to `120.0f` BPM.

LFO frequency is computed without division using the precomputed table `hm_sync_hz_per_bpm[10]` ($\text{mult} / 60$):
$$\text{freqHz} = \text{bpm} \cdot \text{hm\_sync\_hz\_per\_bpm}[\text{syncIdx}]$$
and the phase increment is computed via hardware `SPTRUNC` (`(uint32_t)(int32_t)`, avoiding `__c6xabi_fixfu`):
$$\text{phaseInc} = \lfloor \text{freqHz} \cdot 97391.5483 \rfloor \quad \text{where } \frac{2^{32}}{44100} \approx 97391.5483$$

#### LFO & Waveforms (No `libm`)
Per sample, `phase` is cast to signed `int32_t` and scaled to $t \in [-1, 1)$ via `(float)(int32_t)phase * (1.0f / 2147483648.0f)`:
- **Sine (`Wave = 0`)**: Parabolic sine approximation with refinement (max error ~0.001):
  $$y = 4 t (1 - |t|), \qquad \text{lfoSine} = 0.225 \cdot (y |y| - y) + y$$
- **Triangle (`Wave = 1`)**:
  $$\text{lfoTri} = 1 - 2 |t|$$
- **Soft-Slewed Square (`Wave = 2`)**:
  The raw square `sqTarget = (t >= 0.0f) ? 1.0f : -1.0f` is continuously smoothed by a 1-pole LPF (~3 ms edge slew at 44.1 kHz, coefficient `0.045f`) via `sqSlew += 0.045f * (sqTarget - sqSlew)` to eliminate switching clicks.

All three waveforms are blended branch-free inside the inner loop using the precomputed weights `wSine`, `wTri`, and `wSq`.

#### Crossover, 180° Modulation, Phaser/Vibe & Output
- **Crossover & LFO Sweep (`Harm` mode)**:
  The crossover frequency $f_c = 200 + 700 \cdot \text{toneKnob}^2$ (`200..900 Hz`, default `375 Hz` at `Tone = 50`) is converted via $w = f_c \cdot \frac{2\pi}{44100}$ and $g_{\text{xover}} = w - 0.5 w^2$, and modulated per sample proportional to `vibeAmt = depth * depth`:
  ```c
  float vibeAmt = depth * depth;
  float gMod = gXover * (1.0f + 0.55f * vibeAmt * lfo);
  ```
  Each channel uses a **complementary 2nd-order Linkwitz-Riley (`LR2`, 12 dB/oct) crossover** built from two cascaded 1-pole stages (`lp1/lp2` and `hp1/hp2`; inverted `h2` sums flat).
- **180° phase-opposed modulation & All-Pass Vibe network (`Harm` mode)**:
  ```c
  float uBase  = 0.5f + 0.5f * lfo;
  float gLowH  = (1.0f - depth) + depth * uBase;
  float gHighH = (1.0f - depth) + depth * (1.0f - uBase);
  float harmL  = lp2L * gLowH - h2L * gHighH;
  ```
  `harmL`/`harmR` then pass through a **2-stage unity-gain 1st-order all-pass Vibe network** ($H(z) = (-a + z^{-1})/(1 - a z^{-1})$ with $a = 1 - (0.035 + 0.170 \cdot \text{uBase})$, sweeping `~250..1600 Hz`), blended via `vibeMix = 0.45f * vibeAmt` (`harm += vibeMix * (y2 - harm)`). Moderate `Depth` stays warm and classic, while high `Depth` delivers a pronounced Phaser/Uni-Vibe sweep without clipping.
- **`Amp` mode (EA / Diamond Optical)**:
  On `Sine`, `uSine = uBase * (0.55f + 0.45f * uBase)` shapes an asymmetric optical curve with subtle loudness compensation (`gAmp = ((1.0f - depth) + depth * uAmp) * (1.0f + 0.20f * depth)`). `Tone` acts as a warm LPF below 50 (`0.30 + 1.40 * toneKnob`), transparent at 50, and a gentle presence shelf above 50 (`0.70 * (toneKnob - 0.5)`).
- **Dry/Wet & Output Level**:
  `Harm` and `Amp` are selected branch-free via `isHarm` / `isAmp` and mixed as `(in + mix * (wet - in)) * level`.
- **Anti-zipper smoothing**:
  `depth`, `mix`, and `level` are smoothed per sample with `0.005f` (~4.5 ms time constant), while `gXover`, `gAmpTone`, and `ampBright` are smoothed per 8-sample block with `0.05f`.

---

### 3.4 UI Bitmap (`screen.py` & `screen.png`)

`src/billow/screen.py` generates a 128×64 monochrome bitmap (`screen.png`, Zoom RLE size: **568 bytes**) in a boutique stompbox layout:
- **Header artwork**: Two 8-bit ocean wave crests dissolving upward into sea foam and spray, merged with the `B I L L O W` lettering riding inside the wave swell.
- **3 live rotary knob placeholders**: `SPD` (`parameterId: 2` = `Speed` at `(18, 41)`), `DPT` (`parameterId: 3` = `Depth` at `(54, 41)`), and `WAV` (`parameterId: 6` = `Wave` at `(90, 41)`), drawn as circles with indicator lines and labeled above each knob.
- **Live value rendering**: `build.py` sets `knob_bitmap=None`, so the Zoom firmware draws its built-in `20×15×11` rotary knob widget (`[20, 15, 11, 0, 2, 0]`) directly at these coordinates, reflecting the live parameter settings.

---

## 4. Verification & Build Instructions

### 4.1 Local Checks (Without TI C6000 CGT)
From the repository root, header generation, screen bitmap checks, and host C99 compilation can be run directly:

```bash
# 1. Regenerate C parameter header from manifest.json
python3 -B src/billow/build.py --headers

# 2. Check screen bitmap and knob slots (prints RLE size)
python3 -B src/billow/screen.py

# 3. Host C99 syntax & warning check
clang -std=c99 -O2 -Wall -Wextra -Werror -c src/billow/billow.c -o /tmp/billow_host.o
```

Host DSP simulation (`clang -std=c99 -O2 -Wall -Wextra -Werror`) verified:
- **`Harm` mode**: 100 Hz vs. 4000 Hz envelope correlation **-0.9848** (180° out of phase), 0 NaNs.
- **`Amp` mode**: 100 Hz vs. 4000 Hz envelope correlation **+0.9975** (in-phase full-band), 0 NaNs.
- **Tempo Sync & waveforms**: Exact rates at 120 BPM (`1/4` = 2.00 Hz, `1/8` = 4.00 Hz, `1/8T` = 6.00 Hz), 60 BPM (`1/4` = 1.00 Hz), 240 BPM (`1/16` = 16.00 Hz), and smooth soft-slewed Square edges (`< 0.05` per sample).
- **`GetString_*` callbacks**: All strings for `Mode`, `Wave`, and `Sync` verified.
- **Ziddle emulation**: `ziddle effect check` PASS; `ziddle effect render` runs cleanly at `Sync = 0` without `--allow-substituted-memory`.

### 4.2 Final `.ZDL` Build With TI C6000 CGT (`cl6x`)
Building `dist/Billow.ZDL` and `dist/Billow.png` requires the **TI C6000 Code Generation Tools** compiler (`cl6x`, `8.5.0.LTS`):

```bash
# Set TI_CGT_ROOT (e.g. macOS /Applications/ti/... or Windows C:/ti/...)
export TI_CGT_ROOT=/Applications/ti/ti-cgt-c6000_8.5.0.LTS

# Full build -> dist/Billow.ZDL (8723 B, v1.09) + dist/Billow.png
python3 -B src/billow/build.py
```

Current build output (`v1.09`):
- `.text`: `4480 B` (`0x1180`), `.const`: `1600 B` (`0x640`), `.fardata`: `0 B` (`6080 B` total alloc, well under the 30,104 B limit).
- `dist/Billow.ZDL`: `8723 B` (ELF `8647 B`).
- `ziddle effect check dist/Billow.ZDL`: `validation: PASS`.

Optional flags in `src/billow/build.py`:
- `--nop`: UI smoke build with DSP replaced by NOP (`audio_nop=True`).
- `--out <path>`: Write the `.ZDL` to a custom output path.
- `--gid <num>`: Override the effect category ID for testing (e.g., `7` for `SFX`).

---

## 5. Planned Version 2 (Roadmap)

Inspired by the **Walrus Audio Monumental Harmonic Stereo Tremolo**, the following V2 additions are planned:
- **Additional waveforms (`Wave = 0..4`)**: `Ramp` (rising saw with anti-click slew) and `Bump` (smooth, punchy dome).
- **Stereo Panning (`Pan`, Page 3 / Knob 3, `0..100`, default `0`)**: Continuous L/R LFO phase offset up to 180° — from dual-mono (`0`) to wide stereo auto-panning (`Amp`) or 3D stereo harmonic swirl (`Harm`).
