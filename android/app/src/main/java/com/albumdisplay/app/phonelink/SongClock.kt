package com.albumdisplay.app.phonelink

/**
 * Tells whether a media session's position still belongs to the song before the current one. Android reports the
 * metadata and the position separately, in either order, so the position of a new song may arrive late. The position
 * time stamp last seen with the old song is kept: a position stamped no later than that is the old song's, and the
 * song is then taken to have started when it was first seen. Any newer position counts as it is, however old.
 * A song is told by album and title; a blank title is not a song. Callbacks and publishing both call it, so it is
 * synchronized.
 */
class SongClock {
    private var key: String? = null
    private var firstSeenMs: Long? = null
    private var lastStamp: Long? = null  // newest stamp seen with the current song
    private var oldStamp: Long? = null  // the newest stamp seen with the song before it

    /** Forget everything: another session's first song has nothing to compare with. */
    @Synchronized
    fun reset() {
        key = null
        firstSeenMs = null
        lastStamp = null
        oldStamp = null
    }

    /** Every look at the session: what it shows now, [positionAtMs] its position's time stamp, [nowMs] the same clock. */
    @Synchronized
    fun observe(album: String, title: String, positionAtMs: Long?, nowMs: Long) {
        if (title.isBlank()) return
        val k = album + "\n" + title
        if (k != key) {
            if (key != null) {
                oldStamp = lastStamp
                firstSeenMs = nowMs
            }
            key = k
        }
        if (positionAtMs != null) lastStamp = positionAtMs
    }

    /** When the song started if [positionAtMs] is still the old song's, else null (the position counts as it is). */
    @Synchronized
    fun startedAtMs(positionAtMs: Long): Long? {
        val old = oldStamp ?: return null
        return if (positionAtMs <= old) firstSeenMs else null
    }
}
