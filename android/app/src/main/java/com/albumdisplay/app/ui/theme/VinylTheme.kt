package com.albumdisplay.app.ui.theme

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp

data class VinylExtras(
    val decorativeOrange: Color,
    val mustard: Color,
    val teal: Color,
    val track: Color,
    val brownStripe: Color,
)

val LocalVinyl = staticCompositionLocalOf {
    VinylExtras(
        decorativeOrange = VinylPalette.Light.decorativeOrange,
        mustard = VinylPalette.Light.mustard,
        teal = VinylPalette.Light.teal,
        track = VinylPalette.Light.track,
        brownStripe = VinylPalette.Light.brownStripe,
    )
}

private val VinylShapes = Shapes(
    extraSmall = RoundedCornerShape(50),
    small = RoundedCornerShape(50),
    medium = RoundedCornerShape(20.dp),
    large = RoundedCornerShape(20.dp),
    extraLarge = RoundedCornerShape(28.dp),
)

@Composable
fun VinylTheme(dark: Boolean = isSystemInDarkTheme(), content: @Composable () -> Unit) {
    val p = if (dark) VinylPalette.Dark else VinylPalette.Light
    val scheme = if (dark) {
        darkColorScheme(
            background = p.background, surface = p.background, surfaceContainer = p.surface,
            onBackground = p.text, onSurface = p.text, onSurfaceVariant = p.secondaryText,
            primary = p.primary, onPrimary = p.onPrimary, secondary = p.teal,
            outline = p.track, error = p.error,
            surfaceContainerLowest = p.containerLowest, surfaceContainerLow = p.containerLow,
            surfaceContainerHigh = p.containerHigh, surfaceContainerHighest = p.containerHighest,
            surfaceVariant = p.surfaceVariant, surfaceTint = p.primary,
            primaryContainer = p.primaryContainer, onPrimaryContainer = p.onPrimaryContainer,
            secondaryContainer = p.secondaryContainer, onSecondaryContainer = p.onSecondaryContainer,
            onSecondary = p.onPrimary,
            tertiary = p.tertiary, onTertiary = p.onTertiary,
            tertiaryContainer = p.tertiaryContainer, onTertiaryContainer = p.onTertiaryContainer,
            inverseSurface = p.inverseSurface, inverseOnSurface = p.inverseOnSurface,
            inversePrimary = p.primary, outlineVariant = p.outlineVariant,
        )
    } else {
        lightColorScheme(
            background = p.background, surface = p.background, surfaceContainer = p.surface,
            onBackground = p.text, onSurface = p.text, onSurfaceVariant = p.secondaryText,
            primary = p.primary, onPrimary = p.onPrimary, secondary = p.teal,
            outline = p.track, error = p.error,
            surfaceContainerLowest = p.containerLowest, surfaceContainerLow = p.containerLow,
            surfaceContainerHigh = p.containerHigh, surfaceContainerHighest = p.containerHighest,
            surfaceVariant = p.surfaceVariant, surfaceTint = p.primary,
            primaryContainer = p.primaryContainer, onPrimaryContainer = p.onPrimaryContainer,
            secondaryContainer = p.secondaryContainer, onSecondaryContainer = p.onSecondaryContainer,
            onSecondary = p.onPrimary,
            tertiary = p.tertiary, onTertiary = p.onTertiary,
            tertiaryContainer = p.tertiaryContainer, onTertiaryContainer = p.onTertiaryContainer,
            inverseSurface = p.inverseSurface, inverseOnSurface = p.inverseOnSurface,
            inversePrimary = p.primary, outlineVariant = p.outlineVariant,
        )
    }
    val extras = VinylExtras(p.decorativeOrange, p.mustard, p.teal, p.track, p.brownStripe)
    CompositionLocalProvider(LocalVinyl provides extras) {
        MaterialTheme(
            colorScheme = scheme,
            typography = vinylTypography(),
            shapes = VinylShapes,
            content = content,
        )
    }
}
