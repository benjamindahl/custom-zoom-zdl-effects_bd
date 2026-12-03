# Billow — Technische Dokumentation (Herangehensweise & Umsetzung)

**Billow** (`v2.05`) ist ein benutzerdefinierter Stereo-**Harmonic- & Amplitude-Tremolo**-Effekt im Zoom-`.ZDL`-Format für das **Zoom MS-70CDR** (sowie kompatible Pedale wie MS-50G, MS-60B und G1on/G1Xon/B1on/B1Xon). Klangliche Vorbilder sind das **Jam Pedals Harmonious Monk** und das **Walrus Audio Monumental Harmonic Stereo Tremolo**, erweitert um ein **Tempo-Sync-System** mit 9 Notensymbolen (`0x17..0x19`), Tap-Tempo-Unterstützung auf `Speed`, 5 Wellenformen (`Sine`, `Tri`, `Sq`, `Ramp`, `Bump`), stufenlosem Stereo-`Pan`-Phasenversatz bis 180° und Unity-Gain-Kalibrierung bei `Level = 100`.

---

## 1. Ziel & Klangliches Vorbild

Das Vorbild *Harmonious Monk* kombiniert zwei klassische Tremolo-Topologien:

1. **Harmonic Tremolo (`Mode = Harm`, `0`, Default)**:
   Das Eingangssignal wird durch ein komplementäres 2.-Ordnung-Linkwitz-Riley-Crossover (`LR2`, 12 dB/Oktave, `200..900 Hz`) in ein Tiefen- und ein Höhenband aufgeteilt. Beide Bänder werden über zwei **um 180° phasenverschobene (gegenphasige) LFOs** moduliert. Bei höherem `Depth` (`depth^2`-skaliert) moduliert der LFO zusätzlich die Crossover-Frequenz (`gMod`) und speist ein zweistufiges, LFO-gesweeptes Allpass-Vibe-Netzwerk (`~250..1600 Hz`) für einen ausgeprägten Phaser-/Uni-Vibe-Charakter in den Extremen.
2. **Amplitude Tremolo (`Mode = Amp`, `1`)**:
   Klassisches Vollband-Amplitudentremolo nach EA-/Diamond-Optical-Vorbild (asymmetrische Sinus-Kurve mit sanfter `+20 % * depth` Lautheitskompensation) und vollwertigem `Tone`-Regler (LPF unter 50, transparent bei 50, Presence-Shelf über 50).
3. **Tempo Sync**:
   Bei `Sync = Off` steuert `Speed` das Tempo: `Speed = 0` (`"Pedal"`) folgt dem globalen Pedal-Tempo als `1/4`-Note, `Speed = 1..100` liefert eine kubische freie Rate von `0,20 Hz` bis `14,00 Hz`. Sobald `Sync != Off` (`1/1` bis `1/16`) gewählt ist, übernimmt das globale Pedal-Tempo mit der jeweiligen Notenteilung – der `Speed`-Regler wird dann ignoriert (Fallback: `120 BPM`). Um den `Speed`-Regler zu nutzen, muss `Sync` auf `Off` stehen.

---

## 2. Herangehensweise & Hardware-/ZDL-Randbedingungen

Zoom-`.ZDL`-Dateien sind dynamisch gelinkte ELF-Shared-Libraries für den **Texas Instruments TMS320C674x (C6740)**-DSP im Inneren der MultiStomp-/G1on-Pedale. Bei der Entwicklung galten strikte Hardware- und Firmware-Regeln:

### 2.1 DSP-Architektur & Audio-Callback
- **Abtastrate & Blockgröße**: `44100 Hz`, Verarbeitung in Blöcken von `HM_BLOCK = 8` Samples pro Kanal.
- **Buffer-Layout**: `ctx[5]` zeigt auf `float *fxBuf` mit 16 Floats: `fxBuf[0..7]` = linker Kanal (L), `fxBuf[8..15]` = rechter Kanal (R).
- **Magic Shuttle**: Die Zoom-Firmware erwartet bei *jedem* Aufruf von `Fx_MOD_Billow(unsigned int *ctx)` das Kopieren des Magic-Werts:
  ```c
  unsigned int *magicSrc = (unsigned int *)(uintptr_t)ctx[12];
  unsigned int *magicDst = (unsigned int *)(uintptr_t)(*(unsigned int *)(uintptr_t)ctx[11]);
  *magicDst = *magicSrc;
  ```

### 2.2 Speicherverwaltung (`ctx[3]`-Arena statt `.bss` / `.fardata`)
- **Keine veränderlichen globalen/statischen Variablen**: Die Firmware lädt `.ZDL`-Module ohne garantierte `.bss`-Initialisierung und mit begrenztem statischem RAM. Sämtliche persistente Zustände (LFO-Phase, Filter-Delays, geglättete Parameter) liegen daher in der vom Host bereitgestellten DSP-Arena `ctx[3]`.
- **Arena-Layout & Sicherheitsprüfungen**:
  `volatile unsigned int *desc = (volatile unsigned int *)(uintptr_t)ctx[3];` liefert `base = desc[0]` und `end = desc[1]`.
  `HmState` wird am Ende der Arena platziert (`(HmState *)(end - sizeof(HmState))`), nach Prüfung auf Bypass (`params[0] < 0.5f`), Nullpointer, 4-Byte-Ausrichtung (`& 3u == 0`) und ausreichende Größe (`end > base + sizeof(HmState)`).
- **Initialisierung per Magic & Version**: Beim ersten Aufruf (oder nach einem Effektwechsel) stimmen `st->magic != HM_MAGIC` (`0x424C4F57u` = `'BLOW'`) oder `st->version != HM_VERSION` (`5u`) nicht überein, und `hm_init_state(st)` initialisiert alle Felder sauber.

### 2.3 Verbotene Operationen & Echtzeit-Regeln (`SPLOOP`)
- **Kein `libm`, kein `double`**: Alle Berechnungen erfolgen ausschließlich in `float` (`32-bit`) bzw. `int32_t`/`uint32_t`, da `libm`-Funktionen (`sinf`, `expf`, `tanf`) im ZDL-Runtime-Linker nicht zur Verfügung stehen und `double` auf dem C674x unnötig Zyklen kostet.
- **Keine Integer- oder Float-Division im Audio-/UI-Code**: Divisionen werden durch vorberechnete Kehrwerte (Multiplikation) oder Compare-and-Subtract ersetzt, da die C674x-Hardware keine direkte Divisions-Instruktion besitzt und Software-Divisionsroutinen (`__c6xabi_divf` etc.) Interrupts blockieren oder in der Firmware fehlen können.
- **Unterbrechungsfreie Pipeline (`SPLOOP`)**:
  Über `#pragma FUNC_INTERRUPT_THRESHOLD(Fx_MOD_Billow, 1)` (unter `__TI_COMPILER_VERSION__`) und eine vollständig **verzweigungslose (`branch-free`) 8-Sample-Innenschleife** erzeugt `cl6x --opt_level=2 --opt_for_space=0` eine unterbrechbare Software-Pipelined-Loop (`SPLOOP`) ohne `DINT`/`RINT`.
- **`GetString_*`-Callbacks in `.text`**: Die UI-Textfunktionen liegen explizit in `.text` (`CODE_SECTION(..., ".text")`), enthalten weder Funktionsaufrufe noch Schleifen oder Divisionen.

### 2.4 Größen- & Initialisierungs-Constraints
- **Flash-Limit**: `.text + .const + .fardata <= 30.104 Bytes` (Billow liegt mit `6840 B` deutlich darunter; `dsp_cost = 25.0`).
- **Parameter-Materialisierung beim Laden (`materialize_init` & `init_param_setup`)**:
  In `src/billow/build.py` werden `link_common()` (`materialize_init=True, init_param_setup=True`) sowie `init_call_loop=False`, `drop_ti_abs_symbols=False`, `dynamic_entries=21` und `anon_edit_syms=False` genutzt. Dadurch ruft die generierte `_init`-Routine beim Laden eines Patches automatisch `ctx[34](params, zeros, 56)` und alle 9 Knob-Edit-Handler auf, sodass gespeicherte Patch-Werte sofort in `params[]` ankommen.

---

## 3. Umsetzung im Detail

### 3.1 Projektstruktur & Build-Pipeline

```text
├── build/                          # Gemeinsame ZDL-Build- & Linker-Toolchain
│   ├── zdl_build.py                # TI cl6x-Aufruf, RLE-Encoder, link_common()
│   ├── linker.py                   # ELF/ZDL-Linker (LinkerConfig, params_from_manifest)
│   ├── manifest_params.py          # Generator für *_params.h aus manifest.json
│   ├── screen_image.py             # 128x64 Canvas & Zoom-RLE-Kodierung
│   ├── init_param_setup.asm        # _init-Setup für ctx[34]
│   ├── init_call_loop.asm          # Kompakte Schleife für Knob-Handler in _init
│   └── own_handlers.asm            # Gemeinsamer Edit-Handler-Body für Knobs
├── dist/
│   ├── Billow.ZDL                # Gelinktes Effekt-Binary (9867 B, v2.05)
│   └── Billow.png                # 128x96-RGBA-Vorschaumaske für Zoom Effect Manager
├── docs/
│   ├── BILLOW-DOKUMENTATION.md   # Diese Dokumentation
│   └── BILLOW-DOCUMENTATION.md   # Englische Dokumentation
└── src/billow/
    ├── manifest.json               # Effekt-Metadaten, IDs & 9 Parameter-Definitionen
    ├── billow_params.h           # Automatisch generierte C-Defines (Slots 5..13)
    ├── billow.c                  # C99-DSP-Implementierung & GetString_*-Callbacks
    ├── screen.py                   # Generator & Prüfer für das 128x64-Effekt-Icon
    ├── screen.png                  # Gerendertes 1-bpp-Bitmap (RLE: 460 B)
    ├── build.py                    # Build-Skript für Header, Compile, ZDL-Link & PNG
    └── README.md                   # Kurzübersicht & Bedienungsanleitung
```

**Datenfluss der Build-Pipeline**:
1. `src/billow/manifest.json` definiert `effect_name: "Billow"`, `gid: 6` (`0x06` = `MOD`, `audio_func_name: "Fx_MOD_Billow"`), `fxid: 524` (`0x020C`, eindeutig unter `1023`), `dsp_cost: 25` und die 9 Parameter.
2. `build/manifest_params.py` (`write_param_header`) erzeugt daraus `src/billow/billow_params.h` mit `BILLOW_<NAME>_SLOT` (`5..13`), UI-Grenzen und `DEFAULT_NORM`-Werten.
3. `src/billow/screen.py` lädt `screen.png`, prüft die freien Knob-Bereiche (`KNOB_SLOTS`) und liefert über `encode_rle(draw())` das RLE-komprimierte 128×64-Bild; `save_preview_png()` exportiert die `128×96`-RGBA-Maske nach `dist/Billow.png`.
4. `build/zdl_build.py` (`compile_c(..., space=0)`) kompiliert `billow.c` mit `cl6x` (`--c99 --opt_level=2 --opt_for_space=0 --disable_push_pop -mv6740 --abi=eabi --mem_model:data=far`).
5. `build/linker.py` (`link(cfg)`) linkt Objektdatei, Screen-RLE, Parameter-Deskriptoren und `.init`-Stubs zu `dist/Billow.ZDL`.

---

### 3.2 Parameter-Design (9 Knobs auf 3 Seiten)

Die Zoom-Firmware speichert die rohen Knob-Werte in `params[5 + idx]` als `raw = knob_int / 100.0f` (auch bei Enum-Knobs; Enums werden daher im DSP über `(int)(params[slot] * 100.0f + 0.5f)` dekodiert).

| Seite | Knob | Name | Bereich (UI) | Default | Skalierung / `getstr` | Funktion |
|---|---|---|---|---|---|---|
| **1** | 1 | `Speed` | `0..100` | `45` | `0` = `"Pedal"` (Tap Tempo `0x38`); `1..100` kubisch (`0.20..14.00 Hz`) | Nur aktiv bei `Sync = Off`: `"Pedal"` (`1/4` BPM) oder freie LFO-Rate |
| **1** | 2 | `Depth` | `0..100` | `65` | linear (`0.00..1.00`) | Modulationstiefe (`0..100%`) |
| **1** | 3 | `Mix` | `0..100` | `100` | linear (`0.0..1.0`) | Dry/Wet-Anteil |
| **2** | 4 | `Mode` | `0..1` | `0` | enum / `GetString_HmMode` | `0 = Harm` (Default), `1 = Amp` |
| **2** | 5 | `Wave` | `0..4` | `0` | enum / `GetString_HmWave` | `0 = Sine`, `1 = Tri`, `2 = Sq`, `3 = Ramp`, `4 = Bump` |
| **2** | 6 | `Sync` | `0..9` | `0` | enum / `GetString_HmSync` | `Off` (nutzt `Speed`) oder Notensymbole `1/1`..`1/16` (globales Pedal-BPM, überschreibt `Speed`) |
| **3** | 7 | `Level` | `0..150` | `100` | stückweise linear (`0.0..2.0`) | Ausgangspegel (`100` = Unity Default in Harm & Amp, `150` = +6 dB) |
| **3** | 8 | `Tone` | `0..100` | `50` | quadratisch / dual | LR2-Crossover (`200..900 Hz`) in `Harm`; LPF / Shelf in `Amp` |
| **3** | 9 | `Pan` | `0..100` | `0` | linear (`0..180°` L/R-Offset) | Stereo-LFO-Phasenversatz (`0` = Dual-Mono, `100` = 180° Stereo) |

**`GetString_*`-Details**:
- **`GetString_HmMode`, `GetString_HmWave`, `GetString_HmSync`**: Nutzen die gemeinsame Inline-Hilfsfunktion `hm_name()` über 5-Byte-NUL-gepaddete Lookup-Tabellen (`hm_mode_names`, `hm_wave_names`, `hm_sync_names`) — komplett ohne Schleifen und ohne Division.
- **Kombiniertes Speed/Sync-Konzept**: `Sync` hat immer Vorrang. Steht `Sync` auf einem Notenwert (`!= Off`), läuft der LFO im globalen Pedal-Tempo – unabhängig davon, wie `Speed` eingestellt ist. Nur wenn `Sync = Off` steht, ist `Speed` aktiv: `Speed = 0` (`"Pedal"`) entspricht dann der `1/4`-Note des Pedal-Tempos, `Speed = 1..100` der freien Rate (ohne Zugriff auf Firmware-Speicher).

---

### 3.3 DSP-Architektur in `billow.c`

#### Zustandsstruktur `HmState`
Alle persistierten Werte liegen in `HmState` (**112 Bytes**, 4-Byte-aligned):
- `magic`, `version`: Integritätsprüfung (`0x424C4F57u`, `4u`).
- `phase`: 32-Bit-Unsigned-Phasenakkumulator (`0 .. 2^32 - 1` = ein Zyklus).
- `lp1L`, `lp2L`, `hp1L`, `hp2L`, `lp1R`, `lp2R`, `hp1R`, `hp2R`: Kaskadierte 1-Pol-Zustände für das 2.-Ordnung-Linkwitz-Riley-Crossover (`LR2`) im `Harm`-Modus.
- `ap1L`, `ap2L`, `ap1R`, `ap2R`: Zustände des zweistufigen 1.-Ordnung-Allpass-Vibe-Netzwerks im `Harm`-Modus.
- `ampToneL`, `ampToneR`: Tiefpass-Zustände für das Vollband-Tone-Filter im `Amp`-Modus.
- `sqSlewL`, `sqSlewR`: Zustände der ~3-ms-Slew-Limiter (`0.045f`) für die Rechteck-Wellenform (`L`/`R`).
- `rampSlewL`, `rampSlewR`: Zustände der ~2-ms-Slew-Limiter (`0.065f`) für die Ramp-Wellenform (`L`/`R`).
- `depth`, `mix`, `level`, `pan`, `gXover`, `gAmpTone`, `ampBright`: Geglättete Parameter- und Filterkoeffizienten.

#### Tempo-Sync & 4-OS-Fingerprint-Tabelle (`hm_f_fw`)
Ist `syncIdx == 0` (`Off`):
- Bei `Speed = 0` (`speedKnob < 0.005f`) folgt der LFO der Viertelnote des Pedal-Tempos (`bpm * hm_sync_hz_per_bpm[5]`).
- Bei `Speed = 1..100` gilt mit $s = \max(0, (\text{speedKnob} - 0{,}01) \cdot 1{,}0101010)$ die kubische freie Kurve (`0,20..14,00 Hz`, Default `Speed = 45` ≈ `1,98 Hz`):
$$\text{freqHz} = 0{,}20 + 1{,}60 \cdot s + 12{,}20 \cdot s^3$$
In diesem Fall wird `hm_fw()` **nicht** aufgerufen (keine Zugriffe auf Firmware-Speicheradressen).
Ist `syncIdx` in `1..9` (oder `Speed = 0`), wird `bpm = hm_pedal_bpm(hm_fw())` bestimmt:
- `hm_fw()` prüft die bekannte 4-OS-Fingerprint-Tabelle `hm_f_fw` (jeweils 3 Adress-/Wert-Paare für **G1on/G1Xon 1.21 / B1on/B1Xon 1.30**, **MS-70CDR 2.10**, **MS-50G 3.10**, **MS-60B 2.10**). Bei Treffer liest `hm_pedal_bpm()` das OS-Tempo-Wort (`0x1181BB2C`, `0xC009C06C`, `0xC009C06C`, `0xC008C75C`), sofern es im Bereich `40..250` liegt; andernfalls (oder auf unbekannter Firmware / Host-Simulation) fällt es sicher auf `120.0f` BPM zurück.

Die Frequenz ergibt sich ohne Division über die vorberechnete Tabelle `hm_sync_hz_per_bpm[10]` ($\text{mult} / 60$):
$$\text{freqHz} = \text{bpm} \cdot \text{hm\_sync\_hz\_per\_bpm}[\text{syncIdx}]$$
und das Phaseninkrement lautet (über Hardware-`SPTRUNC` via `(uint32_t)(int32_t)` ohne `__c6xabi_fixfu`):
$$\text{phaseInc} = \lfloor \text{freqHz} \cdot 97391{,}5483 \rfloor \quad \text{mit } \frac{2^{32}}{44100} \approx 97391{,}5483$$

#### LFO, Stereo-Panning & Wellenformen (ohne `libm`)
In jedem Sample wird zunächst der Stereo-Phasenversatz über einen überlaufsicheren Shift berechnet (ohne `__c6xabi_fixfu`):
```c
uint32_t panOffset = (uint32_t)(int32_t)(pan * 1073741824.0f) << 1;
uint32_t phaseL = phase;
uint32_t phaseR = phase + panOffset; /* 0..180 deg je nach Pan 0..100 */
```
Für `phaseL` und `phaseR` wird jeweils `t = (float)(int32_t)ph * (1.0f / 2147483648.0f)` ($t \in [-1, 1)$) berechnet:
- **Sine (`Wave = 0`)**: Parabolische Sinus-Approximation mit Verfeinerung (max. Fehler ~0,001):
  $$y = 4 t (1 - |t|), \qquad \text{lfoSine} = 0{,}225 \cdot (y |y| - y) + y$$
- **Triangle (`Wave = 1`)**:
  $$\text{lfoTri} = 1 - 2 |t|$$
- **Soft-Slewed Square (`Wave = 2`)**:
  Das harte Rechteck `sqTarget = (t >= 0.0f) ? 1.0f : -1.0f` wird mit `sqSlew += 0.045f * (sqTarget - sqSlew)` (~3 ms Kanten-Slew) geglättet.
- **Ramp (`Wave = 3`)**:
  Steigende Sägezahn-Rampe `rampTarget = 2.0f * ((float)ph * (1.0f / 4294967296.0f)) - 1.0f`, geglättet mit `rampSlew += 0.065f * (rampTarget - rampSlew)` (~2 ms Anti-Click-Slew beim Zurückspringen).
- **Bump (`Wave = 4`)**:
  Weiche, druckvolle $C^1$-Kuppel mit $x = 1 - |t|$:
  $$\text{lfoBump} = 2 \cdot \big(x^2 (3 - 2x)\big) - 1$$

Alle fünf Wellenformen werden in der Innenschleife verzweigungsfrei über `wSine`, `wTri`, `wSq`, `wRamp` und `wBump` gemischt.

#### Crossover, 180°-Modulation, Phaser/Vibe & Output
- **Crossover & LFO-Sweep (`Harm`-Modus)**:
  Die Trennfrequenz $f_c = 200 + 700 \cdot \text{toneKnob}^2$ (`200..900 Hz`, Default `375 Hz` bei `Tone = 50`) wird über $w = f_c \cdot \frac{2\pi}{44100}$ und $g_{\text{xover}} = w - 0{,}5 w^2$ berechnet und pro Sample abhängig von `vibeAmt = depth * depth` moduliert:
  ```c
  float vibeAmt = depth * depth;
  float gMod = gXover * (1.0f + 0.55f * vibeAmt * lfo);
  ```
  Pro Kanal arbeitet ein **komplementäres 2.-Ordnung-Linkwitz-Riley-Crossover (`LR2`, 12 dB/Oktave)** aus zwei kaskadierten 1-Pol-Stufen (`lp1/lp2` und `hp1/hp2`; invertiertes `h2` summiert phasenstarr flach).
- **180°-gegenphasige Bandmodulation & Allpass-Vibe-Netzwerk (`Harm`-Modus)**:
  ```c
  float uBase  = 0.5f + 0.5f * lfo;
  float gLowH  = (1.0f - depth) + depth * uBase;
  float gHighH = (1.0f - depth) + depth * (1.0f - uBase);
  float harmL  = lp2L * gLowH - h2L * gHighH;
  ```
  Anschließend durchläuft `harmL`/`harmR` ein **2-stufiges Unity-Gain-Allpass-Vibe-Netzwerk** ($H(z) = (-a + z^{-1})/(1 - a z^{-1})$ mit $a = 1 - (0{,}035 + 0{,}170 \cdot \text{uBase})$, Sweep `~250..1600 Hz`), das mit `vibeMix = 0.45f * vibeAmt` zugemischt wird (`harm += vibeMix * (y2 - harm)`). Bei moderatem `Depth` bleibt der Klang warm-klassisch, während hohe `Depth`-Werte einen deutlichen Phaser-/Uni-Vibe-Sweep ohne Übersteuerung liefern.
- **`Amp`-Modus (EA / Diamond Optical)**:
  Auf `Sine` formt `uSine = uBase * (0.55f + 0.45f * uBase)` eine asymmetrische optische Kurve mit sanfter Lautheitskompensation (`gAmp = ((1.0f - depth) + depth * uAmp) * (1.0f + 0.20f * depth)`).
- **Wet-only `Tone`, phasenangepasstes `Mix` & Ausgangspegel**:
  `Harm` und `Amp` werden verzweigungsfrei über `isHarm` / `isAmp` ausgewählt (`rawWet`) und durchlaufen **gemeinsam** das Wet-only-`Tone`-Filter: unter 50 als warmer LPF (`0.06 + 0.94 * (2 * toneKnob)^2`, ~430 Hz bis flach), bei 50 komplett transparent und über 50 als deutlicher Presence-Shelf (`1.60 * (toneKnob - 0.5)`, bis +5,1 dB). Im `Harm`-Modus dient die phasenangepasste Crossover-Summe (`dryRef = lp2 - h2`) als Dry-Referenz für `Mix` (`(dry + mix * (wet - dry)) * level`), sodass bei `Mix < 100 %` keinerlei 180°-Höhenauslöschung entsteht.
- **Anti-Zipper-Smoothing**:
  `depth`, `mix` und `level` werden pro Sample mit `0.005f` (~4,5 ms Zeitkonstante), `gXover`, `gAmpTone` und `ampBright` pro 8-Sample-Block mit `0.05f` geglättet.

---

### 3.4 UI-Bitmap (`screen.py`, `screen.png` & `dist/Billow.png`)

`src/billow/screen.py` generiert ein 128×64-Monochrom-Bitmap (`screen.png`, Zoom-RLE-Größe: **460 Bytes**) im Stompbox-Pedal-Look:
- **Header-Artwork**: Zwei schäumende 8-Bit-Wellenberge (`x = 11..115`), verschmolzen mit dem geschwungenen `BILLOW`-Schriftzug und dem Untertitel `HARMONIC TREM`.
- **3 Live-Drehregler-Platzhalter**: `SPEED` (`parameterId: 2` bei `(18, 41)`), `DEPTH` (`parameterId: 3` bei `(54, 41)`) und `WAVE` (`parameterId: 6` bei `(90, 41)`) sind als Kreise mit Indikatorstrich gezeichnet und mit vollen Beschriftungen oberhalb platziert.
- **Live-Regler-Darstellung & Vorschau-Maske**: In `build.py` wird `knob_style=KNOB_STYLES[7]` (`[20, 15, 11, 0, 7, 0]`) genutzt, sodass die Zoom-Firmware das eingebaute Drehregler-Widget direkt an diesen Positionen einblendet. `save_preview_png()` erzeugt zudem `dist/Billow.png` als `128×96`-RGBA-Maske (schwarze Pixel auf transparentem Hintergrund im 4:3-LCD-Seitenverhältnis) für den Zoom Effect Manager.

---

## 4. Verifikation & Build-Anleitung

### 4.1 Lokale Checks (ohne TI C6000 CGT)
Im Repository-Wurzelverzeichnis lassen sich Header-Generierung, Screen-Bitmap-Prüfung und Host-C-Kompilierung jederzeit ausführen:

```bash
# 1. C-Parameter-Header aus manifest.json neu generieren
python3 -B src/billow/build.py --headers

# 2. Screen-Bitmap und Knob-Slots prüfen (RLE-Größe anzeigen)
python3 -B src/billow/screen.py

# 3. C99-Syntax- und Warnungsprüfung auf dem Host
clang -std=c99 -O2 -Wall -Wextra -Werror -c src/billow/billow.c -o /tmp/billow_host.o
```

Bei der Host-DSP-Simulation (`clang -std=c99 -O2 -Wall -Wextra -Werror`) wurden folgende Eigenschaften verifiziert:
- **`Harm`-Modus**: 100 Hz vs. 4000 Hz Hüllkurven-Korrelation **-0,9848** (180° gegenphasig), 0 NaNs.
- **`Amp`-Modus**: 100 Hz vs. 4000 Hz Hüllkurven-Korrelation **+0,9975** (gleichphasig), 0 NaNs.
- **Tempo-Sync & Wellenformen**: Exakte Frequenzen bei 120 BPM (`1/4` = 2,00 Hz, `1/8` = 4,00 Hz, `1/8T` = 6,00 Hz), 60 BPM (`1/4` = 1,00 Hz), 240 BPM (`1/16` = 16,00 Hz) sowie weiche Flanken beim Soft-Slew-Square (`< 0,05` pro Sample).
- **`GetString_*`-Callbacks**: Alle Texte für `Mode`, `Wave` und `Sync` verifiziert.
- **Ziddle-Emulation**: `ziddle effect check` PASS; `ziddle effect render` läuft bei `Sync = 0` sauber ohne `--allow-substituted-memory`.

### 4.2 Finaler `.ZDL`-Build mit TI C6000 CGT (`cl6x`)
Für das Erzeugen von `dist/Billow.ZDL` und `dist/Billow.png` wird der **TI C6000 Code Generation Tools** Compiler (`cl6x`, `8.5.0.LTS`) benötigt:

```bash
# TI_CGT_ROOT setzen (z. B. macOS /Applications/ti/... oder Windows C:/ti/...)
export TI_CGT_ROOT=/Applications/ti/ti-cgt-c6000_8.5.0.LTS

# Vollständiger Build -> dist/Billow.ZDL (9867 B, v2.05) + dist/Billow.png
python3 -B src/billow/build.py
```

Ergebnis des aktuellen Builds (`v2.05`):
- `.text`: `5376 B`, `.const`: `1560 B`, `.fardata`: `0 B` (`6936 B` gesamt, deutlich unter dem 30.104-B-Limit).
- `dist/Billow.ZDL`: `9639 B`.
- `ziddle effect check dist/Billow.ZDL`: `validation: PASS` (9 Parameter, 35 Relocations OK).

Optionale Build-Flags in `src/billow/build.py`:
- `--no-bump`: Vollständiger Build ohne Erhöhung von `fxid_version`.
- `--nop`: UI-Smoke-Test ohne DSP (`audio_nop=True`).
- `--out <pfad>`: Ausgabedatei frei wählen.
- `--gid <nr>`: Effekt-Kategorie für Tests überschreiben (z. B. `7` für `SFX`).
