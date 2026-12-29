package io.github.jqssun.airplay.homekit

import android.content.Context
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.security.SecureRandom
import java.util.Base64

/**
 * Persistent storage for the AirPlay 2 / HomeKit (HAP) accessory identity and
 * paired controllers (Android counterpart to esp32 NVS in airplay-esp32's
 * ap2_hap_identity_init / ap2_pairings).
 */
class HomeKitPairingStore(context: Context) {

    private val file = File(context.filesDir, FILE_NAME)
    private val lock = Any()

    data class State(
        val identitySeedBase64: String,
        val configNumber: Int,
        val pairingsCount: Int,
    )

    fun loadOrCreate(): State = synchronized(lock) {
        if (file.exists()) {
            runCatching {
                val json = JSONObject(file.readText())
                val seed = json.optString("identity_seed", "")
                if (seed.isNotBlank()) {
                    return State(
                        identitySeedBase64 = seed,
                        configNumber = json.optInt("config_number", 1).coerceAtLeast(1),
                        pairingsCount = json.optJSONArray("pairings")?.length() ?: 0,
                    )
                }
            }
        }
        val seedBytes = ByteArray(32).also { SecureRandom().nextBytes(it) }
        val seedB64 = Base64.getEncoder().encodeToString(seedBytes)
        val json = JSONObject()
            .put("identity_seed", seedB64)
            .put("config_number", 1)
            .put("pairings", JSONArray())
        writeAtomic(json)
        State(seedB64, configNumber = 1, pairingsCount = 0)
    }

    /** Clears all stored HomeKit controller pairings while preserving Wi-Fi/audio settings. */
    fun reset(): State = synchronized(lock) {
        val current = runCatching { JSONObject(file.readText()) }.getOrNull()
        val nextCfg = (current?.optInt("config_number", 1) ?: 1) + 1
        val seedBytes = ByteArray(32).also { SecureRandom().nextBytes(it) }
        val seedB64 = Base64.getEncoder().encodeToString(seedBytes)
        val json = JSONObject()
            .put("identity_seed", seedB64)
            .put("config_number", nextCfg)
            .put("pairings", JSONArray())
        writeAtomic(json)
        State(seedB64, configNumber = nextCfg, pairingsCount = 0)
    }

    private fun writeAtomic(json: JSONObject) {
        val tmp = File(file.parentFile, "$FILE_NAME.tmp")
        tmp.writeText(json.toString(2))
        if (!tmp.renameTo(file)) {
            file.writeText(json.toString(2))
            tmp.delete()
        }
    }

    companion object {
        private const val FILE_NAME = "homekit_pairing.json"
        private val PIN_DIGITS = Regex("""^\d{8}$""")

        fun formatSetupCode(raw: String): String {
            val digits = raw.filter { it.isDigit() }
            return if (PIN_DIGITS.matches(digits)) {
                "${digits.substring(0, 3)}-${digits.substring(3, 5)}-${digits.substring(5, 8)}"
            } else {
                "031-45-154"
            }
        }
    }
}
