package io.github.jqssun.airplay.service

import android.content.SharedPreferences
import io.github.jqssun.airplay.Prefs
import io.github.jqssun.airplay.get
import io.github.jqssun.airplay.observe
import io.github.jqssun.airplay.renderer.AudioConfig
import io.github.jqssun.airplay.renderer.AudioDspConfig
import kotlinx.coroutines.flow.Flow

fun readAudioConfig(p: SharedPreferences) = AudioConfig(
    cushionMs = if (p[Prefs.AUDIO_AUTO_BUFFER]) 0 else p[Prefs.AUDIO_CUSHION_MS],
    percentilePct = Prefs.ADAPTIVE_PERCENTILES[p[Prefs.AUDIO_ADAPTIVE_STEP]],
    oboeBufferFrames = p[Prefs.OBOE_BUFFER_FRAMES],
    forceSwAlac = p[Prefs.FORCE_SW_ALAC],
    forceSwAac = p[Prefs.FORCE_SW_AAC],
    realtimePriority = p[Prefs.KEY_PRIORITY],
    lowLatency = p[Prefs.LOW_LATENCY],
    benchmarkLog = p[Prefs.BENCHMARK_LOG],
)

fun readAudioDspConfig(p: SharedPreferences) = AudioDspConfig(
    channelMode = when (p[Prefs.AUDIO_CHANNEL_MODE]) {
        Prefs.CH_MONO -> 1
        Prefs.CH_LEFT -> 2
        Prefs.CH_RIGHT -> 3
        else -> 0
    },
    muteLeft = p[Prefs.AUDIO_MUTE_LEFT],
    muteRight = p[Prefs.AUDIO_MUTE_RIGHT],
    invertLeft = p[Prefs.AUDIO_INVERT_LEFT],
    invertRight = p[Prefs.AUDIO_INVERT_RIGHT],
    delayLeftUs = p[Prefs.AUDIO_DELAY_LEFT_US],
    delayRightUs = p[Prefs.AUDIO_DELAY_RIGHT_US],
    loudnessEnabled = p[Prefs.AUDIO_LOUDNESS_ENABLED],
    loudnessRefDb = p[Prefs.AUDIO_LOUDNESS_REF_DB],
    eqEnabled = p[Prefs.AUDIO_EQ_ENABLED],
    eqPreampDb = p[Prefs.AUDIO_EQ_PREAMP_DB],
    eqBands = p[Prefs.AUDIO_EQ_BANDS],
    xoverEnabled = p[Prefs.AUDIO_XOVER_ENABLED],
    xoverHz = p[Prefs.AUDIO_XOVER_HZ],
    xoverSlopeDb = p[Prefs.AUDIO_XOVER_SLOPE_DB].let { if (it in setOf(12, 24, 48)) it else 24 },
    xoverTweeterRight = p[Prefs.AUDIO_XOVER_TWEETER] != Prefs.CH_LEFT,
)

fun SharedPreferences.audioConfigFlow(): Flow<AudioConfig> = observe(::readAudioConfig)

fun SharedPreferences.audioDspConfigFlow(): Flow<AudioDspConfig> = observe(::readAudioDspConfig)
