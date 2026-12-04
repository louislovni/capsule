package app.capsule.android

import android.content.Context
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.ImageShader
import androidx.compose.ui.graphics.ShaderBrush
import androidx.compose.ui.graphics.TileMode
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/** The home screen's background, as on the PC and the iPhone: a dark gradient drifting slowly, a light from the top
 *  right, a shade from the bottom left, and a grain over it all. Auto takes the first game's colour, darkened. */
enum class Backdrop(val title: String) {
    AUTO("Auto"), MINUIT("Minuit"), BRAISE("Braise"), FORET("Forêt"), AMETHYSTE("Améthyste"), ARDOISE("Ardoise");

    fun stops(tint: Color?): List<Color> = when (this) {
        AUTO -> {
            val t = tint ?: Color(0.45f, 0.5f, 0.85f)
            fun c(k: Float) = Color(t.red * k, t.green * k, t.blue * k)
            listOf(c(0.12f), c(0.36f), Color(0.17f, 0.11f, 0.28f), c(0.14f))
        }
        MINUIT -> listOf(Color(0xFF0B0F24), Color(0xFF1C2552), Color(0xFF2C1C4F), Color(0xFF0D1430))
        BRAISE -> listOf(Color(0xFF1A0A09), Color(0xFF4D1A12), Color(0xFF33102A), Color(0xFF1D0D08))
        FORET -> listOf(Color(0xFF06130E), Color(0xFF0F3D2D), Color(0xFF11313D), Color(0xFF07160F))
        AMETHYSTE -> listOf(Color(0xFF130A1E), Color(0xFF3B1758), Color(0xFF1C1543), Color(0xFF150A21))
        ARDOISE -> listOf(Color(0xFF0D0F12), Color(0xFF262C35), Color(0xFF1A1F27), Color(0xFF0F1114))
    }

    companion object {
        private const val KEY = "backdrop"
        fun load(context: Context): Backdrop =
            runCatching { valueOf(context.getSharedPreferences("capsule", Context.MODE_PRIVATE).getString(KEY, null) ?: "AUTO") }
                .getOrDefault(AUTO)
        fun save(context: Context, b: Backdrop) {
            context.getSharedPreferences("capsule", Context.MODE_PRIVATE).edit().putString(KEY, b.name).apply()
        }

        /** A grey noise tile, made once. */
        val grain: ImageBitmap by lazy {
            val side = 128
            val px = IntArray(side * side)
            var seed = 0x9E3779B9.toInt()
            for (i in px.indices) {
                seed = seed xor (seed shl 13); seed = seed xor (seed ushr 17); seed = seed xor (seed shl 5)
                val v = seed and 0xFF
                px[i] = (0xFF shl 24) or (v shl 16) or (v shl 8) or v
            }
            android.graphics.Bitmap.createBitmap(px, side, side, android.graphics.Bitmap.Config.ARGB_8888).asImageBitmap()
        }
    }
}

/** The backdrop behind its content. */
fun Modifier.backdrop(b: Backdrop, tint: Color?, drift: Float): Modifier = this.drawBehind {
    val stops = b.stops(tint)
    val w = size.width
    val h = size.height
    val shift = (drift - 0.5f) * w * 0.4f
    drawRect(Brush.linearGradient(stops, start = Offset(-w * 0.1f + shift, 0f), end = Offset(w * 1.1f + shift, h)))
    drawRect(Brush.radialGradient(listOf(Color.White.copy(alpha = 0.09f), Color.Transparent), center = Offset(w * 0.85f, h * 0.04f), radius = w * 1.1f))
    drawRect(Brush.radialGradient(listOf(Color.Black.copy(alpha = 0.45f), Color.Transparent), center = Offset(0f, h), radius = w * 1.3f))
    drawRect(ShaderBrush(ImageShader(Backdrop.grain, TileMode.Repeated, TileMode.Repeated)), alpha = 0.13f, blendMode = BlendMode.Screen)
}

/** The slow drift, 0 to 1 and back over 18 s. */
@Composable
fun rememberDrift(): Float {
    val t = rememberInfiniteTransition(label = "drift")
    val v by t.animateFloat(0f, 1f, infiniteRepeatable(tween(18000, easing = LinearEasing), RepeatMode.Reverse), label = "drift")
    return v
}

/** The theme's swatches, in a row. */
@Composable
fun BackdropPicker(current: Backdrop, tint: Color?, pick: (Backdrop) -> Unit) {
    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(26.dp)).background(Color.Black.copy(alpha = 0.26f))
        .border(1.dp, Color.White.copy(alpha = 0.08f), RoundedCornerShape(26.dp)).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            SmallCaps("Thème", Modifier.weight(1f), alpha = 0.6f)
            Text(current.title, color = Capsule.cream, fontSize = 13.sp, fontWeight = FontWeight.SemiBold)
        }
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            for (b in Backdrop.values()) {
                Box(Modifier.size(48.dp).semantics { contentDescription = b.title; role = Role.Button; selected = b == current }
                    .squish { pick(b) }, contentAlignment = Alignment.Center) {
                    if (b == current) Box(Modifier.size(48.dp).border(2.5.dp, Capsule.cream, CircleShape))
                    Box(Modifier.size(38.dp).clip(CircleShape).background(Brush.linearGradient(b.stops(tint)))
                        .border(1.dp, Color.White.copy(alpha = 0.14f), CircleShape), contentAlignment = Alignment.Center) {
                        if (b == Backdrop.AUTO) Text("A", color = Capsule.cream.copy(alpha = 0.85f), fontSize = 13.sp, fontWeight = FontWeight.Bold)
                    }
                }
            }
        }
    }
}
