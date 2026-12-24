package com.albumdisplay.app.api

import kotlinx.serialization.EncodeDefault
import kotlinx.serialization.ExperimentalSerializationApi
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json

/** Shared JSON config: tolerant of new firmware fields, always writes nulls (PUT /settings needs the full shape). */
val ApiJson: Json = Json {
    ignoreUnknownKeys = true
    explicitNulls = true
    encodeDefaults = true
}

/** [board]: esp32 or esp32-s3 (kept as a String so unknown values parse); null from firmware made before there were two. */
@Serializable
data class Info(
    val name: String,
    val firmware: String,
    val api: Int,
    val setUp: Boolean,
    val build: Int? = null,
    val rssi: Int? = null,
    val board: String? = null,
)

/** reason: schedule, manual_on, manual_off, clock_not_synced, schedule_disabled (kept as String so unknown values parse). */
@Serializable
data class PowerState(
    val on: Boolean,
    val reason: String,
    val manualOnRemainingS: Int,
    val nextChange: String?,
)

@Serializable
data class Cover(val id: String, val title: String)

/** spotify: not_linked, linked, needs_relink. lastError: "" or a firmware code (see docs/api.md); both stay Strings. */
@Serializable
data class DisplayState(
    val power: PowerState,
    val brightness: Int,
    val cover: Cover?,
    val spotify: String,
    val clockSynced: Boolean,
    val lastError: String,
    val wifi: WifiState? = null,
    val uptimeS: Long? = null,
    val lastReset: String? = null,
    val heap: HeapState? = null,
    val poll: PollStats? = null,
    val spotifyLimit: SpotifyLimit? = null,
    val phoneLink: PhoneLinkStats? = null,
    /** Newer firmware only: the clock is on the panel now (display off, nothing playing, or a preview). */
    val clockShowing: Boolean = false,
)

/**
 * Newer firmware only. quality: good, fair, weak, very_weak or "" (kept as String so unknown values parse);
 * lastDrop: a short reason name or "". rssi and sinceOkS are null while not joined / before the first success.
 */
@Serializable
data class WifiState(
    val rssi: Int? = null,
    val quality: String = "",
    val bssid: String = "",
    val channel: Int = 0,
    val drops: Int = 0,
    val rejoins: Int = 0,
    val lastDrop: String = "",
    val sinceOkS: Long? = null,
    val probeOk: Boolean = false,
)

@Serializable
data class HeapState(val free: Long = 0, val largest: Long = 0, val minFree: Long = 0)

@Serializable
data class PollStats(val ok: Long = 0, val failed: Long = 0, val opened: Long = 0, val reused: Long = 0)

/**
 * Newer firmware only (release 10 on). mode: normal, held, slow, ramp or capped; lastReason: quota, rate or "" (all
 * kept as Strings so unknown values parse). holdS: seconds left before the display may ask Spotify again;
 * lastRetryAfterS: the wait Spotify asked for at its last 429; lastAgoS: since then, null when unknown;
 * hits: 429s since the display started; lastHour / lastDay: requests to Spotify.
 */
@Serializable
data class SpotifyLimit(
    val mode: String = "normal",
    val holdS: Long = 0,
    val lastReason: String = "",
    val lastRetryAfterS: Long = 0,
    val lastAgoS: Long? = null,
    val hits: Long = 0,
    val lastHour: Long = 0,
    val lastDay: Long = 0,
)

/**
 * Newer firmware only. live: the phone has reported within the live window; lastS: seconds since its last message
 * (null before the first); messages / pictures: received since the display started. Newer firmware only: standing is
 * how far the display trusts the phone (trusted, watched, overruled, off; "" from older firmware); remote: the music
 * plays on another device; missedEnds / overruled: song ends the phone missed, and times Spotify overruled it.
 */
@Serializable
data class PhoneLinkStats(
    val live: Boolean = false,
    val lastS: Long? = null,
    val messages: Long = 0,
    val pictures: Long = 0,
    val standing: String = "",
    val remote: Boolean = false,
    val missedEnds: Long = 0,
    val overruled: Long = 0,
)

/**
 * POST /nowplaying body. state: playing, paused, stopped or gone. remote: the music plays on another device;
 * leftMs: time until the song ends, null when unknown. Both are left out of the body unless set, so an older display
 * sees the body it always did.
 */
@OptIn(ExperimentalSerializationApi::class)
@Serializable
data class PhoneMessage(
    val state: String,
    val album: String,
    val artist: String,
    val title: String,
    @EncodeDefault(EncodeDefault.Mode.NEVER) val remote: Boolean = false,
    @EncodeDefault(EncodeDefault.Mode.NEVER) val leftMs: Long? = null,
)

/** GET /wifi/history: one entry per minute, oldest first. null rssiMin = not joined; ok null = nothing tried. */
@Serializable
data class WifiHistory(
    val minutes: Int = 0,
    val rssiMin: List<Int?> = emptyList(),
    val ok: List<Boolean?> = emptyList(),
)

@Serializable
data class SchedulePair(val off: String, val on: String)

@Serializable
data class Schedule(val enabled: Boolean, val everyday: SchedulePair, val weekend: SchedulePair?)

@Serializable
data class Settings(val brightness: Int, val tz: String, val schedule: Schedule, val clock: ClockSettings? = null)

/**
 * Newer firmware only: the clock. enabled: show it while the display is off. face: flip, record, tape, hifi or sunset (kept as
 * a String so unknown values parse). A null clock in a PUT keeps the display's stored values.
 */
@Serializable
data class ClockSettings(
    val enabled: Boolean,
    val brightness: Int,
    val face: String,
    val hour24: Boolean,
    val idle: IdleClock? = null,
)

/**
 * Newer firmware only: show the clock while the display is on and nothing has played for [minutes] (1-240). A null idle
 * in a PUT keeps the display's stored values.
 */
@Serializable
data class IdleClock(val enabled: Boolean, val minutes: Int)
