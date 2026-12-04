package com.albumdisplay.app.setup

/** What the display's setup QR code carries. [toString] hides both secrets. */
data class SetupCodes(val networkName: String, val setupCode: String, val hotspotPassword: String) {
    override fun toString() = "SetupCodes(networkName=$networkName)"
}

private val SUFFIX = Regex("[0-9A-Fa-f]{4}")

/** Parses `AD1;<4-hex suffix>;<setup code>;<display Wi-Fi password>`; null for anything else. */
fun parseSetupQr(raw: String): SetupCodes? {
    val parts = raw.split(';')
    if (parts.size != 4 || parts[0] != "AD1") return null
    val (_, suffix, code, password) = parts
    if (!SUFFIX.matches(suffix) || code.isEmpty() || password.isEmpty()) return null
    return SetupCodes(HOTSPOT_PREFIX + suffix.uppercase(), code, password)
}
