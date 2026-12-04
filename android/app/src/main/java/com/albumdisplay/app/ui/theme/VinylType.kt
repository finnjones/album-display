package com.albumdisplay.app.ui.theme

import androidx.compose.material3.Typography
import androidx.compose.ui.text.font.DeviceFontFamilyName
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.googlefonts.Font as GoogleFontEntry
import androidx.compose.ui.text.googlefonts.GoogleFont
import com.albumdisplay.app.R

/**
 * Downloadable Google Fonts with a system fallback. The download is async and never blocks:
 * until it arrives (or if it never does, e.g. on the display's hotspot with no internet) the
 * system serif / sans-serif is drawn.
 */
object VinylFonts {
    private val provider = GoogleFont.Provider(
        providerAuthority = "com.google.android.gms.fonts",
        providerPackage = "com.google.android.gms",
        certificates = R.array.com_google_android_gms_fonts_certs,
    )

    private val weights = listOf(FontWeight.Normal, FontWeight.Medium, FontWeight.Bold)

    private fun family(name: String, fallback: String) = FontFamily(
        weights.map { GoogleFontEntry(GoogleFont(name), provider, it) } +
            weights.map { Font(DeviceFontFamilyName(fallback), it) },
    )

    val heading: FontFamily = family("Fraunces", "serif")

    val body: FontFamily = family("Nunito", "sans-serif")
}

internal fun vinylTypography(): Typography {
    val base = Typography()
    val h = VinylFonts.heading
    val b = VinylFonts.body
    return base.copy(
        displayLarge = base.displayLarge.copy(fontFamily = h),
        displayMedium = base.displayMedium.copy(fontFamily = h),
        displaySmall = base.displaySmall.copy(fontFamily = h),
        headlineLarge = base.headlineLarge.copy(fontFamily = h),
        headlineMedium = base.headlineMedium.copy(fontFamily = h),
        headlineSmall = base.headlineSmall.copy(fontFamily = h),
        titleLarge = base.titleLarge.copy(fontFamily = h),
        titleMedium = base.titleMedium.copy(fontFamily = h),
        titleSmall = base.titleSmall.copy(fontFamily = h),
        bodyLarge = base.bodyLarge.copy(fontFamily = b),
        bodyMedium = base.bodyMedium.copy(fontFamily = b),
        bodySmall = base.bodySmall.copy(fontFamily = b),
        labelLarge = base.labelLarge.copy(fontFamily = b),
        labelMedium = base.labelMedium.copy(fontFamily = b),
        labelSmall = base.labelSmall.copy(fontFamily = b),
    )
}
