package com.albumdisplay.app.update

import com.albumdisplay.app.api.Info

enum class AppUpdate { UpToDate, Available }

enum class DisplayUpdate { Unknown, UpToDate, Available, NeedsCable, NotInRelease }

fun appUpdate(currentVersionCode: Int, m: ReleaseManifest): AppUpdate =
    if (m.app.versionCode > currentVersionCode) AppUpdate.Available else AppUpdate.UpToDate

/**
 * [info] null = display not reachable; no build number = firmware too old to update over Wi-Fi; NotInRelease = the
 * release has no firmware for this display's board.
 */
fun displayUpdate(info: Info?, m: ReleaseManifest): DisplayUpdate {
    if (info == null) return DisplayUpdate.Unknown
    if (info.build == null) return DisplayUpdate.NeedsCable
    val firmware = m.firmwareFor(info) ?: return DisplayUpdate.NotInRelease
    return if (info.build < firmware.build) DisplayUpdate.Available else DisplayUpdate.UpToDate
}
