package com.albumdisplay.app.update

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

/** The manifest.json published with each GitHub Release. */
@Serializable
data class ReleaseManifest(val manifest: Int, val tag: String, val app: AppEntry, val firmware: FirmwareEntry)

/** The manifest format this app understands; a higher number means the app itself must be updated first. */
const val SUPPORTED_MANIFEST = 1
