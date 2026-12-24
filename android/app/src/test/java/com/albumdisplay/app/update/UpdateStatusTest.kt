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
    private val s3 = FirmwareEntry(3, "0.3.0", "albumdisplay-firmware-esp32-s3.bin", 1586576, "d".repeat(64), "e".repeat(88))
    private val both = m.copy(firmwareEsp32S3 = s3)
    private fun info(build: Int?, board: String? = null) = Info("AlbumDisplay-3F2A", "0.2.0", 1, true, build, board = board)

    @Test fun appSameIsUpToDate() = assertEquals(AppUpdate.UpToDate, appUpdate(2, m))
    @Test fun appOlderIsAvailable() = assertEquals(AppUpdate.Available, appUpdate(1, m))
    @Test fun appNewerThanReleaseIsUpToDate() = assertEquals(AppUpdate.UpToDate, appUpdate(3, m))

    @Test fun noInfoIsUnknown() = assertEquals(DisplayUpdate.Unknown, displayUpdate(null, m))
    @Test fun noBuildNeedsCable() = assertEquals(DisplayUpdate.NeedsCable, displayUpdate(info(null), m))
    @Test fun sameBuildIsUpToDate() = assertEquals(DisplayUpdate.UpToDate, displayUpdate(info(2), m))
    @Test fun olderBuildIsAvailable() = assertEquals(DisplayUpdate.Available, displayUpdate(info(1), m))
    @Test fun newerBuildIsUpToDate() = assertEquals(DisplayUpdate.UpToDate, displayUpdate(info(3), m))

    @Test fun eachBoardGetsItsOwnFile() {
        assertEquals(both.firmware, both.firmwareFor(info(1)))  // firmware from before the board was reported
        assertEquals(both.firmware, both.firmwareFor(info(1, "esp32")))
        assertEquals(s3, both.firmwareFor(info(1, "esp32-s3")))
        assertEquals(null, both.firmwareFor(info(1, "esp32-c6")))
    }

    @Test fun boardIsComparedWithItsOwnBuild() {
        assertEquals(DisplayUpdate.UpToDate, displayUpdate(info(2, "esp32"), both))
        assertEquals(DisplayUpdate.Available, displayUpdate(info(2, "esp32-s3"), both))
        assertEquals(DisplayUpdate.UpToDate, displayUpdate(info(3, "esp32-s3"), both))
    }

    @Test fun boardMissingFromTheReleaseIsNeverOfferedTheOtherFile() {
        assertEquals(DisplayUpdate.NotInRelease, displayUpdate(info(1, "esp32-s3"), m))
        assertEquals(DisplayUpdate.NotInRelease, displayUpdate(info(1, "esp32-c6"), both))
    }
}
