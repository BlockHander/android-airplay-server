#include "audio_dsp.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <strings.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace {

constexpr float kLoudnessLowHz = 130.0f;
constexpr float kLoudnessLowSlope = 0.4f;
constexpr float kLoudnessLowDbPerDb = 0.52f;
constexpr float kLoudnessHighHz = 10500.0f;
constexpr float kLoudnessHighSlope = 1.0f;
constexpr float kLoudnessHighDbPerDb = 0.15f;
constexpr float kLoudnessAttStepDb = 0.5f;
constexpr uint32_t kUnityBlocksBeforeBypass = 8U;

inline float clampf(float v, float lo, float hi) {
    return std::max(lo, std::min(hi, v));
}

inline int16_t floatToInt16(float v) {
    const float scaled = v * 32768.0f;
    if (scaled >= 32767.0f) return 32767;
    if (scaled <= -32768.0f) return -32768;
    return static_cast<int16_t>(lrintf(scaled));
}

uint8_t filterTypeFromToken(const char *tok) {
    if (!tok) return DSP_FILTER_PK;
    if (strcasecmp(tok, "PK_REW") == 0) return DSP_FILTER_PK_REW;
    if (strcasecmp(tok, "PK") == 0) return DSP_FILTER_PK;
    if (strcasecmp(tok, "LP") == 0) return DSP_FILTER_LP;
    if (strcasecmp(tok, "HP") == 0) return DSP_FILTER_HP;
    if (strcasecmp(tok, "BP") == 0) return DSP_FILTER_BP;
    if (strcasecmp(tok, "NOTCH") == 0 || strcasecmp(tok, "NO") == 0) return DSP_FILTER_NOTCH;
    if (strcasecmp(tok, "LS") == 0) return DSP_FILTER_LS;
    if (strcasecmp(tok, "HS") == 0) return DSP_FILTER_HS;
    return DSP_FILTER_PK;
}

}  // namespace

AudioDsp::AudioDsp(int sampleRate, int channels)
    : mSampleRate(sampleRate > 0 ? sampleRate : 44100),
      mSampleRateAtomic(sampleRate > 0 ? sampleRate : 44100),
      mChannels(channels > 0 ? channels : 2) {
    reset();
}

void AudioDsp::setConfig(const DspConfig &cfg) {
    std::lock_guard<std::mutex> lk(mLock);
    mPendingPlan = buildPlan(cfg, mSampleRate);
    mPendingGen.fetch_add(1, std::memory_order_release);
}

void AudioDsp::setSampleRate(int sampleRate) {
    if (sampleRate <= 0) return;
    {
        std::lock_guard<std::mutex> lk(mLock);
        if (mSampleRate == sampleRate) return;
        mSampleRate = sampleRate;
        mSampleRateAtomic.store(sampleRate, std::memory_order_release);
        mPendingPlan = buildPlan(mPendingPlan.cfg, mSampleRate);
        mPendingGen.fetch_add(1, std::memory_order_release);
    }
    reset();
}

void AudioDsp::reset() {
    mResetRequested.store(true, std::memory_order_release);
}

void AudioDsp::parseEqBands(const char *str, DspConfig &cfg) {
    cfg.eqFilterCount = 0;
    if (!str || !*str) return;

    const char *p = str;
    while (*p && cfg.eqFilterCount < DSP_MAX_FILTERS) {
        while (*p == ';' || *p == ' ' || *p == '\n' || *p == '\r') ++p;
        if (!*p) break;

        const char *end = strchr(p, ';');
        std::string entry = end ? std::string(p, static_cast<size_t>(end - p)) : std::string(p);
        p = end ? (end + 1) : (p + strlen(p));

        // Format: type:freqHz:gainDb:q:enabled (enabled defaults to 1 if omitted)
        char typeBuf[16] = {};
        float freq = 1000.0f;
        float gain = 0.0f;
        float q = 1.0f;
        int en = 1;
        int parsed = sscanf(entry.c_str(), "%15[^:]:%f:%f:%f:%d", typeBuf, &freq, &gain, &q, &en);
        if (parsed < 4) continue;
        if (!std::isfinite(freq) || !std::isfinite(gain) || !std::isfinite(q)) continue;

        DspFilter &f = cfg.eqFilters[cfg.eqFilterCount++];
        f.type = filterTypeFromToken(typeBuf);
        f.frequencyHz = clampf(freq, 10.0f, 20000.0f);
        f.gainDb = clampf(gain, -24.0f, 24.0f);
        f.q = clampf(q, 0.05f, 50.0f);
        f.enabled = (en != 0);
    }
}

AudioDsp::BiquadCoeff AudioDsp::computeFilter(const DspFilter &f, int sampleRate) {
    BiquadCoeff c;
    const float sr = static_cast<float>(sampleRate);
    const float fc = clampf(f.frequencyHz, 10.0f, sr * 0.45f);
    const float q = clampf(f.q, 0.05f, 50.0f);
    const float gainDb = clampf(f.gainDb, -24.0f, 24.0f);

    const float w0 = 2.0f * static_cast<float>(M_PI) * fc / sr;
    const float cw = cosf(w0);
    const float sw = sinf(w0);
    const float A = powf(10.0f, gainDb / 40.0f);
    const float alpha = sw / (2.0f * q);

    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a0 = 1.0f, a1 = 0.0f, a2 = 0.0f;

    switch (f.type) {
        case DSP_FILTER_PK:
            b0 = 1.0f + alpha * A;
            b1 = -2.0f * cw;
            b2 = 1.0f - alpha * A;
            a0 = 1.0f + alpha / A;
            a1 = -2.0f * cw;
            a2 = 1.0f - alpha / A;
            break;

        case DSP_FILTER_PK_REW: {
            // REW Generic peaking filter convention
            const float g = powf(10.0f, gainDb / 20.0f);
            const float alphaRew = sw / (2.0f * q * sqrtf(std::max(g, 1e-6f)));
            b0 = 1.0f + alphaRew * g;
            b1 = -2.0f * cw;
            b2 = 1.0f - alphaRew * g;
            a0 = 1.0f + alphaRew / g;
            a1 = -2.0f * cw;
            a2 = 1.0f - alphaRew / g;
            break;
        }

        case DSP_FILTER_LP:
            b0 = (1.0f - cw) * 0.5f;
            b1 = 1.0f - cw;
            b2 = (1.0f - cw) * 0.5f;
            a0 = 1.0f + alpha;
            a1 = -2.0f * cw;
            a2 = 1.0f - alpha;
            break;

        case DSP_FILTER_HP:
            b0 = (1.0f + cw) * 0.5f;
            b1 = -(1.0f + cw);
            b2 = (1.0f + cw) * 0.5f;
            a0 = 1.0f + alpha;
            a1 = -2.0f * cw;
            a2 = 1.0f - alpha;
            break;

        case DSP_FILTER_BP:
            b0 = alpha;
            b1 = 0.0f;
            b2 = -alpha;
            a0 = 1.0f + alpha;
            a1 = -2.0f * cw;
            a2 = 1.0f - alpha;
            break;

        case DSP_FILTER_NOTCH:
            b0 = 1.0f;
            b1 = -2.0f * cw;
            b2 = 1.0f;
            a0 = 1.0f + alpha;
            a1 = -2.0f * cw;
            a2 = 1.0f - alpha;
            break;

        case DSP_FILTER_LS: {
            const float sa = 2.0f * sqrtf(A) * alpha;
            b0 = A * ((A + 1.0f) - (A - 1.0f) * cw + sa);
            b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cw);
            b2 = A * ((A + 1.0f) - (A - 1.0f) * cw - sa);
            a0 = (A + 1.0f) + (A - 1.0f) * cw + sa;
            a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cw);
            a2 = (A + 1.0f) + (A - 1.0f) * cw - sa;
            break;
        }

        case DSP_FILTER_HS: {
            const float sa = 2.0f * sqrtf(A) * alpha;
            b0 = A * ((A + 1.0f) + (A - 1.0f) * cw + sa);
            b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cw);
            b2 = A * ((A + 1.0f) + (A - 1.0f) * cw - sa);
            a0 = (A + 1.0f) - (A - 1.0f) * cw + sa;
            a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cw);
            a2 = (A + 1.0f) - (A - 1.0f) * cw - sa;
            break;
        }

        default:
            return c;
    }

    if (fabsf(a0) < 1e-12f) return c;
    const float inv = 1.0f / a0;
    c.b0 = b0 * inv;
    c.b1 = b1 * inv;
    c.b2 = b2 * inv;
    c.a1 = a1 * inv;
    c.a2 = a2 * inv;
    return c;
}

void AudioDsp::computeButterworth(BiquadCoeff &c, bool highpass, float hz, float q, int sampleRate) {
    DspFilter f;
    f.enabled = true;
    f.type = highpass ? DSP_FILTER_HP : DSP_FILTER_LP;
    f.frequencyHz = hz;
    f.gainDb = 0.0f;
    f.q = q;
    c = computeFilter(f, sampleRate);
}

void AudioDsp::computeShelf(BiquadCoeff &c, bool high, float f0, float slope, float gainDb, int sampleRate) {
    const float sr = static_cast<float>(sampleRate);
    const float A = powf(10.0f, gainDb / 40.0f);
    const float w0 = 2.0f * static_cast<float>(M_PI) * f0 / sr;
    const float cw = cosf(w0);
    const float alpha = sinf(w0) * 0.5f * sqrtf((A + 1.0f / A) * (1.0f / slope - 1.0f) + 2.0f);
    const float sa = 2.0f * sqrtf(A) * alpha;
    float b0, b1, b2, a0, a1, a2;
    if (!high) {
        b0 = A * ((A + 1.0f) - (A - 1.0f) * cw + sa);
        b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cw);
        b2 = A * ((A + 1.0f) - (A - 1.0f) * cw - sa);
        a0 = (A + 1.0f) + (A - 1.0f) * cw + sa;
        a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cw);
        a2 = (A + 1.0f) + (A - 1.0f) * cw - sa;
    } else {
        b0 = A * ((A + 1.0f) + (A - 1.0f) * cw + sa);
        b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cw);
        b2 = A * ((A + 1.0f) + (A - 1.0f) * cw - sa);
        a0 = (A + 1.0f) - (A - 1.0f) * cw + sa;
        a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cw);
        a2 = (A + 1.0f) - (A - 1.0f) * cw - sa;
    }
    const float inv = 1.0f / a0;
    c.b0 = b0 * inv;
    c.b1 = b1 * inv;
    c.b2 = b2 * inv;
    c.a1 = a1 * inv;
    c.a2 = a2 * inv;
}

AudioDsp::Plan AudioDsp::buildPlan(const DspConfig &in, int sampleRate) const {
    Plan p;
    p.cfg = in;
    p.sampleRate = sampleRate > 0 ? sampleRate : 44100;

    p.cfg.channelMode = (in.channelMode <= DSP_CH_RIGHT) ? in.channelMode : DSP_CH_STEREO;
    p.cfg.delayLeftUs = std::max(0, std::min(2000, in.delayLeftUs));
    p.cfg.delayRightUs = std::max(0, std::min(2000, in.delayRightUs));
    p.cfg.loudnessRefDb = std::max(0, std::min(DSP_LOUDNESS_REF_MAX_DB, in.loudnessRefDb));
    p.cfg.eqPreampDb = std::max(-24, std::min(0, in.eqPreampDb));
    p.cfg.xoverHz = static_cast<int>(clampf(static_cast<float>(in.xoverHz), DSP_XOVER_MIN_HZ, DSP_XOVER_MAX_HZ));
    if (p.cfg.xoverSlopeDb != 12 && p.cfg.xoverSlopeDb != 24 && p.cfg.xoverSlopeDb != 48) {
        p.cfg.xoverSlopeDb = 24;
    }

    p.preampGain = (p.cfg.eqEnabled && p.cfg.eqPreampDb < 0)
        ? powf(10.0f, static_cast<float>(p.cfg.eqPreampDb) / 20.0f)
        : 1.0f;

    p.activeEq = 0;
    if (p.cfg.eqEnabled) {
        const int count = std::min(p.cfg.eqFilterCount, DSP_MAX_FILTERS);
        for (int i = 0; i < count; ++i) {
            if (!p.cfg.eqFilters[i].enabled) continue;
            p.eqCoeff[p.activeEq++] = computeFilter(p.cfg.eqFilters[i], sampleRate);
        }
    }

    p.xoverSections = 0;
    if (p.cfg.xoverEnabled) {
        const float hz = static_cast<float>(p.cfg.xoverHz);
        if (p.cfg.xoverSlopeDb == 12) {
            // LR2: Q = 0.5
            p.xoverSections = 1;
            computeButterworth(p.xoverHp[0], true, hz, 0.5f, sampleRate);
            computeButterworth(p.xoverLp[0], false, hz, 0.5f, sampleRate);
        } else if (p.cfg.xoverSlopeDb == 24) {
            // LR4: two 2nd-order Butterworth sections (Q = 0.7071)
            p.xoverSections = 2;
            const float q = 0.70710678f;
            for (int s = 0; s < 2; ++s) {
                computeButterworth(p.xoverHp[s], true, hz, q, sampleRate);
                computeButterworth(p.xoverLp[s], false, hz, q, sampleRate);
            }
        } else {
            // LR8: two 4th-order Butterworth pairs (Q = 0.5412, 1.3066)
            p.xoverSections = 4;
            const float q1 = 0.5411961f;
            const float q2 = 1.3065630f;
            computeButterworth(p.xoverHp[0], true, hz, q1, sampleRate);
            computeButterworth(p.xoverHp[1], true, hz, q2, sampleRate);
            computeButterworth(p.xoverHp[2], true, hz, q1, sampleRate);
            computeButterworth(p.xoverHp[3], true, hz, q2, sampleRate);
            computeButterworth(p.xoverLp[0], false, hz, q1, sampleRate);
            computeButterworth(p.xoverLp[1], false, hz, q2, sampleRate);
            computeButterworth(p.xoverLp[2], false, hz, q1, sampleRate);
            computeButterworth(p.xoverLp[3], false, hz, q2, sampleRate);
        }
    }

    p.delayFrames[0] = static_cast<uint32_t>(
        std::min<int>(DELAY_LEN - 1, (static_cast<int64_t>(p.cfg.delayLeftUs) * sampleRate) / 1000000));
    p.delayFrames[1] = static_cast<uint32_t>(
        std::min<int>(DELAY_LEN - 1, (static_cast<int64_t>(p.cfg.delayRightUs) * sampleRate) / 1000000));

    p.bypass = (p.cfg.channelMode == DSP_CH_STEREO) &&
               !p.cfg.muteLeft && !p.cfg.muteRight &&
               !p.cfg.invertLeft && !p.cfg.invertRight &&
               p.delayFrames[0] == 0 && p.delayFrames[1] == 0 &&
               !p.cfg.loudnessEnabled &&
               (!p.cfg.eqEnabled || (p.activeEq == 0 && p.preampGain == 1.0f)) &&
               !p.cfg.xoverEnabled;

    return p;
}

inline float AudioDsp::runBiquadTdf2(float x, const BiquadCoeff &c, BiquadState &s) {
    const float y = c.b0 * x + s.z1;
    s.z1 = c.b1 * x - c.a1 * y + s.z2;
    s.z2 = c.b2 * x - c.a2 * y;
    return y;
}

inline float AudioDsp::runBiquadDf1(float x, const BiquadCoeff &c, LoudnessState &s) {
    const float y = c.b0 * x + c.b1 * s.x1 + c.b2 * s.x2 - c.a1 * s.y1 - c.a2 * s.y2;
    s.x2 = s.x1;
    s.x1 = x;
    s.y2 = s.y1;
    s.y1 = y;
    return y;
}

bool AudioDsp::prepareLoudness(const DspConfig &cfg, float clientGain, int sampleRate) {
    float target = 0.0f;
    if (cfg.loudnessEnabled && clientGain > 0.0f && clientGain < 1.0f) {
        const float levelDb = 20.0f * log10f(clientGain);
        target = -levelDb - static_cast<float>(cfg.loudnessRefDb);
        target = clampf(target, 0.0f, DSP_LOUDNESS_MAX_ATT_DB);
    }

    if (!mLoudRunning && target == 0.0f) {
        mLoudCorrectionDb.store(0.0f, std::memory_order_relaxed);
        return false;
    }

    if (target > mLoudAttDb + kLoudnessAttStepDb) {
        mLoudAttDb += kLoudnessAttStepDb;
    } else {
        mLoudAttDb = target;
    }

    if (mLoudAttDb == 0.0f) {
        if (++mLoudUnityBlocks > kUnityBlocksBeforeBypass) {
            for (int ch = 0; ch < 2; ++ch) {
                mLoudState[ch][0].reset();
                mLoudState[ch][1].reset();
            }
            mLoudRunning = false;
            mLoudCoeffAttDb = -1.0f;
            mLoudUnityBlocks = 0;
            mLoudCorrectionDb.store(0.0f, std::memory_order_relaxed);
            return false;
        }
    } else {
        mLoudUnityBlocks = 0;
    }

    if (mLoudAttDb != mLoudCoeffAttDb) {
        computeShelf(mLoudLow, false, kLoudnessLowHz, kLoudnessLowSlope,
                     kLoudnessLowDbPerDb * mLoudAttDb, sampleRate);
        computeShelf(mLoudHigh, true, kLoudnessHighHz, kLoudnessHighSlope,
                     kLoudnessHighDbPerDb * mLoudAttDb, sampleRate);
        mLoudCoeffAttDb = mLoudAttDb;
    }
    mLoudRunning = true;
    mLoudCorrectionDb.store(mLoudAttDb, std::memory_order_relaxed);
    return true;
}

void AudioDsp::process(int16_t *pcm, int32_t numFrames, float clientGain) {
    if (!pcm || numFrames <= 0) return;

    // Non-blocking config swap
    const uint32_t pendingGen = mPendingGen.load(std::memory_order_acquire);
    if (pendingGen != mAppliedGen) {
        std::unique_lock<std::mutex> lk(mLock, std::try_to_lock);
        if (lk.owns_lock()) {
            const bool layoutChanged =
                (mActivePlan.cfg.xoverEnabled != mPendingPlan.cfg.xoverEnabled) ||
                (mActivePlan.cfg.xoverTweeterRight != mPendingPlan.cfg.xoverTweeterRight) ||
                (mActivePlan.cfg.xoverSlopeDb != mPendingPlan.cfg.xoverSlopeDb);
            mActivePlan = mPendingPlan;
            mAppliedGen = pendingGen;
            if (layoutChanged) {
                for (int ch = 0; ch < 2; ++ch) {
                    for (int s = 0; s < XOVER_MAX_SECTIONS; ++s) mXoverState[ch][s].reset();
                }
            }
        }
    }

    if (mResetRequested.exchange(false, std::memory_order_acquire)) {
        for (int ch = 0; ch < 2; ++ch) {
            for (int i = 0; i < DSP_MAX_FILTERS; ++i) mEqState[ch][i].reset();
            for (int s = 0; s < XOVER_MAX_SECTIONS; ++s) mXoverState[ch][s].reset();
            memset(mDelayLine[ch], 0, sizeof(mDelayLine[ch]));
            mLoudState[ch][0].reset();
            mLoudState[ch][1].reset();
        }
        mDelayPos = 0;
        mLoudCoeffAttDb = -1.0f;
    }

    const Plan &p = mActivePlan;
    const DspConfig &cfg = p.cfg;

    // Fast path: bit-exact passthrough (only apply sender gain if < 1.0)
    if (p.bypass && !mLoudRunning) {
        mLoudCorrectionDb.store(0.0f, std::memory_order_relaxed);
        if (clientGain < 1.0f) {
            const size_t n = static_cast<size_t>(numFrames) * mChannels;
            for (size_t i = 0; i < n; ++i) {
                pcm[i] = static_cast<int16_t>(pcm[i] * clientGain);
            }
        }
        return;
    }

    const int sr = p.sampleRate > 0 ? p.sampleRate : 44100;
    const bool doLoudness = prepareLoudness(cfg, clientGain, sr);
    const bool stereoOut = (mChannels >= 2);
    const bool hasDelay = (p.delayFrames[0] > 0 || p.delayFrames[1] > 0);
    const bool invertL = cfg.invertLeft;
    const bool invertR = cfg.invertRight;
    const bool muteL = cfg.muteLeft;
    const bool muteR = cfg.muteRight;
    const uint8_t chMode = cfg.xoverEnabled && cfg.channelMode == DSP_CH_STEREO
        ? DSP_CH_MONO : cfg.channelMode;

    for (int32_t i = 0; i < numFrames; ++i) {
        float l = static_cast<float>(pcm[i * mChannels]) * (1.0f / 32768.0f);
        float r = stereoOut ? static_cast<float>(pcm[i * mChannels + 1]) * (1.0f / 32768.0f) : l;

        // 1. Source channel routing
        switch (chMode) {
            case DSP_CH_MONO: {
                const float m = (l + r) * 0.5f;
                l = m;
                r = m;
                break;
            }
            case DSP_CH_LEFT:
                r = l;
                break;
            case DSP_CH_RIGHT:
                l = r;
                break;
            case DSP_CH_STEREO:
            default:
                break;
        }

        // 2. Preamp & Parametric EQ
        if (p.preampGain != 1.0f) {
            l *= p.preampGain;
            r *= p.preampGain;
        }
        if (p.activeEq > 0) {
            for (int f = 0; f < p.activeEq; ++f) {
                l = runBiquadTdf2(l, p.eqCoeff[f], mEqState[0][f]);
                r = runBiquadTdf2(r, p.eqCoeff[f], mEqState[1][f]);
            }
        }

        // 3. Bi-amp Linkwitz-Riley crossover
        if (p.xoverSections > 0) {
            const int twCh = cfg.xoverTweeterRight ? 1 : 0;
            const int wfCh = 1 - twCh;
            float tw = (twCh == 0) ? l : r;
            float wf = (wfCh == 0) ? l : r;
            for (int s = 0; s < p.xoverSections; ++s) {
                tw = runBiquadTdf2(tw, p.xoverHp[s], mXoverState[twCh][s]);
                wf = runBiquadTdf2(wf, p.xoverLp[s], mXoverState[wfCh][s]);
            }
            if (twCh == 0) {
                l = tw;
                r = wf;
            } else {
                l = wf;
                r = tw;
            }
        }

        // 4. Polarity invert
        if (invertL) l = -l;
        if (invertR) r = -r;

        // 5. Delay lines (driver time alignment)
        if (hasDelay) {
            mDelayLine[0][mDelayPos] = l;
            mDelayLine[1][mDelayPos] = r;
            l = mDelayLine[0][(mDelayPos - p.delayFrames[0]) & DELAY_MASK];
            r = mDelayLine[1][(mDelayPos - p.delayFrames[1]) & DELAY_MASK];
            mDelayPos = (mDelayPos + 1) & DELAY_MASK;
        }

        // 6. Client volume gain
        if (clientGain < 1.0f) {
            l *= clientGain;
            r *= clientGain;
        }

        // 7. ISO 226 Loudness compensation (runs right after volume)
        if (doLoudness) {
            l = runBiquadDf1(runBiquadDf1(l, mLoudLow, mLoudState[0][0]), mLoudHigh, mLoudState[0][1]);
            r = runBiquadDf1(runBiquadDf1(r, mLoudLow, mLoudState[1][0]), mLoudHigh, mLoudState[1][1]);
        }

        // 8. Per-channel mute
        if (muteL) l = 0.0f;
        if (muteR) r = 0.0f;

        pcm[i * mChannels] = floatToInt16(l);
        if (stereoOut) {
            pcm[i * mChannels + 1] = floatToInt16(r);
        }
    }

    // Flush denormals once per block
    if (p.activeEq > 0) {
        for (int ch = 0; ch < 2; ++ch) {
            for (int f = 0; f < p.activeEq; ++f) {
                if (fabsf(mEqState[ch][f].z1) < 1e-20f) mEqState[ch][f].z1 = 0.0f;
                if (fabsf(mEqState[ch][f].z2) < 1e-20f) mEqState[ch][f].z2 = 0.0f;
            }
        }
    }
    if (doLoudness) {
        for (int ch = 0; ch < 2; ++ch) {
            for (int s = 0; s < 2; ++s) {
                auto &st = mLoudState[ch][s];
                if (fabsf(st.x1) < 1e-20f) st.x1 = 0.0f;
                if (fabsf(st.x2) < 1e-20f) st.x2 = 0.0f;
                if (fabsf(st.y1) < 1e-20f) st.y1 = 0.0f;
                if (fabsf(st.y2) < 1e-20f) st.y2 = 0.0f;
            }
        }
    }
}
