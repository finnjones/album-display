package com.albumdisplay.app.home

import androidx.compose.runtime.Composable
import app.cash.paparazzi.DeviceConfig
import app.cash.paparazzi.Paparazzi
import com.albumdisplay.app.domain.SignalMessages
import com.albumdisplay.app.nav.BackWithBar
import com.albumdisplay.app.nav.HomeWithBar
import com.albumdisplay.app.ui.theme.VinylTheme
import org.junit.Rule
import org.junit.Test
import kotlin.math.hypot
import kotlin.math.roundToInt

class HomeSnapshotTest {
    @get:Rule
    val paparazzi = Paparazzi(deviceConfig = DeviceConfig.PIXEL_5)

    private val on = HomeUi(
        loading = false,
        status = "On until 23:00",
        on = true,
        brightness = 70,
        coverPixels = sunsetPattern(),
        coverTitle = "Golden hour",
    )
    private val off = on.copy(status = "Off until 07:00", on = false)
    private val override = on.copy(status = "On for now, until 23:30", overrideActive = true)
    private val unreachable = HomeUi(loading = false, unreachable = true)
    private val needsRelink = on.copy(needsRelink = true)
    private val loading = HomeUi()
    private val update = on.copy(updateAvailable = true)
    private val signalGood = on.copy(signal = "good")
    private val weakNotice = on.copy(signal = "weak", weakNotice = true)
    private val reconnecting = on.copy(reconnecting = true)
    private val unreachableWeak = HomeUi(
        loading = false, unreachable = true, unreachableText = SignalMessages.UNREACHABLE_WEAK,
    )

    @Composable
    private fun Home(ui: HomeUi) = HomeContent(ui, {}, {}, {}, {}, {}, {}, {})

    private fun shot(dark: Boolean, ui: HomeUi) = paparazzi.snapshot { VinylTheme(dark = dark) { Home(ui) } }

    @Test fun onLight() = shot(false, on)
    @Test fun onDark() = shot(true, on)
    @Test fun offLight() = shot(false, off)
    @Test fun offDark() = shot(true, off)
    @Test fun overrideLight() = shot(false, override)
    @Test fun overrideDark() = shot(true, override)
    @Test fun unreachableLight() = shot(false, unreachable)
    @Test fun unreachableDark() = shot(true, unreachable)
    @Test fun needsRelinkLight() = shot(false, needsRelink)
    @Test fun needsRelinkDark() = shot(true, needsRelink)
    @Test fun updateLight() = shot(false, update)
    @Test fun updateDark() = shot(true, update)
    @Test fun signalGoodLight() = shot(false, signalGood)
    @Test fun signalGoodDark() = shot(true, signalGood)
    @Test fun weakNoticeLight() = shot(false, weakNotice)
    @Test fun weakNoticeDark() = shot(true, weakNotice)
    @Test fun reconnectingLight() = shot(false, reconnecting)
    @Test fun reconnectingDark() = shot(true, reconnecting)
    @Test fun unreachableWeakLight() = shot(false, unreachableWeak)
    @Test fun unreachableWeakDark() = shot(true, unreachableWeak)
    @Test fun loadingLight() = shot(false, loading)
    @Test fun loadingDark() = shot(true, loading)

    @Test fun withBarLight() = paparazzi.snapshot { VinylTheme(dark = false) { HomeWithBar({}, {}) { Home(on) } } }
    @Test fun withBarDark() = paparazzi.snapshot { VinylTheme(dark = true) { HomeWithBar({}, {}) { Home(on) } } }

    @Test fun backBarLight() = paparazzi.snapshot { VinylTheme(dark = false) { BackWithBar({}) {} } }
    @Test fun backBarDark() = paparazzi.snapshot { VinylTheme(dark = true) { BackWithBar({}) {} } }

    companion object {
        /** A 64x64 test cover: a sunset sky, a sun on the horizon and banded water. */
        fun sunsetPattern(): IntArray = IntArray(64 * 64) { i ->
            val x = i % 64
            val y = i / 64
            val (r, g, b) = when {
                hypot(x - 32.0, y - 38.0) < 13 && y < 38 -> Triple(255, 214 - (38 - y) * 2, 90)
                y < 38 -> {
                    val t = y / 38.0
                    Triple(lerp(60, 250, t), lerp(30, 120, t), lerp(110, 60, t))
                }
                else -> {
                    val band = ((y - 38) / 3) % 2 == 0
                    val glow = (x - 32).let { it * it } < (64 - y) * 6
                    when {
                        glow && band -> Triple(250, 170, 80)
                        band -> Triple(40, 50, 100)
                        else -> Triple(25, 30, 70)
                    }
                }
            }
            (0xFF shl 24) or (r.coerceIn(0, 255) shl 16) or (g.coerceIn(0, 255) shl 8) or b.coerceIn(0, 255)
        }

        private fun lerp(a: Int, b: Int, t: Double) = (a + (b - a) * t).roundToInt()
    }
}
