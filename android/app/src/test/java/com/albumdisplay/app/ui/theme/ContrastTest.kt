package com.albumdisplay.app.ui.theme

import androidx.compose.ui.graphics.Color
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class ContrastTest {
    @Test
    fun blackOnWhiteIs21() {
        assertEquals(21.0, contrastRatio(Color.Black, Color.White), 0.01)
    }

    @Test
    fun allUsedPairsMeetContrast() {
        for ((name, p) in listOf("light" to VinylPalette.Light, "dark" to VinylPalette.Dark)) {
            fun check(label: String, a: Color, b: Color, min: Double) {
                val r = contrastRatio(a, b)
                println("$name $label = $r")
                assertTrue("$name $label is $r, needs $min", r >= min)
            }
            check("text/background", p.text, p.background, 4.5)
            check("text/surface", p.text, p.surface, 4.5)
            check("secondary/background", p.secondaryText, p.background, 4.5)
            check("secondary/surface", p.secondaryText, p.surface, 4.5)
            check("onPrimary/primary", p.onPrimary, p.primary, 4.5)
            check("error/background", p.error, p.background, 4.5)
            check("primary/background", p.primary, p.background, 3.0)
            check("teal/background", p.teal, p.background, 3.0)
            // Dialog and time picker roles.
            check("text/containerHigh (dialog)", p.text, p.containerHigh, 4.5)
            check("secondary/containerHigh", p.secondaryText, p.containerHigh, 4.5)
            check("text/containerHighest (clock dial)", p.text, p.containerHighest, 4.5)
            check("secondary/containerHighest", p.secondaryText, p.containerHighest, 4.5)
            check("text/containerLow", p.text, p.containerLow, 4.5)
            check("text/containerLowest", p.text, p.containerLowest, 4.5)
            check("onPrimaryContainer/primaryContainer (selected hour)", p.onPrimaryContainer, p.primaryContainer, 4.5)
            check("onSecondaryContainer/secondaryContainer", p.onSecondaryContainer, p.secondaryContainer, 4.5)
            check("onTertiary/tertiary", p.onTertiary, p.tertiary, 4.5)
            check("onTertiaryContainer/tertiaryContainer (AM/PM)", p.onTertiaryContainer, p.tertiaryContainer, 4.5)
            check("secondary/surfaceVariant", p.secondaryText, p.surfaceVariant, 4.5)
            check("text/surfaceVariant", p.text, p.surfaceVariant, 4.5)
            check("inverseOnSurface/inverseSurface", p.inverseOnSurface, p.inverseSurface, 4.5)
            check("onPrimary/primary (selected clock number)", p.onPrimary, p.primary, 4.5)
            check("onPrimary/teal (onSecondary)", p.onPrimary, p.teal, 4.5)
            check("teal/containerHigh (dialog buttons)", p.teal, p.containerHigh, 4.5)
        }
    }
}
