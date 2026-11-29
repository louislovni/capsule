package app.capsule.android

import okhttp3.MediaType.Companion.toMediaType
import okhttp3.RequestBody.Companion.toRequestBody
import org.json.JSONObject

/**
 * Capsule's co-op relay (relay/ in the repository, a Cloudflare Worker), as on iPhone (App/Coop/Relay.swift): players far
 * apart reach each other's device through it, and a 6-character code stands for a device's key while pairing. It only
 * moves bytes; the link inside is end-to-end encrypted.
 */
object Relay {
    /** Where it runs; "" in a build without one (then co-op is Wi-Fi only). */
    const val BASE = "https://capsule-relay.louislovni-capsule.workers.dev"
    /** Core/coop's COOP_FAMILY_RELAY: a dial at the 16 bytes of a box. */
    const val FAMILY = 9

    fun url(path: String): String = BASE.trimEnd('/').replaceFirst("http", "ws") + "/" + path

    /** A code for [key], or null when the relay can't be reached. Off the main thread. */
    fun makeCode(http: okhttp3.OkHttpClient, key: String): String? = runCatching {
        val body = JSONObject().put("key", key).toString().toRequestBody("application/json".toMediaType())
        http.newCall(okhttp3.Request.Builder().url(BASE.trimEnd('/') + "/code").post(body).build()).execute().use { r ->
            if (!r.isSuccessful) null else JSONObject(r.body!!.string()).getString("code")
        }
    }.getOrNull()

    /** The key the code stands for; "" for an unknown or expired code, null when the relay can't be reached. */
    fun key(http: okhttp3.OkHttpClient, code: String): String? = runCatching {
        val clean = code.uppercase().filter { it.isLetterOrDigit() }
        if (clean.isEmpty()) return@runCatching ""
        http.newCall(okhttp3.Request.Builder().url(BASE.trimEnd('/') + "/code/" + clean).build()).execute().use { r ->
            when {
                r.code == 404 -> ""
                !r.isSuccessful -> null
                else -> JSONObject(r.body!!.string()).getString("key").takeIf { it.length == 64 }
            }
        }
    }.getOrNull()
}
