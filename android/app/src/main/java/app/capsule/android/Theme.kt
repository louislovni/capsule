package app.capsule.android

import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.ColorScheme
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.composed
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Outline
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.foundation.clickable
import kotlin.math.max
import kotlin.math.min

/** Capsule's look, the iPhone's (App/Support/CapsuleTheme.swift): warm black around, soft pastel cards, glass round
 * buttons, small capitals for facts and large heavy titles. */
object Capsule {
    val black = Color(0xFF0B0A09)
    val panel = Color(0xFF171513)
    val cream = Color(0xFFF4EFE9)
    val ink = Color(0xFF18241D)
    /** Buttons and links: the Pokédex's arrows' orange. */
    val accent = Color(0xFFF5854A)
    val danger = Color(0xFFFF8A80)

    val colors: ColorScheme = darkColorScheme(
        primary = accent, onPrimary = Color.White, secondary = accent,
        background = black, onBackground = cream, surface = panel, onSurface = cream,
        surfaceVariant = Color(0xFF221F1C), onSurfaceVariant = cream.copy(alpha = 0.7f),
        surfaceContainer = panel, surfaceContainerHigh = Color(0xFF201D1A), surfaceContainerHighest = Color(0xFF26221F),
        surfaceContainerLow = panel, surfaceContainerLowest = black,
        secondaryContainer = accent.copy(alpha = 0.25f), onSecondaryContainer = cream,
        outline = cream.copy(alpha = 0.2f), outlineVariant = cream.copy(alpha = 0.08f), error = danger,
    )

    /** A game's own colour from its name (Émeraude green, Rubis red...), else its console's. */
    fun tint(game: Game): Color {
        val name = java.text.Normalizer.normalize((game.title + " " + game.file.nameWithoutExtension).lowercase(), java.text.Normalizer.Form.NFD)
            .replace(Regex("\\p{M}"), "")
        fun has(vararg words: String) = words.any { Regex("\\b" + Regex.escape(it) + "\\b").containsMatchIn(name) }
        val table = listOf(
            has("rouge feu", "firered", "fire red") to Color(0.93f, 0.42f, 0.25f),
            has("vert feuille", "leafgreen", "leaf green") to Color(0.45f, 0.78f, 0.4f),
            has("heartgold", "heart gold") to Color(0.93f, 0.74f, 0.3f),
            has("soulsilver", "soul silver") to Color(0.62f, 0.7f, 0.86f),
            has("noire 2", "noir 2", "black 2", "blaze black") to Color(0.36f, 0.42f, 0.58f),
            has("blanche 2", "blanc 2", "white 2", "volt white") to Color(0.86f, 0.72f, 0.62f),
            has("emeraude", "emerald") to Color(0.3f, 0.76f, 0.5f),
            has("rubis", "ruby") to Color(0.86f, 0.3f, 0.36f),
            has("saphir", "sapphire") to Color(0.3f, 0.5f, 0.9f),
            has("platine", "platinum") to Color(0.6f, 0.58f, 0.72f),
            has("diamant", "diamond") to Color(0.48f, 0.64f, 0.92f),
            has("perle", "pearl") to Color(0.9f, 0.6f, 0.75f),
            has("noire", "noir", "black") to Color(0.4f, 0.42f, 0.5f),
            has("blanche", "blanc", "white") to Color(0.84f, 0.82f, 0.78f),
            has("cristal", "crystal") to Color(0.4f, 0.78f, 0.86f),
            has("violet", "purple", "chaospurple") to Color(0.62f, 0.42f, 0.86f),
            has("argent", "silver") to Color(0.66f, 0.7f, 0.78f),
            has("or", "gold") to Color(0.9f, 0.74f, 0.3f),
            has("jaune", "yellow") to Color(0.95f, 0.82f, 0.3f),
            has("rouge", "red") to Color(0.9f, 0.36f, 0.32f),
            has("bleue", "bleu", "blue") to Color(0.36f, 0.56f, 0.9f),
            has("verte", "vert", "green") to Color(0.4f, 0.76f, 0.42f),
        )
        table.firstOrNull { it.first }?.let { return it.second }
        return when (game.console) {
            "NDS" -> Color(0.6f, 0.62f, 0.7f)
            "GBA" -> Color(0.6f, 0.5f, 0.85f)
            else -> Color(0.55f, 0.75f, 0.5f)
        }
    }

    private fun hsv(c: Color): FloatArray = FloatArray(3).also {
        android.graphics.Color.RGBToHSV((c.red * 255).toInt(), (c.green * 255).toInt(), (c.blue * 255).toInt(), it)
    }

    private fun mix(a: Color, b: Color, t: Float) = Color(a.red + (b.red - a.red) * t, a.green + (b.green - a.green) * t,
        a.blue + (b.blue - a.blue) * t, 1f)

    /** Four pastel stops around the colour, a little apart in hue (CardColors.stops). */
    fun pastels(tint: Color): List<Color> {
        val (h, s, _) = hsv(tint).let { Triple(it[0] / 360f, it[1], it[2]) }
        val sat = s.coerceIn(0.18f, 0.5f)
        fun pastel(dh: Float, light: Float): Color {
            var hue = h + dh
            if (hue < 0) hue += 1
            if (hue > 1) hue -= 1
            return mix(Color(android.graphics.Color.HSVToColor(floatArrayOf(hue * 360, sat, 0.82f))), Color.White, light)
        }
        return listOf(pastel(-0.04f, 0.3f), pastel(0.03f, 0.5f), pastel(0.12f, 0.42f), pastel(0f, 0.36f))
    }

    /** The strong colour: buttons on a game's card (CardColors.accent). */
    fun strong(tint: Color): Color {
        val v = hsv(tint)
        return Color(android.graphics.Color.HSVToColor(floatArrayOf(v[0], v[1].coerceIn(0.3f, 0.6f), 0.38f)))
    }

    fun darker(c: Color, t: Float) = mix(c, Color.Black, t)
    fun lighter(c: Color, t: Float) = mix(c, Color.White, t)

    fun platform(game: Game) = when (game.console) { "GB" -> "Game Boy"; "GBC" -> "Game Boy Color"; "NDS" -> "Nintendo DS"; else -> "GBA" }

    /** "Sauvé il y a 3 min", "Sauvé le 17 nov.", or "Pas encore de sauvegarde". */
    fun savedLine(file: java.io.File, now: Long = System.currentTimeMillis()): String {
        if (!file.isFile) return "Pas encore de sauvegarde"
        val t = file.lastModified()
        val seconds = (now - t) / 1000
        if (seconds < 60) return "Sauvé à l'instant"
        if (seconds < 3600) return "Sauvé il y a ${seconds / 60} min"
        val day = java.util.Calendar.getInstance()
        val then = java.util.Calendar.getInstance().apply { timeInMillis = t }
        fun sameDay(a: java.util.Calendar, b: java.util.Calendar) = a.get(java.util.Calendar.YEAR) == b.get(java.util.Calendar.YEAR) &&
            a.get(java.util.Calendar.DAY_OF_YEAR) == b.get(java.util.Calendar.DAY_OF_YEAR)
        if (sameDay(day, then)) return "Sauvé à " + java.text.SimpleDateFormat("HH:mm", java.util.Locale.FRANCE).format(java.util.Date(t))
        day.add(java.util.Calendar.DAY_OF_YEAR, -1)
        if (sameDay(day, then)) return "Sauvé hier"
        return "Sauvé le " + java.text.SimpleDateFormat("d MMM", java.util.Locale.FRANCE).format(java.util.Date(t))
    }
}

@Composable
fun CapsuleTheme(content: @Composable () -> Unit) = MaterialTheme(colorScheme = Capsule.colors, content = content)

/** Small capitals with air between the letters: facts and section titles. */
@Composable
fun SmallCaps(text: String, modifier: Modifier = Modifier, color: Color = Capsule.cream, alpha: Float = 0.55f, maxLines: Int = 2) {
    Text(text.uppercase(), modifier, color = color.copy(alpha = alpha), fontSize = 11.sp, fontWeight = FontWeight.Medium,
        letterSpacing = 1.6.sp, lineHeight = 15.sp, maxLines = maxLines, overflow = TextOverflow.Ellipsis)
}

/** A large heavy title (the screens'). */
@Composable
fun BigTitle(text: String, modifier: Modifier = Modifier, size: Int = 34) {
    Text(text, modifier, color = Capsule.cream, fontSize = size.sp, fontWeight = FontWeight.Black,
        letterSpacing = (-size * 0.03f).sp, lineHeight = (size * 1.1f).sp)
}

/** Pressed things shrink a little (the iPhone's SquishStyle). */
fun Modifier.squish(onClick: () -> Unit): Modifier = composed {
    val source = remember { MutableInteractionSource() }
    val pressed by source.collectIsPressedAsState()
    this.graphicsLayer { val s = if (pressed) 0.95f else 1f; scaleX = s; scaleY = s }
        .clickable(interactionSource = source, indication = null, onClick = onClick)
}

/** A round glass button. */
@Composable
fun GlassCircle(icon: ImageVector, description: String?, size: Int = 44, ink: Color = Capsule.ink, onClick: () -> Unit) {
    Box(Modifier.size(size.dp).squish(onClick)
        .drawBehind {
            drawCircle(Brush.radialGradient(listOf(Color.White.copy(alpha = 0.85f), Color.White.copy(alpha = 0.35f)),
                center = Offset(this.size.width * 0.3f, this.size.height * 0.2f), radius = this.size.width * 0.9f))
            drawCircle(Color.White.copy(alpha = 0.6f), style = Stroke(1.dp.toPx()))
        }, contentAlignment = Alignment.Center) {
        Icon(icon, description, tint = ink, modifier = Modifier.size((size * 0.42f).dp))
    }
}

/** A dark rounded pill: the home screen's smaller links. */
@Composable
fun Pill(icon: ImageVector, title: String, modifier: Modifier = Modifier, onClick: () -> Unit) {
    Row(modifier.height(48.dp).clip(CircleShape).background(Capsule.panel).border(1.dp, Capsule.cream.copy(alpha = 0.08f), CircleShape)
        .squish(onClick).padding(horizontal = 18.dp), verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.Center) {
        Icon(icon, null, tint = Capsule.cream, modifier = Modifier.size(18.dp))
        Spacer(Modifier.width(8.dp))
        Text(title, color = Capsule.cream, fontSize = 15.sp, fontWeight = FontWeight.SemiBold, maxLines = 1)
    }
}

/** A panel card: the warm dark grey, a hairline edge. */
fun Modifier.panel(corner: Int = 28): Modifier = this.clip(RoundedCornerShape(corner.dp)).background(Capsule.panel)
    .border(1.dp, Capsule.cream.copy(alpha = 0.06f), RoundedCornerShape(corner.dp))

/** A light pastel card in a colour. */
fun Modifier.pastel(tint: Color, corner: Int = 28): Modifier =
    this.clip(RoundedCornerShape(corner.dp)).background(Brush.linearGradient(Capsule.pastels(tint)))

// ---- Cartridges

enum class CartridgeKind(val aspect: Float) {
    WIDE(1.62f), TALL(0.92f), CARD(1.12f);

    companion object {
        fun of(game: Game) = when (game.console) { "GBA" -> WIDE; "NDS" -> CARD; else -> TALL }
    }
}

/** The cartridge's outline: our own shapes in the spirit of each console's. */
class CartridgeShape(private val kind: CartridgeKind) : Shape {
    override fun createOutline(size: Size, layoutDirection: LayoutDirection, density: Density): Outline =
        Outline.Generic(path(size.width, size.height))

    fun path(w: Float, h: Float): Path {
        val r = min(w, h) * 0.07f
        return Path().apply {
            when (kind) {
                CartridgeKind.WIDE -> {
                    moveTo(r, 0f)
                    lineTo(w * 0.36f, 0f)
                    quadraticTo(w * 0.5f, h * 0.07f, w * 0.64f, 0f)
                    lineTo(w - r, 0f)
                    quadraticTo(w, 0f, w, r)
                    lineTo(w, h - r * 1.6f)
                    quadraticTo(w, h, w - r * 1.6f, h)
                    lineTo(r * 1.6f, h)
                    quadraticTo(0f, h, 0f, h - r * 1.6f)
                    lineTo(0f, r)
                    quadraticTo(0f, 0f, r, 0f)
                }
                CartridgeKind.TALL -> {
                    val cut = w * 0.12f
                    moveTo(r, 0f)
                    lineTo(w - cut, 0f)
                    lineTo(w, cut)
                    lineTo(w, h - r)
                    quadraticTo(w, h, w - r, h)
                    lineTo(r, h)
                    quadraticTo(0f, h, 0f, h - r)
                    lineTo(0f, r)
                    quadraticTo(0f, 0f, r, 0f)
                }
                CartridgeKind.CARD -> {
                    val step = h * 0.18f
                    val inset = w * 0.04f
                    moveTo(r, 0f)
                    lineTo(w - r, 0f)
                    quadraticTo(w, 0f, w, r)
                    lineTo(w, h - r)
                    quadraticTo(w, h, w - r, h)
                    lineTo(r + inset, h)
                    quadraticTo(inset, h, inset, h - r)
                    lineTo(inset, step)
                    lineTo(0f, step - inset)
                    lineTo(0f, r)
                    quadraticTo(0f, 0f, r, 0f)
                }
            }
            close()
        }
    }
}

/** The phone's tilt (roll, pitch in radians around how it was held), smoothed: the cartridges turn a little with it. */
@Composable
fun rememberTilt(): Pair<() -> Float, () -> Float> {
    val context = LocalContext.current
    val x = remember { mutableFloatStateOf(0f) }
    val y = remember { mutableFloatStateOf(0f) }
    DisposableEffect(Unit) {
        val sm = context.getSystemService(Context.SENSOR_SERVICE) as SensorManager
        val sensor = sm.getDefaultSensor(Sensor.TYPE_GAME_ROTATION_VECTOR) ?: sm.getDefaultSensor(Sensor.TYPE_ROTATION_VECTOR)
        var rest: FloatArray? = null
        val matrix = FloatArray(9)
        val angles = FloatArray(3)
        val listener = object : SensorEventListener {
            override fun onSensorChanged(e: SensorEvent) {
                SensorManager.getRotationMatrixFromVector(matrix, e.values)
                SensorManager.getOrientation(matrix, angles)
                val roll = angles[2]
                val pitch = angles[1]
                val r = rest ?: floatArrayOf(roll, pitch).also { rest = it }
                r[0] += (roll - r[0]) * 0.01f
                r[1] += (pitch - r[1]) * 0.01f
                val tx = (roll - r[0]).coerceIn(-0.35f, 0.35f)
                val ty = (pitch - r[1]).coerceIn(-0.35f, 0.35f)
                val nx = x.floatValue + (tx - x.floatValue) * 0.3f
                val ny = y.floatValue + (ty - y.floatValue) * 0.3f
                if (kotlin.math.abs(nx - x.floatValue) > 0.002f || kotlin.math.abs(ny - y.floatValue) > 0.002f) {
                    x.floatValue = nx
                    y.floatValue = ny
                }
            }
            override fun onAccuracyChanged(s: Sensor?, a: Int) {}
        }
        sensor?.let { sm.registerListener(listener, it, 40_000) }
        onDispose { sm.unregisterListener(listener) }
    }
    return Pair({ x.floatValue }, { y.floatValue })
}

/** A game as a cartridge in its colour, with a label of our own (its name, its console), drawn with some depth;
 * [tilt] turns it a little with the phone. */
@Composable
fun CartridgeFace(game: Game, modifier: Modifier = Modifier, tilt: Pair<() -> Float, () -> Float>? = null) {
    val kind = CartridgeKind.of(game)
    val tint = remember(game) { Capsule.tint(game) }
    val plastic = Capsule.darker(tint, 0.18f)
    val edge = Capsule.darker(tint, 0.5f)
    val shape = remember(kind) { CartridgeShape(kind) }
    BoxWithConstraints(modifier.aspectRatio(kind.aspect * 0.94f)) {
        val density = LocalDensity.current
        val w = maxWidth
        val faceH = w / kind.aspect
        val depth = minOf(w, faceH) * 0.05f
        // Its shadow: a soft dark oval below.
        Box(Modifier.align(Alignment.BottomCenter).fillMaxWidth(0.9f).height(30.dp)
            .background(Brush.radialGradient(listOf(Color.Black.copy(alpha = 0.5f), Color.Transparent))))
        Box(Modifier.width(w).height(faceH + depth).graphicsLayer {
            if (tilt != null) {
                rotationX = -tilt.second() * 22f
                rotationY = tilt.first() * 22f
                cameraDistance = 12 * density.density
            }
        }) {
            // The thickness: the outline repeated downwards in the plastic's dark side.
            for (layer in 0 until 3) {
                Box(Modifier.offset(y = depth * (3 - layer) / 3f).width(w).height(faceH).clip(shape).background(edge))
            }
            Box(Modifier.width(w).height(faceH).clip(shape)
                .background(Brush.verticalGradient(listOf(plastic.copy(alpha = 0.95f), plastic)))) {
                Grip(kind, w, faceH)
                Label(game, kind, tint, w, faceH)
                Box(Modifier.matchParentSize().background(Brush.linearGradient(
                    0f to Color.White.copy(alpha = 0.3f), 0.5f to Color.White.copy(alpha = 0f), 1f to Color.White.copy(alpha = 0.1f))))
            }
            Box(Modifier.width(w).height(faceH).border(1.dp, Color.White.copy(alpha = 0.25f), shape))
        }
    }
}

@Composable
private fun Grip(kind: CartridgeKind, w: androidx.compose.ui.unit.Dp, h: androidx.compose.ui.unit.Dp) {
    when (kind) {
        CartridgeKind.WIDE -> Column(Modifier.offset(x = w * 0.42f, y = h * 0.78f), verticalArrangement = Arrangement.spacedBy(h * 0.025f)) {
            repeat(5) { Box(Modifier.width(w * 0.16f).height(2.dp).clip(CircleShape).background(Color.Black.copy(alpha = 0.16f))) }
        }
        CartridgeKind.TALL -> Column(Modifier.offset(x = w * 0.17f, y = h * 0.04f), verticalArrangement = Arrangement.spacedBy(h * 0.022f)) {
            repeat(5) { Box(Modifier.width(w * 0.5f).height(2.dp).clip(CircleShape).background(Color.Black.copy(alpha = 0.16f))) }
        }
        CartridgeKind.CARD -> {}
    }
}

@Composable
private fun Label(game: Game, kind: CartridgeKind, tint: Color, w: androidx.compose.ui.unit.Dp, h: androidx.compose.ui.unit.Dp) {
    val (x, y, lw, lh) = when (kind) {
        CartridgeKind.WIDE -> listOf(w * 0.07f, h * 0.12f, w * 0.86f, h * 0.6f)
        CartridgeKind.TALL -> listOf(w * 0.09f, h * 0.28f, w * 0.82f, h * 0.62f)
        CartridgeKind.CARD -> listOf(w * 0.12f, h * 0.1f, w * 0.8f, h * 0.62f)
    }
    val corner = minOf(lw, lh) * 0.08f
    val density = LocalDensity.current
    val heightSp = with(density) { lh.toSp() }
    Box(Modifier.offset(x, y).width(lw).height(lh).clip(RoundedCornerShape(corner))
        .background(Brush.linearGradient(Capsule.pastels(tint)))
        .background(Brush.radialGradient(listOf(Color.White.copy(alpha = 0.4f), Color.Transparent),
            center = Offset(with(density) { (lw * 0.85f).toPx() }, with(density) { (lh * 0.1f).toPx() }),
            radius = with(density) { (lw * 0.7f).toPx() })), contentAlignment = Alignment.BottomStart) {
        Column(Modifier.padding(lh * 0.1f)) {
            Text(Capsule.platform(game).uppercase(), color = Capsule.ink.copy(alpha = 0.7f),
                fontSize = max(7f, heightSp.value * 0.07f).sp, fontWeight = FontWeight.SemiBold, letterSpacing = 1.2.sp, maxLines = 1)
            val size = heightSp.value * (if (game.title.length > 18) 0.17f else 0.22f)
            Text(game.title, style = TextStyle(color = Color(0xFF100F0D), fontSize = size.sp, fontWeight = FontWeight.Black,
                letterSpacing = (-0.6).sp, lineHeight = (size * 1.05f).sp), maxLines = 2, overflow = TextOverflow.Ellipsis)
        }
    }
}
