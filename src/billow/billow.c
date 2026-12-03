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
#include "billow_params.h"

#ifndef HM_AUDIO_FUNC
#define HM_AUDIO_FUNC Fx_MOD_Billow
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

#define HM_MAGIC   0x424C4F57u  /* 'BLOW' */
#define HM_VERSION 5u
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
    float sqSlewL;
    float sqSlewR;
    float rampSlewL;
    float rampSlewR;
    float depth;
    float mix;
    float level;
    float pan;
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
    st->sqSlewL  = 1.0f;
    st->sqSlewR  = 1.0f;
    st->rampSlewL = 0.0f;
    st->rampSlewR = 0.0f;
    st->depth    = BILLOW_DEPTH_DEFAULT_NORM;
    st->mix      = BILLOW_MIX_DEFAULT_NORM;
    st->level    = BILLOW_LEVEL_DEFAULT_NORM;
    st->pan      = BILLOW_PAN_DEFAULT_NORM;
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
    float speedKnob   = hm_param_f(params[BILLOW_SPEED_SLOT], BILLOW_SPEED_DEFAULT_NORM, 0.0f, 1.0f);
    float depthKnob   = hm_param_f(params[BILLOW_DEPTH_SLOT], BILLOW_DEPTH_DEFAULT_NORM, 0.0f, 1.0f);
    float targetDepth = depthKnob;
    float targetMix   = hm_param_f(params[BILLOW_MIX_SLOT], BILLOW_MIX_DEFAULT_NORM, 0.0f, 1.0f);
    float rawMode     = params[BILLOW_MODE_SLOT];
    int   mode        = (!(rawMode >= 0.0f && rawMode <= 100.0f))
                        ? BILLOW_MODE_UI_DEFAULT
                        : ((rawMode > 0.005f) ? 1 : 0);
    float rawWave     = params[BILLOW_WAVE_SLOT];
    int   wave        = (!(rawWave >= 0.0f && rawWave <= 100.0f))
                        ? BILLOW_WAVE_UI_DEFAULT
                        : (int)(rawWave * 100.0f + 0.5f);
    float rawSync     = params[BILLOW_SYNC_SLOT];
    int   syncIdx     = (!(rawSync >= 0.0f && rawSync <= 100.0f))
                        ? BILLOW_SYNC_UI_DEFAULT
                        : (int)(rawSync * 100.0f + 0.5f);
    float rawLevel    = hm_param_f(params[BILLOW_LEVEL_SLOT], BILLOW_LEVEL_DEFAULT_NORM, 0.0f, 1.5f);
    float targetLevel = (rawLevel > 1.0f) ? (1.0f + 2.0f * (rawLevel - 1.0f)) : rawLevel;
    float toneKnob    = hm_param_f(params[BILLOW_TONE_SLOT], BILLOW_TONE_DEFAULT_NORM, 0.0f, 1.0f);
    float targetPan   = hm_param_f(params[BILLOW_PAN_SLOT], BILLOW_PAN_DEFAULT_NORM, 0.0f, 1.0f);

    if (wave < 0) wave = 0; else if (wave > 4) wave = 4;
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

    /* Wet-only Tone: <50 warm LPF (~430 Hz..flat), 50 transparent, >50 presence shelf (+5.1 dB) */
    float tNorm        = 2.0f * toneKnob;
    float targetGAmp   = (toneKnob < 0.5f) ? (0.06f + 0.94f * (tNorm * tNorm)) : 0.22f;
    float targetBright = (toneKnob < 0.5f) ? 0.0f : (1.60f * (toneKnob - 0.5f));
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
    float sqSlewL     = st->sqSlewL;
    float sqSlewR     = st->sqSlewR;
    float rampSlewL   = st->rampSlewL;
    float rampSlewR   = st->rampSlewR;
    float depth       = st->depth;
    float mix         = st->mix;
    float level       = st->level;
    float pan         = st->pan;
    float gXover      = st->gXover;
    float gAmpTone    = st->gAmpTone;
    float ampBright   = st->ampBright;
    float ampMixLP    = (toneKnob < 0.5f) ? 1.0f : 0.0f;
    float ampMixRaw   = 1.0f - ampMixLP;
    float isAmp       = (mode == 1) ? 1.0f : 0.0f;
    float isHarm      = 1.0f - isAmp;
    float wTri        = (wave == 1) ? 1.0f : 0.0f;
    float wSq         = (wave == 2) ? 1.0f : 0.0f;
    float wRamp       = (wave == 3) ? 1.0f : 0.0f;
    float wBump       = (wave == 4) ? 1.0f : 0.0f;
    float wSine       = 1.0f - wTri - wSq - wRamp - wBump;

    int i;
    for (i = 0; i < HM_BLOCK; i++) {
        /* Smooth continuous parameters to prevent zipper noise */
        depth += 0.005f * (targetDepth - depth);
        mix   += 0.005f * (targetMix   - mix);
        level += 0.005f * (targetLevel - level);
        pan   += 0.005f * (targetPan   - pan);

        /* Stereo L/R LFO phases (0..180-deg offset via overflow-safe shift) */
        uint32_t panOffset = (uint32_t)(int32_t)(pan * 1073741824.0f) << 1;
        uint32_t phaseL = phase;
        uint32_t phaseR = phase + panOffset;

        /* Left LFO evaluation */
        float tL = (float)(int32_t)phaseL * (1.0f / 2147483648.0f);
        float atL = hm_absf(tL);
        float yL = 4.0f * tL * (1.0f - atL);
        float lfoSineL = 0.225f * (yL * hm_absf(yL) - yL) + yL;
        float lfoTriL = 1.0f - 2.0f * atL;
        float sqTargetL = (tL >= 0.0f) ? 1.0f : -1.0f;
        sqSlewL += 0.045f * (sqTargetL - sqSlewL);
        float rampTargetL = 2.0f * ((float)phaseL * (1.0f / 4294967296.0f)) - 1.0f;
        rampSlewL += 0.065f * (rampTargetL - rampSlewL);
        float xBumpL = 1.0f - atL;
        float lfoBumpL = 2.0f * (xBumpL * xBumpL * (3.0f - 2.0f * xBumpL)) - 1.0f;
        float lfoL = wSine * lfoSineL + wTri * lfoTriL + wSq * sqSlewL + wRamp * rampSlewL + wBump * lfoBumpL;

        /* Right LFO evaluation */
        float tR = (float)(int32_t)phaseR * (1.0f / 2147483648.0f);
        float atR = hm_absf(tR);
        float yR = 4.0f * tR * (1.0f - atR);
        float lfoSineR = 0.225f * (yR * hm_absf(yR) - yR) + yR;
        float lfoTriR = 1.0f - 2.0f * atR;
        float sqTargetR = (tR >= 0.0f) ? 1.0f : -1.0f;
        sqSlewR += 0.045f * (sqTargetR - sqSlewR);
        float rampTargetR = 2.0f * ((float)phaseR * (1.0f / 4294967296.0f)) - 1.0f;
        rampSlewR += 0.065f * (rampTargetR - rampSlewR);
        float xBumpR = 1.0f - atR;
        float lfoBumpR = 2.0f * (xBumpR * xBumpR * (3.0f - 2.0f * xBumpR)) - 1.0f;
        float lfoR = wSine * lfoSineR + wTri * lfoTriR + wSq * sqSlewR + wRamp * rampSlewR + wBump * lfoBumpR;

        /* Harm uses symmetric uBase for balanced crossover; Amp uses EA/Diamond optical curve on Sine */
        float uBaseL = 0.5f + 0.5f * lfoL;
        float uSineL = uBaseL * (0.55f + 0.45f * uBaseL);
        float uAmpL  = wSine * uSineL + (1.0f - wSine) * uBaseL;
        float gLowH_L  = (1.0f - depth) + depth * uBaseL;
        float gHighH_L = (1.0f - depth) + depth * (1.0f - uBaseL);
        float gAmpL    = ((1.0f - depth) + depth * uAmpL) * (1.0f + 0.75f * depth);

        float uBaseR = 0.5f + 0.5f * lfoR;
        float uSineR = uBaseR * (0.55f + 0.45f * uBaseR);
        float uAmpR  = wSine * uSineR + (1.0f - wSine) * uBaseR;
        float gLowH_R  = (1.0f - depth) + depth * uBaseR;
        float gHighH_R = (1.0f - depth) + depth * (1.0f - uBaseR);
        float gAmpR    = ((1.0f - depth) + depth * uAmpR) * (1.0f + 0.75f * depth);

        float inL = fxBuf[i];
        float inR = fxBuf[i + HM_BLOCK];

        /* Harm mode: LFO-swept LR2 crossover + 2-stage all-pass phaser/vibe at high Depth */
        float vibeAmt = depth * depth;
        float gModL = gXover * (1.0f + 0.55f * vibeAmt * lfoL);
        float gModR = gXover * (1.0f + 0.55f * vibeAmt * lfoR);

        lp1L += gModL * (inL - lp1L);
        lp2L += gModL * (lp1L - lp2L);
        float h1L = inL - hp1L;
        hp1L += gModL * h1L;
        float h2L = h1L - hp2L;
        hp2L += gModL * h2L;

        lp1R += gModR * (inR - lp1R);
        lp2R += gModR * (lp1R - lp2R);
        float h1R = inR - hp1R;
        hp1R += gModR * h1R;
        float h2R = h1R - hp2R;
        hp2R += gModR * h2R;

        float harmMakeup = 1.0f + 0.95f * depth;
        float harmL = (lp2L * gLowH_L - h2L * gHighH_L) * harmMakeup;
        float harmR = (lp2R * gLowH_R - h2R * gHighH_R) * harmMakeup;

        /* 2-stage unity-gain 1st-order All-Pass Vibe network (~250..1600 Hz) */
        float vibeMix = 0.45f * vibeAmt;
        float aL = 1.0f - (0.035f + 0.170f * uBaseL);
        float y1L = -aL * harmL + ap1L;
        ap1L = harmL + aL * y1L;
        float y2L = -aL * y1L + ap2L;
        ap2L = y1L + aL * y2L;
        harmL += vibeMix * (y2L - harmL);

        float aR = 1.0f - (0.035f + 0.170f * uBaseR);
        float y1R = -aR * harmR + ap1R;
        ap1R = harmR + aR * y1R;
        float y2R = -aR * y1R + ap2R;
        ap2R = y1R + aR * y2R;
        harmR += vibeMix * (y2R - harmR);

        /* Phase-aligned dry reference in Harm mode prevents 180-deg LR2 high cancellation on Mix < 100 */
        float dryRefL = lp2L - h2L;
        float dryRefR = lp2R - h2R;

        /* Amp mode: EA/Diamond optical modulation with subtle loudness compensation */
        float ampRawL = inL * gAmpL;
        float ampRawR = inR * gAmpR;

        /* Apply Tone to the modulated wet signal in both Harm and Amp modes */
        float rawWetL = isHarm * harmL + isAmp * ampRawL;
        float rawWetR = isHarm * harmR + isAmp * ampRawR;
        ampToneL += gAmpTone * (rawWetL - ampToneL);
        ampToneR += gAmpTone * (rawWetR - ampToneR);
        float wetL = ampMixLP * ampToneL + ampMixRaw * (rawWetL + ampBright * (rawWetL - ampToneL));
        float wetR = ampMixLP * ampToneR + ampMixRaw * (rawWetR + ampBright * (rawWetR - ampToneR));

        float dryL = isHarm * dryRefL + isAmp * inL;
        float dryR = isHarm * dryRefR + isAmp * inR;

        fxBuf[i]            = (dryL + mix * (wetL - dryL)) * level;
        fxBuf[i + HM_BLOCK] = (dryR + mix * (wetR - dryR)) * level;

        phase += phaseInc;
    }

    st->phase     = phase;
    st->lp1L      = lp1L;
    st->lp2L      = lp2L;
    st->hp1L      = hp1L;
    st->hp2L      = hp2L;
    st->lp1R      = lp1R;
    st->lp2R      = lp2R;
    st->hp1R      = hp1R;
    st->hp2R      = hp2R;
    st->ap1L      = ap1L;
    st->ap2L      = ap2L;
    st->ap1R      = ap1R;
    st->ap2R      = ap2R;
    st->ampToneL  = ampToneL;
    st->ampToneR  = ampToneR;
    st->sqSlewL   = sqSlewL;
    st->sqSlewR   = sqSlewR;
    st->rampSlewL = rampSlewL;
    st->rampSlewR = rampSlewR;
    st->depth     = depth;
    st->mix       = mix;
    st->level     = level;
    st->pan       = pan;
}

/* ------------------------------------------------------------------------
 * Knob display callbacks (in .text, no calls, no loops, no division)
 * ---------------------------------------------------------------------- */

static const uint8_t hm_mode_names[2 * 5] = {
    'H','a','r','m', 0,
    'A','m','p', 0,  0,
};

static const uint8_t hm_wave_names[5 * 5] = {
    'S','i','n','e', 0,
    'T','r','i', 0,  0,
    'S','q', 0,  0,  0,
    'R','a','m','p', 0,
    'B','u','m','p', 0,
};

static const uint8_t hm_sync_names[10 * 5] = {
    'O','f','f', 0,  0,
    0x19,'x','4', 0,  0,
    0x19,'x','3', 0,  0,
    0x19,'x','2', 0,  0,
    0x19,'.', 0,  0,  0,
    0x19, 0,  0,  0,  0,
    0x18,'.', 0,  0,  0,
    0x18, 0,  0,  0,  0,
    0x19,' ','3', 0,  0,
    0x17, 0,  0,  0,  0,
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

int GetString_HmSpeed(unsigned int v, char *s)
{
    if (v == 0u) {
        s[0] = 'P';
        s[1] = 'e';
        s[2] = 'd';
        s[3] = 'a';
        s[4] = 'l';
        s[5] = 0;
        return 5;
    }
    if (v >= 100u) {
        s[0] = '1';
        s[1] = '0';
        s[2] = '0';
        s[3] = 0;
        return 3;
    }
    unsigned int tens = (v * 205u) >> 11;
    unsigned int ones = v - tens * 10u;
    if (tens > 0u) {
        s[0] = (char)('0' + tens);
        s[1] = (char)('0' + ones);
        s[2] = 0;
        return 2;
    }
    s[0] = (char)('0' + ones);
    s[1] = 0;
    return 1;
}

int GetString_HmMode(unsigned int v, char *s)
{
    return hm_name(hm_mode_names, 1u, v, s);
}

int GetString_HmWave(unsigned int v, char *s)
{
    return hm_name(hm_wave_names, 4u, v, s);
}

int GetString_HmSync(unsigned int v, char *s)
{
    return hm_name(hm_sync_names, 9u, v, s);
}
