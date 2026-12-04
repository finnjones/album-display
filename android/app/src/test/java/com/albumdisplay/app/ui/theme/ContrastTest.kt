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
        }
    }
}
