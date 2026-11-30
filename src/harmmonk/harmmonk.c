/*
 * HarmMonk -- Harmonic & Amplitude Tremolo for Zoom MS-70CDR (and G1on/MS-50G/MS-60B).
 *
 * Modeled after the Jam Pedals Harmonious Monk with Tempo Sync:
 *   - Harm mode (Mode = 0): splits L and R with a complementary LPF/HPF
 *     crossover (Tone = ~250..1200 Hz) and modulates the low and high bands
 *     180 degrees out of phase.
 *   - Amp mode (Mode = 1): full-band amplitude tremolo with gentle Tone LPF.
 *   - Wave: Sine, Triangle, or soft-slewed Square.
 *   - Sync: Off (free Speed ~0.4..12.0 Hz) or 9 musical note divisions locked
 *     to Tempo (Pedal OS tempo word or manual 40..250 BPM).
 *
 * ZDL rules: no libm, no double, no integer or float division, zero .bss/.fardata
 * mutable globals (all persistent state in ctx[3] arena), branch-free inner
 * loop for SPLOOP without DINT/RINT.
 */

#include <stdint.h>
#include "harmmonk_params.h"

#ifndef HM_AUDIO_FUNC
#define HM_AUDIO_FUNC Fx_MOD_HarmMonk
#endif

#ifdef __TI_COMPILER_VERSION__
#define HM_DO_PRAGMA(x) _Pragma(#x)
#define HM_EXPAND_PRAGMA(x) HM_DO_PRAGMA(x)
#define HM_ALWAYS_INLINE(func) HM_EXPAND_PRAGMA(FUNC_ALWAYS_INLINE(func))
HM_EXPAND_PRAGMA(CODE_SECTION(HM_AUDIO_FUNC, ".audio"))
HM_EXPAND_PRAGMA(CODE_SECTION(GetString_HmMode, ".text"))
HM_EXPAND_PRAGMA(CODE_SECTION(GetString_HmWave, ".text"))
HM_EXPAND_PRAGMA(CODE_SECTION(GetString_HmSync, ".text"))
#define HM_INLINE static inline
#else
#define HM_ALWAYS_INLINE(func)
#define HM_INLINE static inline
#endif

#define HM_MAGIC   0x484D4F4Bu  /* 'HMOK' */
#define HM_VERSION 3u
#define HM_BLOCK   8

/* 4-OS fingerprint table (from drumbox.c): 3x (addr, expected_val),
 * state[31] table base, slot count, OS tempo word (whole BPM 40..250). */
#define HM_F_NFW 4u
#define HM_F_W   9u
static const uint32_t hm_f_fw[HM_F_NFW * HM_F_W] = {
    /* G1on / G1Xon 1.21, B1on / B1Xon 1.30 */
    0xC00B05CCu, 0x02C53A2Bu, 0xC00B05D0u, 0x01C50628u, 0xC009B278u, 0x0200736Du,
    0x1181B370u, 5u, 0x1181BB2Cu,
    /* MS-70CDR 2.10 */
    0xC00CBF4Cu, 0x02E7442Bu, 0xC00CBF50u, 0x01E74228u, 0xC00BB168u, 0x1021BC13u,
    0xC009C1A0u, 6u, 0xC009C06Cu,
    /* MS-50G 3.10 */
    0xC00CC68Cu, 0x02E9C02Bu, 0xC00CC690u, 0x01E9BE28u, 0xC00AB784u, 0x1041E013u,
    0xC009C1A0u, 6u, 0xC009C06Cu,
    /* MS-60B 2.10 */
    0xC00BC50Cu, 0x02EA982Bu, 0xC00BC510u, 0x01EA9628u, 0xC009B5E4u, 0x1041E413u,
    0xC008C838u, 4u, 0xC008C75Cu,
};

/* Sync division multipliers pre-divided by 60.0f: freq_hz = bpm * table[sync].
 * Indices: 0=Off, 1=1/1, 2=1/2., 3=1/2, 4=1/4., 5=1/4, 6=1/8., 7=1/8, 8=1/8T, 9=1/16. */
static const float hm_sync_hz_per_bpm[10] = {
    0.0f,
    1.0f / 240.0f,   /* 1/1  (4 beats) */
    1.0f / 180.0f,   /* 1/2. (3 beats) */
    1.0f / 120.0f,   /* 1/2  (2 beats) */
    1.0f / 90.0f,    /* 1/4. (1.5 beats) */
    1.0f / 60.0f,    /* 1/4  (1 beat) */
    1.0f / 45.0f,    /* 1/8. (0.75 beats) */
    1.0f / 30.0f,    /* 1/8  (0.5 beats) */
    1.0f / 20.0f,    /* 1/8T (1/3 beat) */
    1.0f / 15.0f,    /* 1/16 (0.25 beats) */
};

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t phase;
    float lp1L;
    float lp2L;
    float hp1L;
    float hp2L;
    float lp1R;
    float lp2R;
    float hp1R;
    float hp2R;
    float ap1L;
    float ap2L;
    float ap1R;
    float ap2R;
    float ampToneL;
    float ampToneR;
    float sqSlew;
    float depth;
    float mix;
    float level;
    float gXover;
    float gAmpTone;
    float ampBright;
} HmState;

HM_ALWAYS_INLINE(hm_absf)
HM_INLINE float hm_absf(float x)
{
    return x < 0.0f ? -x : x;
}

HM_ALWAYS_INLINE(hm_clampf)
HM_INLINE float hm_clampf(float x, float lo, float hi)
{
    if (!(x >= lo)) return lo;
    if (!(x <= hi)) return hi;
    return x;
}

HM_ALWAYS_INLINE(hm_param_f)
HM_INLINE float hm_param_f(float raw, float def, float lo, float hi)
{
    if (!(raw >= 0.0f && raw <= 100.0f)) return def;
    return hm_clampf(raw, lo, hi);
}

HM_ALWAYS_INLINE(hm_fw)
HM_INLINE const uint32_t *hm_fw(void)
{
#ifdef __TI_COMPILER_VERSION__
    uint32_t f, k;
    const uint32_t *t;
    for (f = 0u; f < HM_F_NFW; f++) {
        t = &hm_f_fw[f * HM_F_W];
        for (k = 0u; k < 6u; k += 2u) {
            if (*(volatile const uint32_t *)(uintptr_t)t[k] != t[k + 1u]) break;
        }
        if (k == 6u) return t;
    }
    return (const uint32_t *)0;
#else
    (void)hm_f_fw;
    return (const uint32_t *)0;
#endif
}

HM_ALWAYS_INLINE(hm_pedal_bpm)
HM_INLINE float hm_pedal_bpm(const uint32_t *t)
{
#ifdef __TI_COMPILER_VERSION__
    int b;
    if (!t) return 120.0f;
    b = *(volatile const int *)(uintptr_t)t[8];
    return (b >= 40 && b <= 250) ? (float)b : 120.0f;
#else
    (void)t;
    return 120.0f;
#endif
}

HM_ALWAYS_INLINE(hm_init_state)
HM_INLINE void hm_init_state(HmState *st)
{
    st->magic    = HM_MAGIC;
    st->version  = HM_VERSION;
    st->phase    = 0u;
    st->lp1L     = 0.0f;
    st->lp2L     = 0.0f;
    st->hp1L     = 0.0f;
    st->hp2L     = 0.0f;
    st->lp1R     = 0.0f;
    st->lp2R     = 0.0f;
    st->hp1R     = 0.0f;
    st->hp2R     = 0.0f;
    st->ap1L     = 0.0f;
    st->ap2L     = 0.0f;
    st->ap1R     = 0.0f;
    st->ap2R     = 0.0f;
    st->ampToneL = 0.0f;
    st->ampToneR = 0.0f;
    st->sqSlew   = 1.0f;
    st->depth    = HARMMONK_DEPTH_DEFAULT_NORM;
    st->mix      = HARMMONK_MIX_DEFAULT_NORM;
    st->level    = HARMMONK_LEVEL_DEFAULT_NORM;
    st->gXover   = 0.052f;
    st->gAmpTone = 1.0f;
    st->ampBright = 0.0f;
}

void HM_AUDIO_FUNC(unsigned int *ctx)
{
    float *params = (float *)(uintptr_t)ctx[1];
    float *fxBuf  = (float *)(uintptr_t)ctx[5];

    /* Magic shuttle required every call by Zoom firmware */
    unsigned int *magicSrc = (unsigned int *)(uintptr_t)ctx[12];
    unsigned int *magicDst = (unsigned int *)(uintptr_t)(*(unsigned int *)(uintptr_t)ctx[11]);
    *magicDst = *magicSrc;

    /* Effect bypass / uninitialized guard (standard on MS-70CDR) */
    if (params[0] < 0.5f) return;

    volatile unsigned int *desc = (volatile unsigned int *)(uintptr_t)ctx[3];
    if (!desc) return;

    uintptr_t base = (uintptr_t)desc[0];
    uintptr_t end  = (uintptr_t)desc[1];

    if (base == 0u || (base & 3u) != 0u || (end & 3u) != 0u) return;
    if (end <= base + sizeof(HmState)) return;

    HmState *st = (HmState *)(end - sizeof(HmState));
    if (st->magic != HM_MAGIC || st->version != HM_VERSION) {
        hm_init_state(st);
    }

    /* Read parameters (NaN-safe; params[5 + idx] holds raw = knob_int / 100.0f) */
    float speedKnob   = hm_param_f(params[HARMMONK_SPEED_SLOT], HARMMONK_SPEED_DEFAULT_NORM, 0.0f, 1.0f);
    float depthKnob   = hm_param_f(params[HARMMONK_DEPTH_SLOT], HARMMONK_DEPTH_DEFAULT_NORM, 0.0f, 1.0f);
    float targetDepth = depthKnob;
    float targetMix   = hm_param_f(params[HARMMONK_MIX_SLOT], HARMMONK_MIX_DEFAULT_NORM, 0.0f, 1.0f);
    float rawMode     = params[HARMMONK_MODE_SLOT];
    int   mode        = (!(rawMode >= 0.0f && rawMode <= 100.0f))
                        ? HARMMONK_MODE_UI_DEFAULT
                        : ((rawMode > 0.005f) ? 1 : 0);
    float rawWave     = params[HARMMONK_WAVE_SLOT];
    int   wave        = (!(rawWave >= 0.0f && rawWave <= 100.0f))
                        ? HARMMONK_WAVE_UI_DEFAULT
                        : (int)(rawWave * 100.0f + 0.5f);
    float rawSync     = params[HARMMONK_SYNC_SLOT];
    int   syncIdx     = (!(rawSync >= 0.0f && rawSync <= 100.0f))
                        ? HARMMONK_SYNC_UI_DEFAULT
                        : (int)(rawSync * 100.0f + 0.5f);
    float rawLevel    = hm_param_f(params[HARMMONK_LEVEL_SLOT], HARMMONK_LEVEL_DEFAULT_NORM, 0.0f, 1.5f);
    float targetLevel = (rawLevel > 1.0f) ? (1.0f + 2.0f * (rawLevel - 1.0f)) : rawLevel;
    float toneKnob    = hm_param_f(params[HARMMONK_TONE_SLOT], HARMMONK_TONE_DEFAULT_NORM, 0.0f, 1.0f);

    if (wave < 0) wave = 0; else if (wave > 2) wave = 2;
    if (syncIdx < 0) syncIdx = 0; else if (syncIdx > 9) syncIdx = 9;

    /* Compute LFO frequency in Hz */
    float freqHz;
    if (syncIdx == 0) {
        if (speedKnob < 0.005f) {
            /* Speed = 0 -> follow Pedal BPM (quarter note = 1 cycle per beat) */
            float bpm = hm_pedal_bpm(hm_fw());
            freqHz = bpm * hm_sync_hz_per_bpm[5];
        } else {
            /* Free rate (1..100): 0.20 Hz to 14.00 Hz (Speed=45 -> 1.98 Hz) */
            float s = (speedKnob - 0.01f) * 1.0101010f;
            if (s < 0.0f) s = 0.0f;
            freqHz = 0.20f + 1.60f * s + 12.20f * (s * s * s);
        }
    } else {
        float bpm = hm_pedal_bpm(hm_fw());
        freqHz = bpm * hm_sync_hz_per_bpm[syncIdx];
    }

    /* 2^32 / 44100 = 97391.5483f; signed int32_t uses hardware SPTRUNC (no __c6xabi_fixfu) */
    uint32_t phaseInc = (uint32_t)(int32_t)(freqHz * 97391.5483f);

    /* Guitar-focused LR2 crossover: 200 Hz .. 900 Hz (default 375 Hz at Tone=50)
     * w = 2*pi*fc/44100, g = w - 0.5*w*w */
    float fc = 200.0f + 700.0f * (toneKnob * toneKnob);
    float w  = fc * 0.00014247586f; /* 2*pi / 44100 */
    float targetGXover = w - 0.5f * w * w;
    st->gXover += 0.05f * (targetGXover - st->gXover);

    /* Amp mode Tone: <50 warm LPF, 50 transparent, >50 gentle presence shelf */
    float targetGAmp   = (toneKnob < 0.5f) ? (0.30f + 1.40f * toneKnob) : 0.22f;
    float targetBright = (toneKnob < 0.5f) ? 0.0f : (0.70f * (toneKnob - 0.5f));
    st->gAmpTone  += 0.05f * (targetGAmp   - st->gAmpTone);
    st->ampBright += 0.05f * (targetBright - st->ampBright);

    /* Load state into locals for SPLOOP */
    uint32_t phase    = st->phase;
    float lp1L        = st->lp1L;
    float lp2L        = st->lp2L;
    float hp1L        = st->hp1L;
    float hp2L        = st->hp2L;
    float lp1R        = st->lp1R;
    float lp2R        = st->lp2R;
    float hp1R        = st->hp1R;
    float hp2R        = st->hp2R;
    float ap1L        = st->ap1L;
    float ap2L        = st->ap2L;
    float ap1R        = st->ap1R;
    float ap2R        = st->ap2R;
    float ampToneL    = st->ampToneL;
    float ampToneR    = st->ampToneR;
    float sqSlew      = st->sqSlew;
    float depth       = st->depth;
    float mix         = st->mix;
    float level       = st->level;
    float gXover      = st->gXover;
    float gAmpTone    = st->gAmpTone;
    float ampBright   = st->ampBright;
    float ampMixLP    = (toneKnob < 0.5f) ? 1.0f : 0.0f;
    float ampMixRaw   = 1.0f - ampMixLP;
    float isAmp       = (mode == 1) ? 1.0f : 0.0f;
    float isHarm      = 1.0f - isAmp;
    float wTri        = (wave == 1) ? 1.0f : 0.0f;
    float wSq         = (wave == 2) ? 1.0f : 0.0f;
    float wSine       = 1.0f - wTri - wSq;

    int i;
    for (i = 0; i < HM_BLOCK; i++) {
        /* Smooth continuous parameters to prevent zipper noise */
        depth += 0.005f * (targetDepth - depth);
        mix   += 0.005f * (targetMix   - mix);
        level += 0.005f * (targetLevel - level);

        /* LFO phase -> t in [-1, 1) */
        float t = (float)(int32_t)phase * (1.0f / 2147483648.0f);
        float at = hm_absf(t);

        /* Sine approximation (max error ~0.001, no libm) */
        float y = 4.0f * t * (1.0f - at);
        float lfoSine = 0.225f * (y * hm_absf(y) - y) + y;

        /* Triangle in [-1, 1] */
        float lfoTri = 1.0f - 2.0f * at;

        /* Soft-slewed Square (~3 ms anti-click edge) */
        float sqTarget = (t >= 0.0f) ? 1.0f : -1.0f;
        sqSlew += 0.045f * (sqTarget - sqSlew);

        float lfo = wSine * lfoSine + wTri * lfoTri + wSq * sqSlew;

        /* Harm uses symmetric uBase for balanced crossover; Amp uses EA/Diamond optical curve on Sine */
        float uBase = 0.5f + 0.5f * lfo;
        float uSine = uBase * (0.55f + 0.45f * uBase);
        float uAmp  = wSine * uSine + (1.0f - wSine) * uBase;
        float gLowH  = (1.0f - depth) + depth * uBase;
        float gHighH = (1.0f - depth) + depth * (1.0f - uBase);
        float gAmp   = ((1.0f - depth) + depth * uAmp) * (1.0f + 0.20f * depth);

        float inL = fxBuf[i];
        float inR = fxBuf[i + HM_BLOCK];

        /* Harm mode: LFO-swept LR2 crossover + 2-stage all-pass phaser/vibe at high Depth */
        float vibeAmt = depth * depth;
        float gMod = gXover * (1.0f + 0.55f * vibeAmt * lfo);

        lp1L += gMod * (inL - lp1L);
        lp2L += gMod * (lp1L - lp2L);
        float h1L = inL - hp1L;
        hp1L += gMod * h1L;
        float h2L = h1L - hp2L;
        hp2L += gMod * h2L;

        lp1R += gMod * (inR - lp1R);
        lp2R += gMod * (lp1R - lp2R);
        float h1R = inR - hp1R;
        hp1R += gMod * h1R;
        float h2R = h1R - hp2R;
        hp2R += gMod * h2R;

        float harmL = lp2L * gLowH - h2L * gHighH;
        float harmR = lp2R * gLowH - h2R * gHighH;

        /* 2-stage unity-gain 1st-order All-Pass Vibe network (~250..1600 Hz) */
        float a = 1.0f - (0.035f + 0.170f * uBase);
        float vibeMix = 0.45f * vibeAmt;
        float y1L = -a * harmL + ap1L;
        ap1L = harmL + a * y1L;
        float y2L = -a * y1L + ap2L;
        ap2L = y1L + a * y2L;
        harmL += vibeMix * (y2L - harmL);

        float y1R = -a * harmR + ap1R;
        ap1R = harmR + a * y1R;
        float y2R = -a * y1R + ap2R;
        ap2R = y1R + a * y2R;
        harmR += vibeMix * (y2R - harmR);

        /* Amp mode: EA/Diamond optical modulation with subtle loudness compensation & full-range Tone */
        float ampRawL = inL * gAmp;
        float ampRawR = inR * gAmp;
        ampToneL += gAmpTone * (ampRawL - ampToneL);
        ampToneR += gAmpTone * (ampRawR - ampToneR);
        float ampOutL = ampMixLP * ampToneL + ampMixRaw * (ampRawL + ampBright * (ampRawL - ampToneL));
        float ampOutR = ampMixLP * ampToneR + ampMixRaw * (ampRawR + ampBright * (ampRawR - ampToneR));

        float wetL = isHarm * harmL + isAmp * ampOutL;
        float wetR = isHarm * harmR + isAmp * ampOutR;

        fxBuf[i]            = (inL + mix * (wetL - inL)) * level;
        fxBuf[i + HM_BLOCK] = (inR + mix * (wetR - inR)) * level;

        phase += phaseInc;
    }

    st->phase    = phase;
    st->lp1L     = lp1L;
    st->lp2L     = lp2L;
    st->hp1L     = hp1L;
    st->hp2L     = hp2L;
    st->lp1R     = lp1R;
    st->lp2R     = lp2R;
    st->hp1R     = hp1R;
    st->hp2R     = hp2R;
    st->ap1L     = ap1L;
    st->ap2L     = ap2L;
    st->ap1R     = ap1R;
    st->ap2R     = ap2R;
    st->ampToneL = ampToneL;
    st->ampToneR = ampToneR;
    st->sqSlew   = sqSlew;
    st->depth    = depth;
    st->mix      = mix;
    st->level    = level;
}

/* ------------------------------------------------------------------------
 * Knob display callbacks (in .text, no calls, no loops, no division)
 * ---------------------------------------------------------------------- */

static const uint8_t hm_mode_names[2 * 5] = {
    'H','a','r','m', 0,
    'A','m','p', 0,  0,
};

static const uint8_t hm_wave_names[3 * 5] = {
    'S','i','n','e', 0,
    'T','r','i', 0,  0,
    'S','q', 0,  0,  0,
};

static const uint8_t hm_sync_names[10 * 5] = {
    'O','f','f', 0,  0,
    '1','/','1', 0,  0,
    '1','/','2','.', 0,
    '1','/','2', 0,  0,
    '1','/','4','.', 0,
    '1','/','4', 0,  0,
    '1','/','8','.', 0,
    '1','/','8', 0,  0,
    '1','/','8','T', 0,
    '1','/','1','6', 0,
};

HM_ALWAYS_INLINE(hm_name)
HM_INLINE int hm_name(const uint8_t *tab, unsigned int last, unsigned int v, char *s)
{
    const uint8_t *p = &tab[5u * (v > last ? last : v)];
    uint8_t c0 = p[0], c1 = p[1], c2 = p[2], c3 = p[3], c4 = p[4];
    s[0] = (char)c0;
    s[1] = (char)c1;
    s[2] = (char)c2;
    s[3] = (char)c3;
    s[4] = (char)c4;
    s[5] = 0;
    return (int)((c0 != 0u) + (c1 != 0u) + (c2 != 0u) + (c3 != 0u) + (c4 != 0u));
}

int GetString_HmMode(unsigned int v, char *s)
{
    return hm_name(hm_mode_names, 1u, v, s);
}

int GetString_HmWave(unsigned int v, char *s)
{
    return hm_name(hm_wave_names, 2u, v, s);
}

int GetString_HmSync(unsigned int v, char *s)
{
    return hm_name(hm_sync_names, 9u, v, s);
}
