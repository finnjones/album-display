package com.albumdisplay.app.phonelink

import android.content.BroadcastReceiver
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.service.notification.NotificationListenerService
import androidx.core.app.NotificationManagerCompat
import com.albumdisplay.app.AlbumApp
import com.albumdisplay.app.data.DeviceStore
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch

/**
 * Android sometimes drops a notification listener (memory pressure, app update) and does not bring it back, which
 * leaves the display without news. This asks for it back, quietly: no settings screen, no notification, no new
 * permission.
 */
object ListenerReconnect {
    /** Set by [PhoneLinkService]: true from onListenerConnected until it is disconnected or destroyed. */
    @Volatile var connected: Boolean = false

    fun wanted(switchOn: Boolean, accessGranted: Boolean, connected: Boolean): Boolean =
        switchOn && accessGranted && !connected

    /** Asks Android to rebind the listener when [wanted]. Never throws. */
    suspend fun check(context: Context, store: DeviceStore) {
        try {
            val granted = NotificationManagerCompat.getEnabledListenerPackages(context).contains(context.packageName)
            if (!wanted(store.phoneLinkOn.first(), granted, connected)) return
            NotificationListenerService.requestRebind(ComponentName(context, PhoneLinkService::class.java))
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            // Nothing to do: the next check (start of the app, next disconnect) asks again.
        }
    }
}

/** After an app update Android stops the listener; this asks for it back. */
class AppUpdatedReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        if (intent.action != Intent.ACTION_MY_PACKAGE_REPLACED) return
        val app = context.applicationContext as AlbumApp
        val pending = goAsync()
        app.scope.launch {
            try {
                ListenerReconnect.check(app, app.graph.store)
            } finally {
                pending.finish()
            }
        }
    }
}
