package com.albumdisplay.app.spotify

import com.albumdisplay.app.BuildConfig

/**
 * Which Spotify developer app a display is linked through. Spotify counts requests per developer account, so somebody
 * with their own app has their own allowance. No client secret anywhere: the sign-in is PKCE.
 */
object SpotifyApps {
    val builtIn: String = BuildConfig.SPOTIFY_CLIENT_ID
    const val DASHBOARD = "https://developer.spotify.com/dashboard"

    private val CLIENT_ID = Regex("[0-9a-f]{32}")

    /** The Client ID in what the user typed or pasted (blanks and capitals are forgiven), or null. */
    fun parseClientId(typed: String): String? =
        typed.filterNot { it.isWhitespace() }.lowercase().takeIf { CLIENT_ID.matches(it) }

    /** What the phone remembers for [clientId]: "" for the built-in app. */
    fun toRemember(clientId: String): String = if (clientId == builtIn) "" else clientId

    /** The Settings line for a remembered ID. */
    fun label(remembered: String): String =
        if (remembered.isEmpty()) "Spotify developer app: built-in" else "Spotify developer app: your own (ends ${remembered.takeLast(4)})"
}
