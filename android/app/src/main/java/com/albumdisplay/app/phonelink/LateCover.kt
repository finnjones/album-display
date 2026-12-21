package com.albumdisplay.app.phonelink

/**
 * The album picture the display asked for when the phone did not have it yet. Spotify's media session often changes
 * the album text before the new album art arrives, and its art may still be the previous album's: [usable] says
 * whether the session's art may be sent for a message's album. When it may not, [missing] remembers the album, and
 * the session's next art for that album is sent once ([artArrived]). Forgotten when a message for another album is
 * sent, on [clear] (switch off or on), or [KEEP_MS] after it was asked for.
 *
 * Thread-safe: the sender asks from its own thread, the service from the main thread.
 */
class LateCover(private val clock: () -> Long) {
    data class Wanted(val album: String, val artist: String)

    private var lastAlbum: String? = null  // album of the newest message handed to the sender
    private var wanted: Wanted? = null
    private var wantedAtMs = 0L

    /** A message for [album] was handed to the sender. Another album forgets a picture still wanted. */
    @Synchronized
    fun messageSent(album: String) {
        lastAlbum = album
        if (wanted?.album != album) wanted = null
    }

    /** The display said "send" for [album] / [artist] but the session had no art for it. */
    @Synchronized
    fun missing(album: String, artist: String) {
        if (album != lastAlbum) return  // the phone has moved on already
        wanted = Wanted(album, artist)
        wantedAtMs = clock()
    }

    /**
     * The session now shows [sessionAlbum] with art ([hasArt]). Returns the album and artist to send the picture for,
     * once, or null.
     */
    @Synchronized
    fun artArrived(sessionAlbum: String?, hasArt: Boolean): Wanted? {
        val w = wanted ?: return null
        if (clock() - wantedAtMs >= KEEP_MS) {
            wanted = null
            return null
        }
        if (!hasArt || sessionAlbum != w.album) return null
        wanted = null
        return w
    }

    @Synchronized
    fun clear() {
        wanted = null
        lastAlbum = null
    }

    companion object {
        const val KEEP_MS = 600_000L

        /** The session's art belongs to [messageAlbum] only while the session shows that album. */
        fun usable(messageAlbum: String, sessionAlbum: String?, hasArt: Boolean): Boolean =
            hasArt && sessionAlbum == messageAlbum
    }
}
