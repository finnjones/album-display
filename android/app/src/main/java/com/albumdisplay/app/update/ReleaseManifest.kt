package com.albumdisplay.app.update

import com.albumdisplay.app.api.Info
import kotlinx.serialization.Serializable

@Serializable
data class AppEntry(val versionCode: Int, val versionName: String, val file: String, val size: Long, val sha256: String)

@Serializable
data class FirmwareEntry(
    val build: Int,
    val version: String,
    val file: String,
    val size: Long,
    val sha256: String,
    val signature: String,
)

/**
 * The manifest.json published with each GitHub Release. [firmware] is for the classic ESP32 board, [firmwareEsp32S3]
 * for the ESP32-S3 one (null in releases made before that board): neither chip can run the other's file.
 */
@Serializable
data class ReleaseManifest(
    val manifest: Int,
    val tag: String,
    val app: AppEntry,
    val firmware: FirmwareEntry,
    val firmwareEsp32S3: FirmwareEntry? = null,
) {
    /** The firmware file for the board [info] reports, or null when this release has none for it. */
    fun firmwareFor(info: Info): FirmwareEntry? = when (info.board) {
        null, "esp32" -> firmware
        "esp32-s3" -> firmwareEsp32S3
        else -> null
    }
}

/** The manifest format this app understands; a higher number means the app itself must be updated first. */
const val SUPPORTED_MANIFEST = 1
