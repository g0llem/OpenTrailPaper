package com.raemond.opentrailpaper.ble

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.util.Log
import androidx.core.content.ContextCompat
import com.raemond.opentrailpaper.OpenTrailPaperApp
import com.raemond.opentrailpaper.R
import com.raemond.opentrailpaper.ui.MainActivity

/**
 * Fietsdisplay: keeps the app alive while the head unit is in use.
 *
 * The chime and the spoken cues come from this app with the phone in a pocket,
 * screen off. Without a foreground service Android freezes or kills it after a
 * few minutes, the link drops and nothing brings it back (ride of 2026-12-22:
 * silent for 46 minutes). Started once the device is connected with the app on
 * screen; survives short drops, so BleManager's autoConnect can restore the
 * link; stops itself after [IDLE_STOP_MS] without one, or from its notification.
 */
class LinkKeepAliveService : Service() {
    private val main = Handler(Looper.getMainLooper())
    private var lastConnected = System.currentTimeMillis()
    private var shown: Boolean? = null

    private val check = object : Runnable {
        override fun run() {
            val connected = OpenTrailPaperApp.instance.ble.state == BleManager.ConnState.CONNECTED
            val now = System.currentTimeMillis()
            if (connected) lastConnected = now
            if (now - lastConnected > IDLE_STOP_MS) { stopSelf(); return }
            if (connected != shown) {
                shown = connected
                getSystemService(NotificationManager::class.java).notify(ID, notification(connected))
            }
            main.postDelayed(this, 5_000)
        }
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        try {
            val n = notification(OpenTrailPaperApp.instance.ble.state == BleManager.ConnState.CONNECTED)
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                startForeground(ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE)
            } else {
                startForeground(ID, n)
            }
        } catch (e: Exception) {
            Log.w("KeepAlive", "startForeground refused", e)
            stopSelf()
            return START_NOT_STICKY
        }
        if (intent?.action == ACTION_STOP) { stopSelf(); return START_NOT_STICKY }
        // Restarted by Android after a kill (intent == null): get the link back.
        OpenTrailPaperApp.instance.ble.refreshPermissions()
        main.removeCallbacks(check)
        main.post(check)
        return START_STICKY
    }

    override fun onDestroy() {
        main.removeCallbacks(check)
        super.onDestroy()
    }

    private fun notification(connected: Boolean): Notification {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            getSystemService(NotificationManager::class.java).createNotificationChannel(
                NotificationChannel(CHANNEL, "Verbinding met het fietsdisplay", NotificationManager.IMPORTANCE_LOW),
            )
        }
        val flags = PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT
        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), flags)
        val stop = PendingIntent.getService(
            this, 1, Intent(this, LinkKeepAliveService::class.java).setAction(ACTION_STOP), flags,
        )
        return NotificationBuilder(this)
            .setContentTitle(if (connected) "Fietsdisplay verbonden" else "Fietsdisplay: verbinding zoeken…")
            .setContentText("Gong en gesproken aanwijzingen staan klaar")
            .setSmallIcon(R.drawable.ic_launcher_monochrome)
            .setContentIntent(open)
            .setOngoing(true)
            .addAction(Notification.Action.Builder(null, "Stoppen", stop).build())
            .build()
    }

    @Suppress("DEPRECATION")
    private fun NotificationBuilder(c: Context): Notification.Builder =
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) Notification.Builder(c, CHANNEL)
        else Notification.Builder(c)

    companion object {
        private const val ID = 44            // 42 = ride, 43 = transfers
        private const val CHANNEL = "fietsdisplay-link"
        private const val ACTION_STOP = "stop"
        private const val IDLE_STOP_MS = 60 * 60 * 1000L

        /** Safe to call any time; Android refuses it from the background. */
        fun start(context: Context) {
            runCatching {
                ContextCompat.startForegroundService(context, Intent(context, LinkKeepAliveService::class.java))
            }.onFailure { Log.w("KeepAlive", "not started", it) }
        }
    }
}
