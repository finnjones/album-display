package com.albumdisplay.app.update

import com.albumdisplay.app.api.Info
import org.junit.Assert.assertEquals
import org.junit.Test

class UpdateStatusTest {
    private val m = ReleaseManifest(
        1, "r2",
        AppEntry(2, "0.2.0", "AlbumDisplay.apk", 67136173, "a".repeat(64)),
        FirmwareEntry(2, "0.2.0", "albumdisplay-firmware.bin", 1499744, "b".repeat(64), "c".repeat(88)),
    )
    private fun info(build: Int?) = Info("AlbumDisplay-3F2A", "0.2.0", 1, true, build)

    @Test fun appSameIsUpToDate() = assertEquals(AppUpdate.UpToDate, appUpdate(2, m))
    @Test fun appOlderIsAvailable() = assertEquals(AppUpdate.Available, appUpdate(1, m))
    @Test fun appNewerThanReleaseIsUpToDate() = assertEquals(AppUpdate.UpToDate, appUpdate(3, m))

    @Test fun noInfoIsUnknown() = assertEquals(DisplayUpdate.Unknown, displayUpdate(null, m))
    @Test fun noBuildNeedsCable() = assertEquals(DisplayUpdate.NeedsCable, displayUpdate(info(null), m))
    @Test fun sameBuildIsUpToDate() = assertEquals(DisplayUpdate.UpToDate, displayUpdate(info(2), m))
    @Test fun olderBuildIsAvailable() = assertEquals(DisplayUpdate.Available, displayUpdate(info(1), m))
    @Test fun newerBuildIsUpToDate() = assertEquals(DisplayUpdate.UpToDate, displayUpdate(info(3), m))
}
