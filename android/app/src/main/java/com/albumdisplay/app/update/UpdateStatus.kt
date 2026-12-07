package com.albumdisplay.app.update

import com.albumdisplay.app.api.Info

enum class AppUpdate { UpToDate, Available }

enum class DisplayUpdate { Unknown, UpToDate, Available, NeedsCable }

fun appUpdate(currentVersionCode: Int, m: ReleaseManifest): AppUpdate =
    if (m.app.versionCode > currentVersionCode) AppUpdate.Available else AppUpdate.UpToDate

/** [info] null = display not reachable; no build number = firmware too old to update over Wi-Fi. */
fun displayUpdate(info: Info?, m: ReleaseManifest): DisplayUpdate = when {
    info == null -> DisplayUpdate.Unknown
    info.build == null -> DisplayUpdate.NeedsCable
    info.build < m.firmware.build -> DisplayUpdate.Available
    else -> DisplayUpdate.UpToDate
}
