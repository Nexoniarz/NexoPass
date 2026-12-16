package com.nexoniarz.nexopass.ui

import com.nexoniarz.nexopass.app.*
import com.nexoniarz.nexopass.core.*

import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp

val Violet = Color(0xFF928BFF)
val Cyan = Color(0xFF58DACB)
val Pink = Color(0xFFF472B6)

private val Dark = darkColorScheme(
    primary = Color(0xFFB7B9FF),
    onPrimary = Color(0xFF171858),
    primaryContainer = Color(0xFF353A88),
    onPrimaryContainer = Color(0xFFE1E4FF),
    secondary = Cyan,
    onSecondary = Color(0xFF00363F),
    secondaryContainer = Color(0xFF0E4E5A),
    onSecondaryContainer = Color(0xFFB8F2FF),
    tertiary = Pink,
    onTertiary = Color(0xFF4A0029),
    background = Color(0xFF090F1B),
    onBackground = Color(0xFFE6E1F2),
    surface = Color(0xFF101827),
    onSurface = Color(0xFFE6E1F2),
    surfaceVariant = Color(0xFF1E2135),
    onSurfaceVariant = Color(0xFFC6C2DA),
    surfaceContainerLow = Color(0xFF12142A),
    surfaceContainer = Color(0xFF171A31),
    surfaceContainerHigh = Color(0xFF1E2139),
    surfaceContainerHighest = Color(0xFF262A44),
    outline = Color(0xFF6E6A86),
    outlineVariant = Color(0xFF34364E),
    error = Color(0xFFFF8A9A),
    errorContainer = Color(0xFF5C1020),
    onErrorContainer = Color(0xFFFFDADF),
)

private val Light = lightColorScheme(
    primary = Color(0xFF4338CA),
    onPrimary = Color.White,
    primaryContainer = Color(0xFFE0E5FF),
    onPrimaryContainer = Color(0xFF22005D),
    secondary = Color(0xFF00788C),
    onSecondary = Color.White,
    secondaryContainer = Color(0xFFC2F1FA),
    onSecondaryContainer = Color(0xFF001F25),
    tertiary = Color(0xFFB0306E),
    onTertiary = Color.White,
    background = Color(0xFFF4F7FC),
    onBackground = Color(0xFF1B1A24),
    surface = Color(0xFFFAFBFF),
    onSurface = Color(0xFF1B1A24),
    surfaceVariant = Color(0xFFE6E0F4),
    onSurfaceVariant = Color(0xFF48455A),
    surfaceContainerLow = Color(0xFFEEF3FB),
    surfaceContainer = Color(0xFFE8EFF8),
    surfaceContainerHigh = Color(0xFFE2EAF6),
    surfaceContainerHighest = Color(0xFFDAE4F2),
    outline = Color(0xFF79758C),
    outlineVariant = Color(0xFFCAC4DC),
)

private val NexoShapes = Shapes(
    extraSmall = RoundedCornerShape(8.dp),
    small = RoundedCornerShape(12.dp),
    medium = RoundedCornerShape(20.dp),
    large = RoundedCornerShape(28.dp),
    extraLarge = RoundedCornerShape(36.dp),
)

val ButtonBrush = Brush.linearGradient(listOf(Color(0xFF4338CA), Color(0xFF006E76)))
val BrandBrush: Brush
    @Composable get() = Brush.linearGradient(listOf(MaterialTheme.colorScheme.primary, MaterialTheme.colorScheme.secondary))

@Composable
fun NexoTheme(dark: Boolean, content: @Composable () -> Unit) {
    val scheme = if (dark) Dark else Light
    MaterialTheme(colorScheme = scheme, shapes = NexoShapes) {
        // Screens sit on transparent backgrounds (so the particles show) and
        // translucent cards; Material can't pick a text color for those and
        // would fall back to black, so set it here for the whole app.
        CompositionLocalProvider(LocalContentColor provides scheme.onBackground, content = content)
    }
}
