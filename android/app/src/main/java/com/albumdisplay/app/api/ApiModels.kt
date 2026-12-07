package com.albumdisplay.app.api

import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json

/** Shared JSON config: tolerant of new firmware fields, always writes nulls (PUT /settings needs the full shape). */
val ApiJson: Json = Json {
    ignoreUnknownKeys = true
    explicitNulls = true
    encodeDefaults = true
}

@Serializable
data class Info(val name: String, val firmware: String, val api: Int, val setUp: Boolean, val build: Int? = null)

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
)

@Serializable
data class SchedulePair(val off: String, val on: String)

@Serializable
data class Schedule(val enabled: Boolean, val everyday: SchedulePair, val weekend: SchedulePair?)

@Serializable
data class Settings(val brightness: Int, val tz: String, val schedule: Schedule)
