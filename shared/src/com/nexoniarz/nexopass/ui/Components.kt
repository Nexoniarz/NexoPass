package com.nexoniarz.nexopass.ui

import com.nexoniarz.nexopass.app.*
import com.nexoniarz.nexopass.core.*

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Key
import androidx.compose.material3.*
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.scale
import androidx.compose.ui.graphics.vector.PathParser
import androidx.compose.ui.geometry.Offset
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

@Composable
fun GlassCard(
    modifier: Modifier = Modifier,
    alpha: Float = .72f,
    padding: Dp = 18.dp,
    content: @Composable ColumnScope.() -> Unit,
) {
    Surface(
        shape = MaterialTheme.shapes.large,
        color = MaterialTheme.colorScheme.surfaceContainer.copy(alpha = alpha),
        border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = .5f)),
        modifier = modifier.fillMaxWidth(),
    ) {
        Column(Modifier.padding(padding), content = content)
    }
}

@Composable
fun GradientButton(text: String, enabled: Boolean, onClick: () -> Unit) {
    Box(
        Modifier
            .fillMaxWidth()
            .height(54.dp)
            .clip(CircleShape)
            .background(if (enabled) ButtonBrush else SolidColor(MaterialTheme.colorScheme.surfaceVariant))
            .clickable(enabled = enabled, onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            text,
            style = MaterialTheme.typography.titleMedium,
            fontWeight = FontWeight.SemiBold,
            color = if (enabled) Color.White else MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }
}

// Same 108-unit paths as desktop/icons/nexopass.svg and the Android adaptive icon.
private val shackle = PathParser().parsePathString("M35 46V37C35 13 73 13 73 37V46").toPath()
private val ribbon = PathParser().parsePathString(
    "M25 86V50Q25 43 32 43H40L68 69V50Q68 43 75 43H83V79Q83 86 76 86H68L40 60V79Q40 86 33 86Z"
).toPath()
private val stems = PathParser().parsePathString(
    "M25 86V50Q25 43 32 43H40V79Q40 86 33 86Z M68 50Q68 43 75 43H83V79Q83 86 76 86H68Z"
).toPath()

@Composable
fun Logo(size: Dp) {
    val tile = Brush.linearGradient(0f to Color(0xFF343299), .58f to Color(0xFF182353), 1f to Color(0xFF0B394E))
    Canvas(Modifier.size(size).clip(RoundedCornerShape(25)).background(tile)) {
        scale(this.size.width / 108f, pivot = Offset.Zero) {
            val white = Color(0xFFF6FAFF)
            drawPath(shackle, white, style = Stroke(width = 10f, cap = StrokeCap.Round))
            drawPath(ribbon, Brush.linearGradient(
                listOf(Color(0xFF6CFFDA), Color(0xFF41CAFF)), Offset(25f, 43f), Offset(83f, 86f)
            ))
            drawPath(stems, white)
        }
    }
}

private val avatarColors = listOf(
    Color(0xFF5746B3), Color(0xFF16626D), Color(0xFF9C366F),
    Color(0xFF935021), Color(0xFF146857), Color(0xFF345FA4),
)

@Composable
fun Avatar(site: String, size: Dp) {
    val c = avatarColors[(site.hashCode() and 0x7fffffff) % avatarColors.size]
    Box(
        Modifier.size(size).clip(RoundedCornerShape(32)).background(c),
        contentAlignment = Alignment.Center,
    ) {
        Text(site.take(1).uppercase(), color = Color.White, fontWeight = FontWeight.Bold, fontSize = (size.value * .42f).sp)
    }
}

@Composable
fun Tag(text: String, color: Color) {
    Surface(shape = CircleShape, color = color) {
        Text(text, style = MaterialTheme.typography.labelMedium, modifier = Modifier.padding(horizontal = 10.dp, vertical = 4.dp))
    }
}

@Composable
fun SectionTitle(text: String) {
    Text(
        text.uppercase(),
        style = MaterialTheme.typography.labelLarge,
        color = MaterialTheme.colorScheme.primary,
        letterSpacing = 1.5.sp,
        modifier = Modifier.padding(top = 8.dp, start = 4.dp),
    )
}

@Composable
fun EmptyState(text: String) {
    Column(Modifier.fillMaxWidth().padding(top = 64.dp), horizontalAlignment = Alignment.CenterHorizontally) {
        Icon(Icons.Rounded.Key, null, Modifier.size(56.dp), tint = MaterialTheme.colorScheme.outline)
        Spacer(Modifier.height(12.dp))
        Text(text, textAlign = TextAlign.Center, color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

fun modeLabel(mode: String) = NexoPass.wordCount(mode)?.let { "$it words" } ?: "${mode.removePrefix("chars")} chars"
