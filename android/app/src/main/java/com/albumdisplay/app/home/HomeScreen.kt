package com.albumdisplay.app.home

import android.graphics.Bitmap
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Slider
import androidx.compose.material3.minimumInteractiveComponentSize
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.min
import androidx.lifecycle.compose.LifecycleStartEffect
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.albumdisplay.app.domain.SignalMessages
import com.albumdisplay.app.domain.bandBars
import com.albumdisplay.app.domain.bandLabel
import com.albumdisplay.app.ui.theme.LocalVinyl
import com.albumdisplay.app.ui.vinyl.SpinningRecord
import com.albumdisplay.app.ui.vinyl.StripeBand
import com.albumdisplay.app.ui.vinyl.recordRim
import com.albumdisplay.app.ui.vinyl.VinylRecord

/** Polls only while the screen is started (visible). [onRelink] opens the Spotify sign-in, [onUpdate] opens Settings. */
@Composable
fun HomeScreen(vm: HomeViewModel, onRelink: () -> Unit, onUpdate: () -> Unit) {
    LifecycleStartEffect(vm) {
        vm.start()
        onStopOrDispose { vm.stop() }
    }
    val ui by vm.ui.collectAsStateWithLifecycle()
    HomeContent(
        ui,
        onRetry = vm::refresh,
        onSetOn = vm::setOn,
        onUseSchedule = vm::useSchedule,
        onBrightnessDrag = vm::onBrightnessDrag,
        onBrightnessRelease = vm::onBrightnessRelease,
        onRelink = onRelink,
        onUpdate = onUpdate,
    )
}

private val CardShape = RoundedCornerShape(20.dp)
private val SleeveShape = RoundedCornerShape(4.dp)

/** How far the record sits to the right of the sleeve, as a share of the cover width: about half out, so the label and its centre hole clear the sleeve. */
private const val RECORD_OFFSET = 0.54f

/** The record is a touch smaller than its sleeve, as a real one is. */
private const val RECORD_SIZE = 0.96f

private val MaxCover = 260.dp

@Composable
fun HomeContent(
    ui: HomeUi,
    onRetry: () -> Unit,
    onSetOn: (Boolean) -> Unit,
    onUseSchedule: () -> Unit,
    onBrightnessDrag: (Int) -> Unit,
    onBrightnessRelease: () -> Unit,
    onRelink: () -> Unit,
    onUpdate: () -> Unit,
) {
    Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
            StripeBand()
            Column(
                Modifier.fillMaxWidth().padding(start = 24.dp, end = 24.dp, top = 20.dp, bottom = 32.dp),
                verticalArrangement = Arrangement.spacedBy(20.dp),
            ) {
                Text("Now spinning", style = MaterialTheme.typography.headlineMedium)
                if (ui.unreachable) {
                    NoticeCard(
                        text = ui.unreachableText,
                        tone = MaterialTheme.colorScheme.error,
                        emphasis = true,
                        action = "Retry",
                        onAction = onRetry,
                    )
                }
                if (ui.loading) {
                    Box(Modifier.fillMaxWidth().padding(vertical = 120.dp), contentAlignment = Alignment.Center) {
                        SpinningRecord(Modifier.size(96.dp).recordRim(LocalVinyl.current.track))
                    }
                    return@Column
                }
                if (ui.needsRelink) {
                    NoticeCard(
                        text = "Spotify needs to be linked again.",
                        tone = MaterialTheme.colorScheme.error,
                        action = "Link Spotify",
                        onAction = onRelink,
                    )
                }
                if (ui.updateAvailable) {
                    NoticeCard(
                        text = "An update is available.",
                        tone = LocalVinyl.current.teal,
                        action = "Open Settings",
                        onAction = onUpdate,
                    )
                }
                if (ui.weakNotice) {
                    NoticeCard(
                        text = SignalMessages.WEAK_NOTICE,
                        tone = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                Sleeve(ui.coverPixels, spinning = ui.on)
                NowPlaying(ui, onUseSchedule)
                Controls(ui, onSetOn, onBrightnessDrag, onBrightnessRelease)
                if (ui.lastError.isNotEmpty()) {
                    NoticeCard(
                        text = "Display error: ${ui.lastError}",
                        tone = MaterialTheme.colorScheme.onSurfaceVariant,
                        small = true,
                    )
                }
            }
        }
    }
}

/** The cover as a record sleeve, with the record pulled part way out to its right. */
@Composable
private fun Sleeve(pixels: IntArray?, spinning: Boolean) {
    BoxWithConstraints(Modifier.fillMaxWidth()) {
        val cover = min(maxWidth / (RECORD_OFFSET + RECORD_SIZE), MaxCover)
        val record = cover * RECORD_SIZE
        Box(Modifier.width(cover * RECORD_OFFSET + record).height(cover)) {
            VinylRecord(
                spinning = spinning,
                modifier = Modifier
                    .align(Alignment.CenterStart)
                    .offset(x = cover * RECORD_OFFSET)
                    .size(record)
                    .recordRim(LocalVinyl.current.track),
            )
            CoverArt(pixels, Modifier.size(cover))
        }
    }
}

@Composable
private fun CoverArt(pixels: IntArray?, modifier: Modifier) {
    val image = remember(pixels?.contentHashCode()) {
        pixels?.let { Bitmap.createBitmap(it, 64, 64, Bitmap.Config.ARGB_8888).asImageBitmap() }
    }
    val sleeve = modifier.shadow(10.dp, SleeveShape).clip(SleeveShape)
    if (image != null) {
        // No smoothing: show the 64x64 panel pixels as they are.
        Image(
            image,
            "Album cover",
            sleeve,
            contentScale = ContentScale.FillBounds,
            filterQuality = FilterQuality.None,
        )
    } else {
        BlankSleeve(sleeve)
    }
}

/** No cover yet: a plain sleeve with the three stripes across it. */
@Composable
private fun BlankSleeve(modifier: Modifier) {
    val v = LocalVinyl.current
    val paper = MaterialTheme.colorScheme.surfaceContainer
    Canvas(modifier) {
        drawRect(paper)
        val band = size.height * 0.055f
        val top = size.height * 0.62f
        listOf(v.decorativeOrange, v.mustard, v.brownStripe).forEachIndexed { i, c ->
            drawRect(c, topLeft = Offset(0f, top + i * band), size = Size(size.width, band))
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun NowPlaying(ui: HomeUi, onUseSchedule: () -> Unit) {
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        ui.coverTitle?.let { Text(it, style = MaterialTheme.typography.titleLarge) }
        val signalWord = if (ui.reconnecting) null else bandLabel(ui.signal)
        if (ui.status.isNotBlank() || ui.overrideActive || ui.reconnecting || signalWord != null) {
            FlowRow(
                horizontalArrangement = Arrangement.spacedBy(8.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                if (ui.reconnecting) {
                    StatusPill(SignalMessages.RECONNECTING, on = false, Modifier.align(Alignment.CenterVertically))
                } else if (ui.status.isNotBlank()) {
                    StatusPill(ui.status, ui.on, Modifier.align(Alignment.CenterVertically))
                }
                if (signalWord != null) {
                    SignalPill(signalWord, bandBars(ui.signal), Modifier.align(Alignment.CenterVertically))
                }
                if (ui.overrideActive) BackToSchedule(onUseSchedule, Modifier.align(Alignment.CenterVertically))
            }
        }
    }
}

/** The schedule status line in a pill, with a small lamp: lit orange while the display is on. */
@Composable
private fun StatusPill(status: String, on: Boolean, modifier: Modifier = Modifier) {
    val lamp = if (on) MaterialTheme.colorScheme.primary else Color.Transparent
    val ring = if (on) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant
    Row(
        modifier
            .heightIn(min = 36.dp)
            .clip(CircleShape)
            .background(MaterialTheme.colorScheme.surfaceContainer)
            .padding(start = 12.dp, end = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Box(Modifier.size(9.dp).clip(CircleShape).background(lamp).border(1.5.dp, ring, CircleShape))
        Text(status, style = MaterialTheme.typography.bodyMedium)
    }
}

/** "Wi-Fi", four bars of rising height with [lit] of them filled, and the band word. One spoken label. */
@Composable
private fun SignalPill(word: String, lit: Int, modifier: Modifier = Modifier) {
    val on = MaterialTheme.colorScheme.onSurface
    val off = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.35f)
    Row(
        modifier
            .heightIn(min = 36.dp)
            .clip(CircleShape)
            .background(MaterialTheme.colorScheme.surfaceContainer)
            .padding(start = 12.dp, end = 14.dp)
            .semantics(mergeDescendants = true) { contentDescription = "Wi-Fi signal $word" },
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Text("Wi-Fi", style = MaterialTheme.typography.bodyMedium)
        Row(Modifier.height(14.dp), verticalAlignment = Alignment.Bottom, horizontalArrangement = Arrangement.spacedBy(2.dp)) {
            for (i in 1..4) {
                Box(Modifier.width(4.dp).height((4 + 3 * (i - 1)).dp).clip(RoundedCornerShape(1.dp)).background(if (i <= lit) on else off))
            }
        }
        Text(word, style = MaterialTheme.typography.bodyMedium.copy(fontWeight = FontWeight.SemiBold))
    }
}

@Composable
private fun BackToSchedule(onClick: () -> Unit, modifier: Modifier = Modifier) {
    val teal = LocalVinyl.current.teal
    OutlinedButton(
        onClick = onClick,
        // looks 36 dp tall beside the status pill; the touch target is still 48 dp
        modifier = modifier.minimumInteractiveComponentSize().heightIn(min = 36.dp),
        border = BorderStroke(1.5.dp, teal),
        colors = ButtonDefaults.outlinedButtonColors(contentColor = teal),
        contentPadding = ButtonDefaults.TextButtonContentPadding,
    ) {
        Text(
            "Back to schedule",
            style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.SemiBold),
            modifier = Modifier.padding(horizontal = 6.dp),
        )
    }
}

@Composable
private fun Controls(
    ui: HomeUi,
    onSetOn: (Boolean) -> Unit,
    onBrightnessDrag: (Int) -> Unit,
    onBrightnessRelease: () -> Unit,
) {
    Surface(color = MaterialTheme.colorScheme.surfaceContainer, shape = CardShape) {
        Column(Modifier.fillMaxWidth().padding(20.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text("Display", style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
                PowerToggle(ui.on, onSetOn)
            }
            Row(Modifier.padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                Text("Brightness", style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
                Text(
                    "${ui.brightness}%",
                    style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
            BrightnessSlider(ui.brightness, onBrightnessDrag, onBrightnessRelease)
        }
    }
}

/**
 * On / Off as two pills in one rail. On, when chosen, is a filled orange pill; Off, when chosen, is an outlined
 * pill in the secondary text colour. Each pill is a full 48 dp target inside the rail. The rail's own outline is decorative (Track colour, under 3:1), so the chosen
 * pill always carries a boundary that meets 3:1. Tapping the chosen side does nothing; tapping the other sends it.
 */
@Composable
private fun PowerToggle(on: Boolean, onSetOn: (Boolean) -> Unit) {
    Row(
        Modifier
            .clip(CircleShape)
            .border(1.5.dp, LocalVinyl.current.track, CircleShape)
            .padding(3.dp)
            .height(48.dp)
            .selectableGroup(),
    ) {
        PowerSegment("On", selected = on, filled = true) { if (!on) onSetOn(true) }
        PowerSegment("Off", selected = !on, filled = false) { if (on) onSetOn(false) }
    }
}

@Composable
private fun PowerSegment(label: String, selected: Boolean, filled: Boolean, onClick: () -> Unit) {
    val scheme = MaterialTheme.colorScheme
    val look = when {
        selected && filled -> Modifier.background(scheme.primary, CircleShape)
        selected -> Modifier.border(1.5.dp, scheme.onSurfaceVariant, CircleShape)
        else -> Modifier
    }
    Box(
        Modifier
            .fillMaxHeight()
            .widthIn(min = 72.dp)
            .clip(CircleShape)
            .then(look)
            .selectable(selected = selected, role = Role.RadioButton, onClick = onClick)
            .padding(horizontal = 20.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            label,
            style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
            color = if (selected && filled) scheme.onPrimary else scheme.onSurface,
        )
    }
}

private val ThumbSize = 28.dp
private val TrackHeight = 14.dp

/** A chunky mustard slider with a brown knob. The knob marks the control, so the pale track is only decoration. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun BrightnessSlider(value: Int, onDrag: (Int) -> Unit, onRelease: () -> Unit) {
    val knob = MaterialTheme.colorScheme.onSurface
    val ring = MaterialTheme.colorScheme.surfaceContainer
    val fill = LocalVinyl.current.mustard
    val rest = LocalVinyl.current.track
    Slider(
        modifier = Modifier.semantics { contentDescription = "Brightness" },
        value = value.toFloat(),
        onValueChange = { onDrag(it.toInt()) },
        onValueChangeFinished = onRelease,
        valueRange = 0f..100f,
        thumb = {
            Box(
                Modifier
                    .size(ThumbSize)
                    .shadow(3.dp, CircleShape)
                    .background(knob, CircleShape)
                    .border(3.dp, ring, CircleShape),
            )
        },
        track = { state ->
            val range = state.valueRange
            val fraction = ((state.value - range.start) / (range.endInclusive - range.start)).coerceIn(0f, 1f)
            ChunkyTrack(fraction, fill, rest)
        },
    )
}

@Composable
private fun ChunkyTrack(fraction: Float, fill: Color, rest: Color) {
    Canvas(Modifier.fillMaxWidth().height(TrackHeight)) {
        val r = CornerRadius(size.height / 2f)
        drawRoundRect(rest, cornerRadius = r)
        // the slider moves the knob's centre between half a knob from each end
        val half = ThumbSize.toPx() / 2f
        val end = half + fraction * (size.width - 2 * half)
        drawRoundRect(fill, size = Size(end.coerceAtLeast(size.height), size.height), cornerRadius = r)
    }
}

/** A themed card for a problem or note: a coloured edge, the message, and an optional pill action. */
@Composable
private fun NoticeCard(
    text: String,
    tone: Color,
    action: String? = null,
    onAction: () -> Unit = {},
    emphasis: Boolean = false,
    small: Boolean = false,
) {
    Surface(color = MaterialTheme.colorScheme.surfaceContainer, shape = CardShape) {
        Row(Modifier.fillMaxWidth().height(IntrinsicSize.Min)) {
            Box(Modifier.width(6.dp).fillMaxHeight().background(tone))
            Column(
                Modifier.weight(1f).padding(start = 16.dp, end = 20.dp, top = 16.dp, bottom = 16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Text(
                    text,
                    style = when {
                        emphasis -> MaterialTheme.typography.titleMedium
                        small -> MaterialTheme.typography.bodySmall
                        else -> MaterialTheme.typography.bodyLarge
                    },
                    color = tone,
                )
                if (action != null) {
                    Button(onClick = onAction, modifier = Modifier.heightIn(min = 48.dp)) {
                        Text(action, style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold))
                    }
                }
            }
        }
    }
}
