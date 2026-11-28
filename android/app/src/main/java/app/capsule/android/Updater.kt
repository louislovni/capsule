package app.capsule.android

import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInstaller
import android.net.Uri
import android.os.Build
import android.provider.Settings
import androidx.compose.runtime.mutableStateOf
import org.json.JSONObject
import java.io.File
import java.net.HttpURLConnection
import java.net.URL

/**
 * Automatic updates: at each start of the library, the newest build's description (latest.json on the "android"
 * release, written by the build) is read; a newer one is offered, downloaded and handed to Android's installer
 * (PackageInstaller), which asks the player to confirm - Android always does for an app not from a store, except
 * from Android 12 on, once Capsule installed itself. The games, saves and bank stay: it's the same app, updated.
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

    /** Android lets an app install others only once the player allows it (Settings > install unknown apps). */
    fun canInstall(context: Context) = context.packageManager.canRequestPackageInstalls()

    fun openInstallSettings(context: Context) {
        context.startActivity(Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + context.packageName))
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }

    /** Downloads the APK (into the cache) and hands it to Android's installer. */
    fun install(context: Context, release: Release) {
        val app = context.applicationContext
        step.value = Step.Downloading(release, 0f)
        Thread {
            try {
                val apk = File(app.cacheDir, "update.apk")
                download(release.url, apk) { step.value = Step.Downloading(release, it) }
                step.value = Step.Installing
                val installer = app.packageManager.packageInstaller
                val params = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL).apply {
                    setAppPackageName(app.packageName)
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S)
                        setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED)
                }
                val id = installer.createSession(params)
                installer.openSession(id).use { session ->
                    session.openWrite("capsule.apk", 0, apk.length()).use { out ->
                        apk.inputStream().use { it.copyTo(out) }
                        session.fsync(out)
                    }
                    val intent = Intent(app, InstallResult::class.java)
                    val flags = PendingIntent.FLAG_UPDATE_CURRENT or
                        (if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) PendingIntent.FLAG_MUTABLE else 0)
                    session.commit(PendingIntent.getBroadcast(app, id, intent, flags).intentSender)
                }
            } catch (e: Exception) {
                step.value = Step.Failed("La mise à jour n'a pas pu être téléchargée : ${e.message ?: e}")
            }
        }.start()
    }

    private fun download(url: String, to: File, progress: (Float) -> Unit) {
        var target = URL(url)
        var conn: HttpURLConnection
        var hops = 0
        while (true) {
            conn = (target.openConnection() as HttpURLConnection).apply {
                connectTimeout = 15_000
                readTimeout = 30_000
                instanceFollowRedirects = true
            }
            val code = conn.responseCode
            if (code in 300..399 && hops++ < 5) {
                target = URL(target, conn.getHeaderField("Location"))
                conn.disconnect()
                continue
            }
            if (code != 200) throw IllegalStateException("serveur $code")
            break
        }
        try {
            val total = conn.contentLengthLong.takeIf { it > 0 }
            val tmp = File(to.path + ".part")
            tmp.outputStream().use { out ->
                conn.inputStream.use { input ->
                    val buf = ByteArray(1 shl 16)
                    var done = 0L
                    var last = 0L
                    while (true) {
                        val n = input.read(buf)
                        if (n < 0) break
                        out.write(buf, 0, n)
                        done += n
                        if (total != null && done - last > 256 * 1024) { last = done; progress(done.toFloat() / total) }
                    }
                }
            }
            if (!tmp.renameTo(to)) { tmp.copyTo(to, overwrite = true); tmp.delete() }
        } finally {
            conn.disconnect()
        }
    }

    /** The installer's answer: its confirmation screen to show, or how it ended. */
    class InstallResult : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            when (intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)) {
                PackageInstaller.STATUS_PENDING_USER_ACTION -> {
                    @Suppress("DEPRECATION")
                    val confirm = (if (Build.VERSION.SDK_INT >= 33) intent.getParcelableExtra(Intent.EXTRA_INTENT, Intent::class.java)
                        else intent.getParcelableExtra(Intent.EXTRA_INTENT)) ?: return
                    context.startActivity(confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
                }
                PackageInstaller.STATUS_SUCCESS -> step.value = Step.Idle
                PackageInstaller.STATUS_FAILURE_ABORTED -> step.value = Step.Idle
                else -> step.value = Step.Failed("Android a refusé la mise à jour : " +
                    (intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE) ?: "erreur inconnue"))
            }
        }
    }
}
