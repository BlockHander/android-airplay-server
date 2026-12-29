package io.github.jqssun.airplay.renderer

/**
 * mirrors native AudioConfig struct; defaults must match preference defaults so a
 * freshly-constructed AudioRenderer is sane
 */
data class AudioConfig(
    val cushionMs: Int = 0,           // 0 = adaptive tuner, otherwise fixed cushion ms
    val percentilePct: Int = 95,
    val oboeBufferFrames: Int = 0,    // 0 = auto (two bursts)
    val forceSwAlac: Boolean = false,
    val forceSwAac: Boolean = false,
    val realtimePriority: Boolean = true,
    val lowLatency: Boolean = true,
    val benchmarkLog: Boolean = false,
)

data class AudioDspConfig(
    val channelMode: Int = 0,          // 0=stereo, 1=mono, 2=left, 3=right
    val muteLeft: Boolean = false,
    val muteRight: Boolean = false,
    val invertLeft: Boolean = false,
    val invertRight: Boolean = false,
    val delayLeftUs: Int = 0,          // 0..2000 us (0..2.0 ms)
    val delayRightUs: Int = 0,         // 0..2000 us (0..2.0 ms)
    val loudnessEnabled: Boolean = false,
    val loudnessRefDb: Int = 0,        // 0..20 dB
    val eqEnabled: Boolean = false,
    val eqPreampDb: Int = 0,           // -24..0 dB
    val eqBands: String = "",
    val xoverEnabled: Boolean = false,
    val xoverHz: Int = 2500,           // 800..8000 Hz
    val xoverSlopeDb: Int = 24,        // 12, 24, or 48
    val xoverTweeterRight: Boolean = true,
)
