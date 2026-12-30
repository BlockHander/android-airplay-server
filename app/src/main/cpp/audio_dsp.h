#ifndef AUDIO_DSP_H
#define AUDIO_DSP_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>

/*
 * Real-time stereo audio DSP processor ported from airplay-esp32:
 *   - Channel routing (Stereo / Mono / Left / Right)
 *   - Parametric EQ (up to 24 biquad bands per channel, PK/LP/HP/BP/NOTCH/LS/HS/PK_REW) + preamp
 *   - Optional 2-way Linkwitz-Riley bi-amp crossover (12/24/48 dB/oct, 800..8000 Hz)
 *   - Per-channel driver delay (0..2.0 ms), polarity invert, and mute
 *   - ISO 226 equal-loudness compensation (low shelf 130 Hz, high shelf 10.5 kHz)
 *
 * Designed for lock-free/non-blocking audio callback execution: when all features
 * are at their defaults, process() leaves int16 samples bit-exact with zero overhead.
 */

static constexpr int DSP_MAX_FILTERS = 24;
static constexpr float DSP_XOVER_MIN_HZ = 800.0f;
static constexpr float DSP_XOVER_MAX_HZ = 8000.0f;
static constexpr float DSP_DELAY_MAX_MS = 2.0f;
static constexpr int DSP_LOUDNESS_REF_MAX_DB = 20;
static constexpr float DSP_LOUDNESS_MAX_ATT_DB = 40.0f;

enum DspChannelMode : uint8_t {
    DSP_CH_STEREO = 0,
    DSP_CH_MONO   = 1,
    DSP_CH_LEFT   = 2,
    DSP_CH_RIGHT  = 3,
};

enum DspFilterType : uint8_t {
    DSP_FILTER_PK = 0,
    DSP_FILTER_LP,
    DSP_FILTER_HP,
    DSP_FILTER_BP,
    DSP_FILTER_NOTCH,
    DSP_FILTER_LS,
    DSP_FILTER_HS,
    DSP_FILTER_PK_REW,
    DSP_FILTER_COUNT
};

struct DspFilter {
    bool enabled = false;
    uint8_t type = DSP_FILTER_PK;
    float frequencyHz = 1000.0f;
    float gainDb = 0.0f;
    float q = 1.0f;
};

struct DspConfig {
    uint8_t channelMode = DSP_CH_STEREO;
    bool muteLeft = false;
    bool muteRight = false;
    bool invertLeft = false;
    bool invertRight = false;
    int delayLeftUs = 0;   // 0..2000 us (0..2.0 ms)
    int delayRightUs = 0;  // 0..2000 us (0..2.0 ms)

    bool loudnessEnabled = false;
    int loudnessRefDb = 0; // 0..20 dB

    bool eqEnabled = false;
    int eqPreampDb = 0;    // -24..0 dB
    int eqFilterCount = 0;
    DspFilter eqFilters[DSP_MAX_FILTERS] = {};

    bool xoverEnabled = false;
    int xoverHz = 2500;    // 800..8000 Hz
    int xoverSlopeDb = 24; // 12, 24, or 48
    bool xoverTweeterRight = true;
};

class AudioDsp {
public:
    explicit AudioDsp(int sampleRate, int channels);

    // Thread-safe config update; applied on next audio callback without blocking it.
    void setConfig(const DspConfig &cfg);

    // Thread-safe sample-rate update (44100 or 48000 Hz); rebuilds plan and requests reset.
    void setSampleRate(int sampleRate);

    int sampleRate() const { return mSampleRateAtomic.load(std::memory_order_acquire); }

    // Current ISO 226 loudness attenuation being compensated, in dB (0 when off/at ref).
    float loudnessCorrectionDb() const { return mLoudCorrectionDb.load(std::memory_order_relaxed); }

    // Parse compact serialized EQ bands string ("type:freq:gain:q:enabled;...") into cfg.
    static void parseEqBands(const char *str, DspConfig &cfg);

    // Reset all filter states and delay lines (e.g. after stream restart).
    void reset();

    // Audio callback thread: process interleaved int16 PCM in place with given linear gain (0..1).
    // Returns true if gain was already applied inside DSP; false if caller should apply gain.
    void process(int16_t *pcm, int32_t numFrames, float clientGain);

private:
    static constexpr int XOVER_MAX_SECTIONS = 4;
    static constexpr int DELAY_LEN = 128;  // power of 2 > 2 ms @ 48 kHz (96 frames)
    static constexpr int DELAY_MASK = DELAY_LEN - 1;

    struct BiquadCoeff {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    };

    struct BiquadState {
        float z1 = 0.0f, z2 = 0.0f;
        void reset() { z1 = 0.0f; z2 = 0.0f; }
    };

    struct LoudnessState {
        float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f;
        void reset() { x1 = x2 = y1 = y2 = 0.0f; }
    };

    struct Plan {
        DspConfig cfg;
        int sampleRate = 44100;
        bool bypass = true;
        float preampGain = 1.0f;
        int activeEq = 0;
        BiquadCoeff eqCoeff[DSP_MAX_FILTERS];
        int xoverSections = 0;
        BiquadCoeff xoverHp[XOVER_MAX_SECTIONS];
        BiquadCoeff xoverLp[XOVER_MAX_SECTIONS];
        uint32_t delayFrames[2] = {0, 0};
    };

    Plan buildPlan(const DspConfig &cfg, int sampleRate) const;
    static BiquadCoeff computeFilter(const DspFilter &f, int sampleRate);
    static void computeButterworth(BiquadCoeff &c, bool highpass, float hz, float q, int sampleRate);
    static void computeShelf(BiquadCoeff &c, bool high, float f0, float slope, float gainDb, int sampleRate);
    static inline float runBiquadTdf2(float x, const BiquadCoeff &c, BiquadState &s);
    static inline float runBiquadDf1(float x, const BiquadCoeff &c, LoudnessState &s);
    bool prepareLoudness(const DspConfig &cfg, float clientGain, int sampleRate);

    int mSampleRate;  // guarded by mLock
    std::atomic<int> mSampleRateAtomic;
    const int mChannels;

    // Producer updates mPendingPlan under mLock and bumps mPendingGen.
    // Audio thread try-locks to swap it into mActivePlan.
    std::mutex mLock;
    Plan mPendingPlan;
    std::atomic<uint32_t> mPendingGen{0};
    uint32_t mAppliedGen = 0;
    std::atomic<bool> mResetRequested{false};

    // Audio-thread-only runtime state
    Plan mActivePlan;
    BiquadState mEqState[2][DSP_MAX_FILTERS];
    BiquadState mXoverState[2][XOVER_MAX_SECTIONS];
    float mDelayLine[2][DELAY_LEN] = {};
    uint32_t mDelayPos = 0;

    // ISO 226 loudness state (audio thread only)
    float mLoudAttDb = 0.0f;
    float mLoudCoeffAttDb = -1.0f;
    BiquadCoeff mLoudLow, mLoudHigh;
    LoudnessState mLoudState[2][2]; // [channel][0=low, 1=high]
    bool mLoudRunning = false;
    uint32_t mLoudUnityBlocks = 0;
    std::atomic<float> mLoudCorrectionDb{0.0f};
};

#endif  // AUDIO_DSP_H
