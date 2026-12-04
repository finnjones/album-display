package com.albumdisplay.app.ui.theme

import androidx.compose.ui.graphics.Color

data class VinylColors(
    val background: Color,
    val surface: Color,
    val text: Color,
    val secondaryText: Color,
    val primary: Color,
    val onPrimary: Color,
    val decorativeOrange: Color,
    val mustard: Color,
    val teal: Color,
    val track: Color,
    val error: Color,
    val brownStripe: Color,
)

object VinylPalette {
    val Light = VinylColors(
        background = Color(0xFFF3E6CC),
        surface = Color(0xFFFBF3E3),
        text = Color(0xFF4A2C17),
        secondaryText = Color(0xFF7A4A22),
        primary = Color(0xFFB9501F),
        onPrimary = Color(0xFFFFF4E2),
        decorativeOrange = Color(0xFFD9622B),
        mustard = Color(0xFFE0A526),
        teal = Color(0xFF2E5E5A),
        track = Color(0xFFE3CFA8),
        error = Color(0xFFA8321A),
        brownStripe = Color(0xFF4A2C17),
    )
    val Dark = VinylColors(
        background = Color(0xFF1E1612),
        surface = Color(0xFF2A1F19),
        text = Color(0xFFF3E6CC),
        secondaryText = Color(0xFFD9C4A0),
        primary = Color(0xFFE07A3F),
        onPrimary = Color(0xFF1E1612),
        decorativeOrange = Color(0xFFD9622B),
        mustard = Color(0xFFE0A526),
        teal = Color(0xFF6FB3AA),
        track = Color(0xFF4A3A2E),
        error = Color(0xFFF08A6E),
        brownStripe = Color(0xFF7A4A22),
    )
}
