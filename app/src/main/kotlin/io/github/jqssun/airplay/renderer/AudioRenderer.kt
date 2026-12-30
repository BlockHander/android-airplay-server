package io.github.jqssun.airplay.renderer

import io.github.jqssun.airplay.bridge.NativeBridge
import io.github.jqssun.airplay.viewmodel.AudioDebug

// wrapper around native audio engine
class AudioRenderer {

    @Volatile var config = AudioConfig(); private set
    @Volatile var dspConfig = AudioDspConfig(); private set

    @Volatile var codecLabel = ""; private set
    @Volatile var clientGain = 1f; private set

    private var serverHandle = 0L

    @Synchronized
    fun attachEngine(server: Long) {
        serverHandle = server
        pushConfig()
        pushDspConfig()
        NativeBridge.nativeServerAudioSetClientGain(serverHandle, clientGain)
    }

    @Synchronized
    fun detachEngine() {
        serverHandle = 0L
        codecLabel = ""
    }

    // open playout (first onAudioFormat, or resume after pause); idempotent natively
    @Synchronized
    fun start() {
        if (serverHandle == 0L) return
        NativeBridge.nativeServerAudioStart(serverHandle)
    }

    // releases oboe stream + audio device while idle; engine stays alive, freed on server destroy
    @Synchronized
    fun stop() {
        if (serverHandle == 0L) return
        NativeBridge.nativeServerAudioStop(serverHandle)
        codecLabel = ""
    }

    @Synchronized
    fun setClientGain(gain: Float) {
        clientGain = gain
        if (serverHandle != 0L) NativeBridge.nativeServerAudioSetClientGain(serverHandle, gain)
    }

    @Synchronized
    fun updateConfig(newConfig: AudioConfig) {
        config = newConfig
        pushConfig()
    }

    @Synchronized
    fun updateDspConfig(newConfig: AudioDspConfig) {
        dspConfig = newConfig
        pushDspConfig()
    }

    private fun pushConfig() {
        if (serverHandle == 0L) return
        NativeBridge.nativeServerAudioConfigure(
            serverHandle, config.cushionMs, config.percentilePct, config.oboeBufferFrames,
            config.forceSwAlac, config.forceSwAac, config.realtimePriority, config.lowLatency,
            config.benchmarkLog)
    }

    private fun pushDspConfig() {
        if (serverHandle == 0L) return
        val d = dspConfig
        NativeBridge.nativeServerAudioConfigureDsp(
            serverHandle, d.channelMode,
            d.muteLeft, d.muteRight, d.invertLeft, d.invertRight,
            d.delayLeftUs, d.delayRightUs,
            d.loudnessEnabled, d.loudnessRefDb,
            d.eqEnabled, d.eqPreampDb, d.eqBands,
            d.xoverEnabled, d.xoverHz, d.xoverSlopeDb, d.xoverTweeterRight
        )
    }

    private val debugBuf = java.nio.ByteBuffer.allocateDirect(DEBUG_BUF_BYTES)
        .order(java.nio.ByteOrder.LITTLE_ENDIAN)

    // field order/width must mirror native packed AudioDebugData exactly
    @Synchronized
    fun audioDebug(): AudioDebug? {
        if (serverHandle == 0L) return null
        if (!NativeBridge.nativeServerAudioDebug(serverHandle, debugBuf)) return null
        val buf = debugBuf
        buf.rewind()
        val backlogMs = buf.short.toInt() and 0xFFFF
        val tunedCushionMs = buf.short.toInt() and 0xFFFF
        val trims = buf.int
        val drops = buf.int
        val silences = buf.int
        val underruns = buf.int
        val meanUs = buf.int
        val maxUs = buf.int
        val held = buf.short.toInt() and 0xFFFF
        val xrun = buf.int
        val decodeErrors = buf.int
        return AudioDebug(backlogMs, tunedCushionMs, trims, drops, silences, underruns, xrun,
                          meanUs, maxUs, held, decodeErrors)
    }

    @Synchronized
    fun setFormat(ct: Int, spf: Int) {
        codecLabel = when (ct) {
            CT_ALAC -> "ALAC"; CT_AAC_LC -> "AAC-LC"; CT_AAC_ELD -> "AAC-ELD"; else -> "?"
        }
        if (serverHandle != 0L) NativeBridge.nativeServerAudioFormat(serverHandle, ct, spf)
    }

    @Synchronized
    fun sampleRate(): Int {
        if (serverHandle == 0L) return 44100
        return NativeBridge.nativeServerAudioGetSampleRate(serverHandle).takeIf { it > 0 } ?: 44100
    }

    @Synchronized
    fun loudnessCorrectionDb(): Float {
        if (serverHandle == 0L) return 0f
        return NativeBridge.nativeServerAudioGetLoudnessCorrectionDb(serverHandle)
    }

    @Synchronized
    fun setSampleRate(sampleRate: Int): Boolean {
        if (serverHandle == 0L) return false
        return NativeBridge.nativeServerAudioSetSampleRate(serverHandle, sampleRate)
    }

    fun dspSummary(): String {
        val d = dspConfig
        val parts = mutableListOf<String>()
        when (d.channelMode) {
            1 -> parts += "Mono"
            2 -> parts += "L→LR"
            3 -> parts += "R→LR"
        }
        if (d.eqEnabled) parts += "EQ"
        if (d.loudnessEnabled) {
            val corr = loudnessCorrectionDb()
            parts += if (corr >= 0.1f) "Loud +${"%.1f".format(java.util.Locale.US, corr)}dB" else "Loud"
        }
        if (d.xoverEnabled) parts += "XO ${d.xoverHz}Hz"
        if (d.muteLeft || d.muteRight) parts += "Mute"
        if (d.invertLeft || d.invertRight) parts += "Inv"
        if (d.delayLeftUs > 0 || d.delayRightUs > 0) parts += "Delay"
        return parts.joinToString(" · ")
    }

    companion object {
        // must be >= native sizeof(AudioDebugData) (38 B)
        private const val DEBUG_BUF_BYTES = 64
        const val CT_ALAC = 2
        const val CT_AAC_LC = 4
        const val CT_AAC_ELD = 8
    }
}
