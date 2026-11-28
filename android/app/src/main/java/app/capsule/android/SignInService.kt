package app.capsule.android

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder

/** Keeps Capsule awake (a short foreground service, with its notification) while Google's page is in front: Android
 * freezes an app in the background, and Capsule's local address has to answer when the browser comes back to it. */
class SignInService : Service() {
    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val manager = getSystemService(NotificationManager::class.java)
        manager.createNotificationChannel(NotificationChannel(CHANNEL, "Connexion au compte", NotificationManager.IMPORTANCE_LOW))
        val note = Notification.Builder(this, CHANNEL)
            .setSmallIcon(android.R.drawable.stat_notify_sync)
            .setContentTitle("Connexion à ton compte Capsule…")
            .setContentText("Termine la connexion Google, puis reviens dans Capsule.")
            .setOngoing(true)
            .build()
        runCatching {
            if (Build.VERSION.SDK_INT >= 34) startForeground(1, note, ServiceInfo.FOREGROUND_SERVICE_TYPE_SHORT_SERVICE)
            else startForeground(1, note)
        }.onFailure { stopSelf() }
        return START_NOT_STICKY
    }

    /** Android 14's short services get three minutes. */
    override fun onTimeout(startId: Int) {
        stopSelf()
    }

    companion object {
        private const val CHANNEL = "signin"

        fun start(context: Context) {
            runCatching { context.startForegroundService(Intent(context, SignInService::class.java)) }
        }

        fun stop(context: Context) {
            runCatching { context.stopService(Intent(context, SignInService::class.java)) }
        }
    }
}
