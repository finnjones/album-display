package com.albumdisplay.app.phonelink

import android.content.ComponentName
import android.graphics.Bitmap
import android.media.MediaMetadata
import android.media.session.MediaController
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.os.Handler
import android.os.Looper
import android.service.notification.NotificationListenerService
import com.albumdisplay.app.AlbumApp
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.launch

/**
 * Follows Spotify's media session (the notification-access grant is what lets the app see it) and tells the
 * display when the song or play state changes. The decisions live in [NowPlayingTracker] and [PhoneLinkSender]; this
 * class only watches the session. While the phone link switch is off it holds no callback and does no work.
 */
class PhoneLinkService : NotificationListenerService() {
    private var scope: CoroutineScope? = null
    private var sender: PhoneLinkSender? = null
    private var tracker = NowPlayingTracker()
    private var manager: MediaSessionManager? = null
    private var sessionsListener: MediaSessionManager.OnActiveSessionsChangedListener? = null
    @Volatile private var controller: MediaController? = null
    private var lastSnapshot: TrackSnapshot? = null
    private var merge: Job? = null
    private val main = Handler(Looper.getMainLooper())

    private val callback = object : MediaController.Callback() {
        override fun onMetadataChanged(metadata: MediaMetadata?) = changed()
        override fun onPlaybackStateChanged(state: PlaybackState?) = changed()
        override fun onSessionDestroyed() = changed()
    }

    override fun onListenerConnected() {
        super.onListenerConnected()
        stop()
        val graph = (application as AlbumApp).graph
        val s = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        scope = s
        sender = graph.phoneLinkSender(s)
        s.launch(Dispatchers.Main) {
            graph.store.phoneLinkOn.distinctUntilChanged().collect { on -> if (on) follow() else unfollow() }
        }
    }

    override fun onListenerDisconnected() {
        stop()
        super.onListenerDisconnected()
    }

    override fun onDestroy() {
        stop()
        super.onDestroy()
    }

    /** Main thread. Starts following Spotify and sends the current snapshot at once. */
    private fun follow() {
        unfollow()
        tracker = NowPlayingTracker()
        val m = getSystemService(MEDIA_SESSION_SERVICE) as MediaSessionManager
        val component = ComponentName(this, PhoneLinkService::class.java)
        val listener = MediaSessionManager.OnActiveSessionsChangedListener { pick(it) }
        try {
            m.addOnActiveSessionsChangedListener(listener, component, main)
            manager = m
            sessionsListener = listener
            pick(m.getActiveSessions(component))
        } catch (e: SecurityException) {
            // Notification access was withdrawn; the system will disconnect this service.
            unfollow()
            return
        }
        publish()
    }

    /** Main thread. Drops every callback and pending merge; sends nothing (no "gone" when switched off). */
    private fun unfollow() {
        merge?.cancel()
        merge = null
        sessionsListener?.let { manager?.removeOnActiveSessionsChangedListener(it) }
        sessionsListener = null
        manager = null
        controller?.unregisterCallback(callback)
        controller = null
        lastSnapshot = null
    }

    private fun stop() {
        if (Looper.myLooper() == Looper.getMainLooper()) unfollow() else main.post { unfollow() }
        scope?.cancel()
        scope = null
        sender = null
    }

    private fun pick(list: List<MediaController>?) {
        val spotify = list?.firstOrNull { it.packageName == SPOTIFY }
        if (spotify == controller) return
        controller?.unregisterCallback(callback)
        controller = spotify
        spotify?.registerCallback(callback, main)
        changed()
    }

    /** Merges changes arriving within [MERGE_MS] into one look at the session. */
    private fun changed() {
        val s = scope ?: return
        merge?.cancel()
        merge = s.launch(Dispatchers.Main) {
            delay(MERGE_MS)
            publish()
        }
    }

    private fun publish() {
        val snap = snapshot() ?: return
        lastSnapshot = snap
        val msg = tracker.next(snap) ?: return
        sender?.send(msg) { currentCover()?.let(::encodeCover) }
    }

    private fun snapshot(): TrackSnapshot? {
        val c = controller
        if (c == null) return lastSnapshot?.copy(state = "gone")
        val md = c.metadata
        return TrackSnapshot(
            state = playbackStateName(c.playbackState?.state ?: PlaybackState.STATE_NONE),
            album = md?.getString(MediaMetadata.METADATA_KEY_ALBUM).orEmpty(),
            artist = (md?.getString(MediaMetadata.METADATA_KEY_ARTIST) ?: md?.getString(MediaMetadata.METADATA_KEY_ALBUM_ARTIST)).orEmpty(),
            title = md?.getString(MediaMetadata.METADATA_KEY_TITLE).orEmpty(),
        )
    }

    /** Read when the display asks, so it is the picture of the song playing now. Owned by the session: never recycled here. */
    private fun currentCover(): Bitmap? {
        val md = controller?.metadata ?: return null
        return md.getBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART) ?: md.getBitmap(MediaMetadata.METADATA_KEY_ART)
    }

    private companion object {
        const val SPOTIFY = "com.spotify.music"
        const val MERGE_MS = 500L
    }
}
