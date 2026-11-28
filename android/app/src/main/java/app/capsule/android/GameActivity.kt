package app.capsule.android

import android.app.Activity
import android.content.res.Configuration
import android.graphics.Bitmap
import android.graphics.Color as AColor
import android.os.Bundle
import android.view.WindowManager
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.FastForward
import androidx.compose.material.icons.filled.Menu
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.ListItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.SegmentedButton
import androidx.compose.material3.SegmentedButtonDefaults
import androidx.compose.material3.SingleChoiceSegmentedButtonRow
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import java.io.File

/** A game on screen: the picture, the Capsule card with the controller (upright) or the controller over the picture
 * (sideways), the menu (save states, speed, sound in fast-forward, quit). */
class GameActivity : ComponentActivity() {
    private lateinit var session: EmulatorSession
    private var tint by mutableIntStateOf(AColor.rgb(120, 170, 140))

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        WindowInsetsControllerCompat(window, window.decorView).apply {
            hide(WindowInsetsCompat.Type.systemBars())
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
        val library = GameLibrary(this)
        val path = intent.getStringExtra(EXTRA_ROM) ?: return finish()
        val game = library.games().firstOrNull { it.file.path == path }
            ?: Game(File(path), File(path).nameWithoutExtension, if (path.endsWith(".nds", true)) "NDS" else "GBA", "")
        val prefs = getSharedPreferences("capsule", MODE_PRIVATE)
        session = EmulatorSession(this, game, library)
        session.ffSound = prefs.getBoolean("ffSound", true)
        session.onError = { why ->
            Toast.makeText(this, why, Toast.LENGTH_LONG).show()
            finish()
        }
        session.onNotice = { Toast.makeText(this, it, Toast.LENGTH_SHORT).show() }
        var frames = 0
        val screen = ScreenView(this)
        session.onFrame = { bmp ->
            screen.show(bmp)
            if (++frames % 30 == 1) tint = average(bmp)
        }
        screen.onPointer = { down, x, y -> session.setPointer(down, x, y) }
        val pad = CapsulePadView(this)
        pad.onKeys = { session.setKeys(it) }

        setContent {
            MaterialTheme(colorScheme = darkColorScheme()) {
                GameScreen(game, screen, pad, prefs)
            }
        }
    }

    @Composable
    private fun GameScreen(game: Game, screen: ScreenView, pad: CapsulePadView, prefs: android.content.SharedPreferences) {
        var menu by remember { mutableStateOf(false) }
        var started by remember { mutableStateOf(false) }
        var speed by remember { mutableIntStateOf(1) }
        val landscape = LocalConfiguration.current.orientation == Configuration.ORIENTATION_LANDSCAPE
        val density = LocalDensity.current
        pad.accent = accent(tint)
        BackHandler { menu = true }

        fun panelFor(w: Int, h: Int): String = with(density) { "${w.toDp().value.toInt()}x${h.toDp().value.toInt()}" }

        Box(Modifier.fillMaxSize().background(Color.Black)) {
            if (landscape) {
                AndroidView({ screen }, Modifier.fillMaxSize().onSizeChanged {
                    val p = panelFor(it.width, it.height)
                    if (!started) { started = true; session.start(p) } else session.setPanel(p)
                })
                AndroidView({ pad }, Modifier.fillMaxSize().navigationBarsPadding().padding(8.dp))
                SmallButtons(Modifier.align(Alignment.TopEnd).padding(12.dp), speed, { speed = next(speed) }, { menu = true })
            } else {
                Column(Modifier.fillMaxSize()) {
                    Box(Modifier.fillMaxWidth().statusBarsPadding()) {
                        val tall = LocalConfiguration.current.screenWidthDp * (if (game.isDS) 3 else 2) / (if (game.isDS) 4 else 3)
                        AndroidView({ screen }, Modifier.fillMaxWidth().height(tall.dp)
                            .onSizeChanged {
                                val p = panelFor(it.width, it.height)
                                if (!started) { started = true; session.start(p) } else session.setPanel(p)
                            })
                    }
                    Box(Modifier.fillMaxWidth().weight(1f).padding(top = 8.dp)
                        .background(Brush.linearGradient(stops(tint)), RoundedCornerShape(topStart = 34.dp, topEnd = 34.dp))) {
                        Column(Modifier.fillMaxSize().navigationBarsPadding()) {
                            Row(Modifier.fillMaxWidth().padding(start = 22.dp, end = 12.dp, top = 18.dp),
                                verticalAlignment = Alignment.CenterVertically) {
                                Column(Modifier.weight(1f)) {
                                    Text(game.title, color = INK, fontSize = 20.sp, fontWeight = FontWeight.Bold, maxLines = 1)
                                    Text(game.console + if (speed > 1) "  ·  x$speed" else "", color = INK.copy(alpha = 0.6f),
                                        fontSize = 12.sp, fontWeight = FontWeight.SemiBold, letterSpacing = 1.5.sp)
                                }
                                SmallButtons(Modifier, speed, { speed = next(speed) }, { menu = true })
                            }
                            AndroidView({ pad }, Modifier.fillMaxWidth().weight(1f).padding(bottom = 16.dp, top = 8.dp))
                        }
                    }
                }
            }
        }
        session.speed = speed
        if (menu) GameMenu(game, prefs, speed, { speed = it }) { menu = false }
    }

    @Composable
    private fun SmallButtons(modifier: Modifier, speed: Int, onSpeed: () -> Unit, onMenu: () -> Unit) {
        Row(modifier, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            IconButton(onClick = onSpeed, modifier = Modifier.size(44.dp)
                .background(Color.White.copy(alpha = if (speed > 1) 0.75f else 0.45f), CircleShape)) {
                Icon(Icons.Filled.FastForward, "Vitesse", tint = INK)
            }
            IconButton(onClick = onMenu, modifier = Modifier.size(44.dp).background(Color.White.copy(alpha = 0.45f), CircleShape)) {
                Icon(Icons.Filled.Menu, "Menu", tint = INK)
            }
        }
    }

    @OptIn(ExperimentalMaterial3Api::class)
    @Composable
    private fun GameMenu(game: Game, prefs: android.content.SharedPreferences, speed: Int, setSpeed: (Int) -> Unit,
                         close: () -> Unit) {
        var ffSound by remember { mutableStateOf(session.ffSound) }
        ModalBottomSheet(onDismissRequest = close) {
            Column(Modifier.padding(bottom = 24.dp)) {
                Text(game.title, Modifier.padding(horizontal = 24.dp, vertical = 8.dp), fontSize = 18.sp, fontWeight = FontWeight.Bold)
                ListItem(headlineContent = { Text("Sauvegarder l'état") },
                    modifier = Modifier.clickableRow { session.saveState(); close() })
                ListItem(headlineContent = { Text("Charger l'état") },
                    supportingContent = { if (!session.hasState()) Text("Aucun état sauvegardé") },
                    modifier = Modifier.clickableRow { session.loadState(); close() })
                HorizontalDivider()
                Text("Vitesse", Modifier.padding(horizontal = 24.dp, vertical = 8.dp), fontWeight = FontWeight.SemiBold)
                SingleChoiceSegmentedButtonRow(Modifier.fillMaxWidth().padding(horizontal = 24.dp)) {
                    val speeds = listOf(1, 2, 4)
                    speeds.forEachIndexed { i, s ->
                        SegmentedButton(selected = speed == s, onClick = { setSpeed(s) },
                            shape = SegmentedButtonDefaults.itemShape(i, speeds.size)) { Text("x$s") }
                    }
                }
                ListItem(headlineContent = { Text("Son en accéléré") },
                    supportingContent = { Text("La musique et les bruitages à vitesse normale") },
                    trailingContent = { Switch(ffSound, { ffSound = it; session.ffSound = it; prefs.edit().putBoolean("ffSound", it).apply() }) })
                HorizontalDivider()
                ListItem(headlineContent = { Text("Quitter le jeu") },
                    leadingContent = { Icon(Icons.Filled.Close, null) },
                    modifier = Modifier.clickableRow { close(); quit() })
                Spacer(Modifier.height(8.dp))
            }
        }
    }

    private fun quit() {
        session.stop()
        finish()
    }

    override fun onPause() {
        super.onPause()
        if (!::session.isInitialized) return
        session.paused = true
        session.perform { Native.flushSave(it) }
    }

    override fun onResume() {
        super.onResume()
        if (!::session.isInitialized) return
        session.paused = false
    }

    override fun onDestroy() {
        if (!::session.isInitialized) { super.onDestroy(); return }
        session.stop()
        super.onDestroy()
    }

    companion object {
        const val EXTRA_ROM = "rom"
        val INK = Color(0xFF18241D)

        fun next(speed: Int) = when (speed) { 1 -> 2; 2 -> 4; else -> 1 }

        /** The picture's average colour, its middle sampled. */
        fun average(b: Bitmap): Int {
            var r = 0L; var g = 0L; var bl = 0L; var n = 0
            val stepX = maxOf(1, b.width / 16)
            val stepY = maxOf(1, b.height / 12)
            var y = stepY / 2
            while (y < b.height) {
                var x = stepX / 2
                while (x < b.width) {
                    val c = b.getPixel(x, y)
                    r += AColor.red(c); g += AColor.green(c); bl += AColor.blue(c); n++
                    x += stepX
                }
                y += stepY
            }
            return if (n == 0) AColor.GRAY else AColor.rgb((r / n).toInt(), (g / n).toInt(), (bl / n).toInt())
        }

        private fun hsv(c: Int) = FloatArray(3).also { AColor.colorToHSV(c, it) }

        /** Four pastel stops around the picture's colour, a little apart in hue (the iPhone's CardColors.stops). */
        fun stops(c: Int): List<Color> {
            val (h, s, _) = hsv(c).let { Triple(it[0], it[1], it[2]) }
            val sat = s.coerceIn(0.18f, 0.5f)
            fun pastel(dh: Float, light: Float): Color {
                var hue = h + dh * 360f
                if (hue < 0) hue += 360f
                if (hue >= 360) hue -= 360f
                val base = AColor.HSVToColor(floatArrayOf(hue, sat, 0.82f))
                return Color(AColor.red(base) / 255f * (1 - light) + light, AColor.green(base) / 255f * (1 - light) + light,
                    AColor.blue(base) / 255f * (1 - light) + light)
            }
            return listOf(pastel(-0.04f, 0.3f), pastel(0.03f, 0.5f), pastel(0.12f, 0.42f), pastel(0f, 0.36f))
        }

        /** The strong colour (A's). */
        fun accent(c: Int): Int {
            val v = hsv(c)
            return AColor.HSVToColor(floatArrayOf(v[0], v[1].coerceIn(0.3f, 0.6f), 0.38f))
        }
    }
}

/** A row the whole of which is tappable. */
fun Modifier.clickableRow(onClick: () -> Unit): Modifier = this.clickable(onClick = onClick)
