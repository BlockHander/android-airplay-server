package io.github.jqssun.airplay.audio

import kotlin.math.roundToInt

/**
 * Parametric EQ filter model matching native audio_dsp.h.
 * Serialized compactly as "type:freq:gain:q:enabled;..." so it fits cleanly
 * in SharedPreferences and ADB SettingsReceiver broadcasts.
 */
data class EqFilter(
    val type: String = "PK",
    val frequencyHz: Float = 1000f,
    val gainDb: Float = 0f,
    val q: Float = 1.0f,
    val enabled: Boolean = true,
)

data class EqPreset(
    val name: String,
    val filters: List<EqFilter>,
)

object EqConfig {
    const val MAX_FILTERS = 24
    val VALID_TYPES = setOf("PK", "LP", "HP", "BP", "NOTCH", "LS", "HS", "PK_REW")

    val PRESETS: List<EqPreset> = listOf(
        EqPreset(
            name = "Flat",
            filters = emptyList(),
        ),
        EqPreset(
            name = "Bass Boost",
            filters = listOf(
                EqFilter(type = "LS", frequencyHz = 80f, gainDb = 4.5f, q = 0.71f),
                EqFilter(type = "PK", frequencyHz = 180f, gainDb = 1.5f, q = 1.0f),
            ),
        ),
        EqPreset(
            name = "Warm",
            filters = listOf(
                EqFilter(type = "LS", frequencyHz = 120f, gainDb = 2.5f, q = 0.7f),
                EqFilter(type = "PK", frequencyHz = 3000f, gainDb = -1.5f, q = 1.2f),
                EqFilter(type = "HS", frequencyHz = 8000f, gainDb = -1.0f, q = 0.71f),
            ),
        ),
        EqPreset(
            name = "Vocal",
            filters = listOf(
                EqFilter(type = "HP", frequencyHz = 80f, gainDb = 0f, q = 0.71f),
                EqFilter(type = "PK", frequencyHz = 250f, gainDb = -2.0f, q = 1.2f),
                EqFilter(type = "PK", frequencyHz = 2500f, gainDb = 3.0f, q = 1.0f),
                EqFilter(type = "HS", frequencyHz = 10000f, gainDb = 1.5f, q = 0.71f),
            ),
        ),
    )

    fun summary(filters: List<EqFilter>): String {
        if (filters.isEmpty()) return "No filters"
        val active = filters.count { it.enabled }
        val unit = if (filters.size == 1) "band" else "bands"
        return "$active active / ${filters.size} $unit"
    }

    fun serialize(filters: List<EqFilter>): String =
        filters.take(MAX_FILTERS).joinToString(";") { f ->
            val type = if (f.type.uppercase() in VALID_TYPES) f.type.uppercase() else "PK"
            val freq = f.frequencyHz.coerceIn(10f, 20000f)
            val gain = f.gainDb.coerceIn(-24f, 24f)
            val q = f.q.coerceIn(0.05f, 50f)
            val en = if (f.enabled) 1 else 0
            "$type:${fmt(freq)}:${fmt(gain)}:${fmt(q)}:$en"
        }

    fun parse(serialized: String): List<EqFilter> {
        if (serialized.isBlank()) return emptyList()
        return serialized.split(';')
            .mapNotNull { entry ->
                val parts = entry.trim().split(':')
                if (parts.size < 4) return@mapNotNull null
                val type = parts[0].uppercase().takeIf { it in VALID_TYPES } ?: return@mapNotNull null
                val freq = parts[1].toFloatOrNull()?.takeIf { it.isFinite() } ?: return@mapNotNull null
                val gain = parts[2].toFloatOrNull()?.takeIf { it.isFinite() } ?: return@mapNotNull null
                val q = parts[3].toFloatOrNull()?.takeIf { it.isFinite() } ?: return@mapNotNull null
                val en = parts.getOrNull(4)?.toIntOrNull()?.let { it != 0 } ?: true
                EqFilter(
                    type = type,
                    frequencyHz = freq.coerceIn(10f, 20000f),
                    gainDb = gain.coerceIn(-24f, 24f),
                    q = q.coerceIn(0.05f, 50f),
                    enabled = en,
                )
            }
            .take(MAX_FILTERS)
    }

    /**
     * Parse REW (Room EQ Wizard) "Generic" exported filter text.
     * Example line:
     *   Filter  1: ON  PK  Fc  63.0 Hz  Gain  -3.5 dB  Q  2.10
     * Active peaking (PK) filters are imported with the PK_REW Q convention.
     */
    fun parseRewText(text: String): List<EqFilter> {
        val lineRegex = Regex(
            """Filter\s+\d+\s*:\s*(ON|OFF)\s+(PK|LS|HS|LP|HP|NO|NOTCH|BP)\s+Fc\s+([\d.+-]+)\s*Hz(?:\s+Gain\s+([\d.+-]+)\s*dB)?(?:\s+Q\s+([\d.+-]+))?""",
            RegexOption.IGNORE_CASE,
        )
        return text.lineSequence()
            .mapNotNull { line ->
                val m = lineRegex.find(line) ?: return@mapNotNull null
                val enabled = m.groupValues[1].equals("ON", ignoreCase = true)
                if (!enabled) return@mapNotNull null
                val rawType = m.groupValues[2].uppercase()
                val type = when (rawType) {
                    "PK" -> "PK_REW"
                    "NO" -> "NOTCH"
                    else -> rawType
                }
                val freq = m.groupValues[3].toFloatOrNull()?.takeIf { it.isFinite() } ?: return@mapNotNull null
                val gain = m.groupValues[4].takeIf { it.isNotEmpty() }?.toFloatOrNull()?.takeIf { it.isFinite() } ?: 0f
                val q = m.groupValues[5].takeIf { it.isNotEmpty() }?.toFloatOrNull()?.takeIf { it.isFinite() } ?: 0.707f
                EqFilter(
                    type = type,
                    frequencyHz = freq.coerceIn(10f, 20000f),
                    gainDb = gain.coerceIn(-24f, 24f),
                    q = q.coerceIn(0.05f, 50f),
                    enabled = true,
                )
            }
            .take(MAX_FILTERS)
            .toList()
    }

    private fun fmt(v: Float): String {
        val r = (v * 100f).roundToInt() / 100f
        return if (r == r.toInt().toFloat()) r.toInt().toString() else r.toString()
    }
}
