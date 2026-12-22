package com.albumdisplay.app.phonelink

import com.albumdisplay.app.api.PhoneMessage

data class TrackSnapshot(val state: String, val album: String, val artist: String, val title: String,
                         val remote: Boolean = false)

/** Decides whether a snapshot is worth sending: only when it differs from the last one sent. */
class NowPlayingTracker {
    private var last: TrackSnapshot? = null

    fun next(s: TrackSnapshot): PhoneMessage? {
        if (s == last) return null
        last = s
        return PhoneMessage(s.state, s.album, s.artist, s.title, s.remote)
    }
}
