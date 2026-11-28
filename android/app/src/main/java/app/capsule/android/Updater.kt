package app.capsule.android

import android.content.Context
import android.content.Intent
import android.net.Uri
import androidx.compose.runtime.mutableStateOf
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL

/**
 * Automatic updates: at each start of the library, the newest build's description (latest.json on the "android"
 * release, written by the build) is read; a newer one is offered and its APK opened in the browser, which downloads
 * it for Android's installer. The games, saves and bank stay: it's the same app, updated.
 */
object Updater {
    private const val LATEST = "https://github.com/louislovni/capsule/releases/download/android/latest.json"

    data class Release(val code: Int, val name: String, val url: String, val notes: String)

    sealed class Step {
        object Idle : Step()
        data class Available(val release: Release) : Step()
        data class Downloading(val release: Release, val progress: Float) : Step()
        object Installing : Step()
        data class Failed(val message: String) : Step()
    }

    val step = mutableStateOf<Step>(Step.Idle)
    @Volatile private var checked = 0L

    private fun prefs(context: Context) = context.getSharedPreferences("capsule", Context.MODE_PRIVATE)

    /** Reads latest.json (at most every 30 minutes); a newer build than this one (and not one the player put off). */
    fun check(context: Context, force: Boolean = false) {
        if (!force && System.currentTimeMillis() - checked < 30 * 60_000) return
        if (step.value is Step.Downloading || step.value is Step.Installing) return
        checked = System.currentTimeMillis()
        val app = context.applicationContext
        Thread {
            val release = runCatching { fetch() }.getOrNull()
            if (release == null) {
                if (force) step.value = Step.Failed("Impossible de vérifier les mises à jour (pas de connexion ?).")
                return@Thread
            }
            if (release.code <= BuildConfig.VERSION_CODE) {
                if (force) step.value = Step.Failed("Capsule est à jour (version ${BuildConfig.VERSION_NAME}).")
                return@Thread
            }
            if (!force && prefs(app).getInt("skippedUpdate", 0) == release.code) return@Thread
            step.value = Step.Available(release)
        }.start()
    }

    private fun fetch(): Release {
        val conn = (URL(LATEST).openConnection() as HttpURLConnection).apply {
            connectTimeout = 8000
            readTimeout = 8000
            useCaches = false
        }
        try {
            if (conn.responseCode != 200) throw IllegalStateException("serveur ${conn.responseCode}")
            val j = JSONObject(conn.inputStream.bufferedReader().readText())
            return Release(j.getInt("versionCode"), j.getString("versionName"), j.getString("url"), j.optString("notes"))
        } finally {
            conn.disconnect()
        }
    }

    /** "Plus tard": not offered again until a newer one. */
    fun skip(context: Context, release: Release) {
        prefs(context).edit().putInt("skippedUpdate", release.code).apply()
        step.value = Step.Idle
    }

    fun dismiss() {
        step.value = Step.Idle
    }

    /** The new APK, opened in the browser: it downloads it and Android's installer opens it (Capsule itself asks
     * for no right to install apps, which Play Protect takes for a sign of a dangerous app). */
    fun install(context: Context, release: Release) {
        step.value = Step.Idle
        context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(release.url)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }
}
