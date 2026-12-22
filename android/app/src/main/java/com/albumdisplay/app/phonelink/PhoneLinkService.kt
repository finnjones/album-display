package com.albumdisplay.app.phonelink

import android.content.ComponentName
import android.graphics.Bitmap
import android.media.MediaMetadata
import android.media.session.MediaController
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.service.notification.NotificationListenerService
import com.albumdisplay.app.AlbumApp
import com.albumdisplay.app.api.PhoneMessage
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
 * display when the song or play state changes. The decisions live in [NowPlayingTracker], [LateCover] and
 * [PhoneLinkSender]; this class only watches the session. While the phone link switch is off it holds no callback and
 * does no work; switching it off says "gone" once (the sender decides whether that is needed).
 */
class PhoneLinkService : NotificationListenerService() {
    private var scope: CoroutineScope? = null
    private var sender: PhoneLinkSender? = null
    private var tracker = NowPlayingTracker()
    private val late = LateCover(System::currentTimeMillis)
    private var manager: MediaSessionManager? = null
    private var sessionsListener: MediaSessionManager.OnActiveSessionsChangedListener? = null
    @Volatile private var controller: MediaController? = null
    private var lastSnapshot: TrackSnapshot? = null
    private val song = SongClock()
    private var merge: Job? = null
    private val main = Handler(Looper.getMainLooper())

    private val callback = object : MediaController.Callback() {
        override fun onMetadataChanged(metadata: MediaMetadata?) = seen()
        override fun onPlaybackStateChanged(state: PlaybackState?) = seen()
        override fun onAudioInfoChanged(info: MediaController.PlaybackInfo) = changed()
        override fun onSessionDestroyed() = changed()
    }

    override fun onListenerConnected() {
        ListenerReconnect.connected = true
        super.onListenerConnected()
        stop()
        val graph = (application as AlbumApp).graph
        val s = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        scope = s
        sender = graph.phoneLinkSender(s)
        s.launch(Dispatchers.Main) {
            graph.store.phoneLinkOn.distinctUntilChanged().collect { on -> if (on) follow() else switchOff() }
        }
    }

    override fun onListenerDisconnected() {
        ListenerReconnect.connected = false
        stop()
        super.onListenerDisconnected()
        // Asked once. When the user took access away it no longer reads as granted and nothing is asked. The service's
        // own scope is cancelled by stop(), so the application's carries the check.
        val app = application as AlbumApp
        app.scope.launch { ListenerReconnect.check(app) { app.graph.store } }
    }

    override fun onDestroy() {
        ListenerReconnect.connected = false
        stop()
        super.onDestroy()
    }

    /** Main thread. Starts following Spotify and sends the current snapshot at once. */
    private fun follow() {
        unfollow()
        tracker = NowPlayingTracker()
        sender?.switchedOn()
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

    /** Main thread. The switch went off: one "gone" with the last snapshot's fields, then quiet. */
    private fun switchOff() {
        lastSnapshot?.let { sender?.switchedOff(PhoneMessage("gone", it.album, it.artist, it.title)) }
        unfollow()
    }

    /** Main thread. Drops every callback, pending merge and wanted picture; sends nothing. */
    private fun unfollow() {
        late.clear()
        merge?.cancel()
        merge = null
        sessionsListener?.let { manager?.removeOnActiveSessionsChangedListener(it) }
        sessionsListener = null
        manager = null
        controller?.unregisterCallback(callback)
        controller = null
        lastSnapshot = null
        song.reset()
    }

    private fun stop() {
        if (Looper.myLooper() == Looper.getMainLooper()) unfollow() else main.post { unfollow() }
        scope?.cancel()
        scope = null
        sender = null
    }

    private fun pick(list: List<MediaController>?) {
        val spotify = list?.firstOrNull { it.packageName == SPOTIFY }
        // Android hands out new controller objects for the same session: keep ours, with its callback and song clock.
        if (spotify?.sessionToken == controller?.sessionToken) return
        controller?.unregisterCallback(callback)
        controller = spotify
        song.reset()  // another session's first song uses its own position
        spotify?.registerCallback(callback, main)
        seen()
    }

    /** At once, before the settling: the song clock needs the moment each part arrived. Then the merged look. */
    private fun seen() {
        observe()
        changed()
    }

    private fun observe() {
        val c = controller ?: return
        val md = c.metadata
        song.observe(
            md?.getString(MediaMetadata.METADATA_KEY_ALBUM).orEmpty(),
            md?.getString(MediaMetadata.METADATA_KEY_TITLE).orEmpty(),
            c.playbackState?.lastPositionUpdateTime,
            SystemClock.elapsedRealtime(),
        )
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
        observe()
        tracker.next(snap)?.let { msg ->
            late.messageSent(msg.album)
            sender?.send(msg, endsAtMs()) { coverFor(msg.album, msg.artist) }
        }
        // The art the display asked for earlier may have arrived with this change.
        val md = controller?.metadata
        late.artArrived(md?.getString(MediaMetadata.METADATA_KEY_ALBUM).orEmpty(), md?.let { art(it) } != null)?.let { w ->
            sender?.sendCover(w.album, w.artist) { coverFor(w.album, w.artist) }
        }
    }

    /**
     * Read when the display asks, so it is the picture of the song playing now, and only while the session still shows
     * [album]: its art may be another album's. Without it the picture is remembered as wanted ([LateCover]).
     */
    private fun coverFor(album: String, artist: String): ByteArray? {
        val md = controller?.metadata
        val bitmap = md?.let { art(it) }
        if (!LateCover.usable(album, md?.getString(MediaMetadata.METADATA_KEY_ALBUM).orEmpty(), bitmap != null)) {
            late.missing(album, artist)
            return null
        }
        return bitmap?.let(::encodeCover)
    }

    /** When the song ends on the sender's clock (System.currentTimeMillis), or null when that cannot be known. */
    private fun endsAtMs(): Long? {
        val c = controller ?: return null
        val st = c.playbackState ?: return null
        val duration = c.metadata?.getLong(MediaMetadata.METADATA_KEY_DURATION) ?: return null
        val now = SystemClock.elapsedRealtime()
        val startedAt = song.startedAtMs(st.lastPositionUpdateTime)
        val left = songLeftMs(st.state, st.position, st.lastPositionUpdateTime, st.playbackSpeed, duration, startedAt, now)
        return left?.let { System.currentTimeMillis() + it }
    }

    private fun snapshot(): TrackSnapshot? {
        val c = controller
        if (c == null) return lastSnapshot?.copy(state = "gone", remote = false)
        val md = c.metadata
        return TrackSnapshot(
            state = playbackStateName(c.playbackState?.state ?: PlaybackState.STATE_NONE),
            album = md?.getString(MediaMetadata.METADATA_KEY_ALBUM).orEmpty(),
            artist = (md?.getString(MediaMetadata.METADATA_KEY_ARTIST) ?: md?.getString(MediaMetadata.METADATA_KEY_ALBUM_ARTIST)).orEmpty(),
            title = md?.getString(MediaMetadata.METADATA_KEY_TITLE).orEmpty(),
            remote = c.playbackInfo?.playbackType == MediaController.PlaybackInfo.PLAYBACK_TYPE_REMOTE,
        )
    }

    /** The session's art. Owned by the session: never recycled here. */
    private fun art(md: MediaMetadata): Bitmap? =
        md.getBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART) ?: md.getBitmap(MediaMetadata.METADATA_KEY_ART)

    private companion object {
        const val SPOTIFY = "com.spotify.music"
        const val MERGE_MS = 500L
    }
}
