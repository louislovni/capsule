package app.capsule.android

import android.app.Activity
import android.content.res.Configuration
import android.graphics.Bitmap
import android.graphics.Color as AColor
import android.os.Bundle
import android.view.InputDevice
import android.view.InputEvent
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.WindowManager
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.statusBars
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.MoreHoriz
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.foundation.clickable
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Slider
import androidx.compose.material3.TextButton
import androidx.compose.runtime.key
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
    private lateinit var settings: Settings
    private lateinit var screenView: ScreenView
    private var paused = false
    private var tint by mutableIntStateOf(AColor.rgb(120, 170, 140))
    /** The assistant: its latest read, whether it's open and on which member. */
    private var assist by mutableStateOf<Assist.Data?>(null)
    private var assistOpen by mutableStateOf(false)
    private var assistMon by mutableIntStateOf(0)
    private var assistTab by mutableIntStateOf(0)
    private var assistMap by mutableStateOf<android.graphics.Bitmap?>(null)
    private var teamStrip by mutableStateOf(true)
    private var capsuleHud by mutableStateOf(true)
    private var hudLook by mutableStateOf(HudLook())
    /** The buttons held on the screen's controller and on a game controller (a Bluetooth / USB pad). */
    private var padKeys = 0
    private var gamepadKeys = 0
    private var is3DS = false

    /** A game controller connected (Bluetooth / USB): no buttons on the screen, their room the picture's. */
    private var padConnected by mutableStateOf(false)
    private val inputManager by lazy { getSystemService(android.content.Context.INPUT_SERVICE) as android.hardware.input.InputManager }
    private val deviceListener = object : android.hardware.input.InputManager.InputDeviceListener {
        override fun onInputDeviceAdded(deviceId: Int) = checkPads()
        override fun onInputDeviceRemoved(deviceId: Int) = checkPads()
        override fun onInputDeviceChanged(deviceId: Int) = checkPads()
    }

    private fun checkPads() {
        padConnected = InputDevice.getDeviceIds().any { id ->
            val d = InputDevice.getDevice(id) ?: return@any false
            !d.isVirtual && ((d.sources and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
                (d.sources and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK)
        }
    }

    private fun gamepadKey(code: Int): Int = when (code) {
        KeyEvent.KEYCODE_BUTTON_A -> Native.KEY_A
        KeyEvent.KEYCODE_BUTTON_B -> Native.KEY_B
        KeyEvent.KEYCODE_BUTTON_X -> Native.KEY_X
        KeyEvent.KEYCODE_BUTTON_Y -> Native.KEY_Y
        KeyEvent.KEYCODE_BUTTON_L1 -> Native.KEY_L
        KeyEvent.KEYCODE_BUTTON_R1 -> Native.KEY_R
        KeyEvent.KEYCODE_BUTTON_L2 -> Native.KEY_L2
        KeyEvent.KEYCODE_BUTTON_R2 -> Native.KEY_R2
        KeyEvent.KEYCODE_BUTTON_START -> Native.KEY_START
        KeyEvent.KEYCODE_BUTTON_SELECT -> Native.KEY_SELECT
        KeyEvent.KEYCODE_BUTTON_THUMBR -> Native.KEY_R3
        KeyEvent.KEYCODE_DPAD_UP -> Native.KEY_UP
        KeyEvent.KEYCODE_DPAD_DOWN -> Native.KEY_DOWN
        KeyEvent.KEYCODE_DPAD_LEFT -> Native.KEY_LEFT
        KeyEvent.KEYCODE_DPAD_RIGHT -> Native.KEY_RIGHT
        else -> 0
    }

    private fun fromGamepad(event: InputEvent) =
        (event.source and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
            (event.source and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        val k = gamepadKey(event.keyCode)
        if (k != 0 && fromGamepad(event)) {
            gamepadKeys = if (event.action == KeyEvent.ACTION_DOWN) gamepadKeys or k else gamepadKeys and k.inv()
            session.setKeys(padKeys or gamepadKeys)
            return true
        }
        return super.dispatchKeyEvent(event)
    }

    // A game controller's sticks and triggers: on a 3DS game the circle pad and the C-stick, elsewhere the cross.
    private var axisKeys = 0

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        if (!fromGamepad(event) || event.action != MotionEvent.ACTION_MOVE) return super.dispatchGenericMotionEvent(event)
        fun axis(a: Int): Float = event.getAxisValue(a).let { if (kotlin.math.abs(it) < 0.15f) 0f else it }
        val x = axis(MotionEvent.AXIS_X)
        val y = axis(MotionEvent.AXIS_Y)
        val hx = event.getAxisValue(MotionEvent.AXIS_HAT_X)
        val hy = event.getAxisValue(MotionEvent.AXIS_HAT_Y)
        var k = 0
        if (hx < -0.5f) k = k or Native.KEY_LEFT
        if (hx > 0.5f) k = k or Native.KEY_RIGHT
        if (hy < -0.5f) k = k or Native.KEY_UP
        if (hy > 0.5f) k = k or Native.KEY_DOWN
        if (maxOf(axis(MotionEvent.AXIS_LTRIGGER), axis(MotionEvent.AXIS_BRAKE)) > 0.5f) k = k or Native.KEY_L2
        if (maxOf(axis(MotionEvent.AXIS_RTRIGGER), axis(MotionEvent.AXIS_GAS)) > 0.5f) k = k or Native.KEY_R2
        if (is3DS) {
            session.setAnalog(0, x, y)
            session.setAnalog(1, axis(MotionEvent.AXIS_Z), axis(MotionEvent.AXIS_RZ))
        } else {
            session.setAnalog(1, axis(MotionEvent.AXIS_Z), axis(MotionEvent.AXIS_RZ)) // LOOK AROUND (EXPAND)
            if (x < -0.5f) k = k or Native.KEY_LEFT
            if (x > 0.5f) k = k or Native.KEY_RIGHT
            if (y < -0.5f) k = k or Native.KEY_UP
            if (y > 0.5f) k = k or Native.KEY_DOWN
        }
        gamepadKeys = (gamepadKeys and axisKeys.inv()) or k
        axisKeys = k
        session.setKeys(padKeys or gamepadKeys)
        return true
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        inputManager.registerInputDeviceListener(deviceListener, null)
        checkPads()
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        WindowInsetsControllerCompat(window, window.decorView).apply {
            hide(WindowInsetsCompat.Type.systemBars())
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
        val library = GameLibrary(this)
        val path = intent.getStringExtra(EXTRA_ROM) ?: return finish()
        val game = library.games().firstOrNull { it.file.path == path }
            ?: Game(File(path), File(path).nameWithoutExtension, when {
                path.endsWith(".nds", true) -> "NDS"
                File(path).extension.lowercase() in GameLibrary.THREE_DS -> "3DS"
                else -> "GBA"
            }, "")
        val prefs = getSharedPreferences("capsule", MODE_PRIVATE)
        settings = Settings(this)
        session = EmulatorSession(this, game, library)
        session.ffSound = settings.ffSound
        session.ffSprites = settings.ffSprites
        session.onError = { why ->
            Toast.makeText(this, why, Toast.LENGTH_LONG).show()
            finish()
        }
        session.onNotice = { Toast.makeText(this, it, Toast.LENGTH_SHORT).show() }
        session.onAssist = { assist = it }
        session.onAssistMap = { assistMap = it }
        session.onAssistRequest = { tab, slot -> assistTab = tab; assistMon = slot; assistOpen = true }
        teamStrip = settings.teamStrip
        capsuleHud = settings.capsuleHud
        hudLook = settings.hudLook
        session.setCapsuleHud(capsuleHud)
        var frames = 0
        val screen = ScreenView(this)
        screen.look = settings.screenLook
        screenView = screen
        session.onFrame = { bmp ->
            screen.show(bmp)
            if (++frames % 30 == 1) tint = average(bmp)
        }
        screen.onPointer = { down, x, y -> session.setPointer(down, x, y) }
        val pad = CapsulePadView(this)
        pad.onKeys = { padKeys = it; session.setKeys(padKeys or gamepadKeys) }
        // a 3DS game: the pad is its circle pad
        pad.stickMode = game.is3DS
        pad.onStick = { x, y -> session.setAnalog(0, x, y) }
        is3DS = game.is3DS

        setContent {
            CapsuleTheme {
                GameScreen(game, screen, pad, prefs)
            }
        }
    }

    @Composable
    private fun GameScreen(game: Game, screen: ScreenView, pad: CapsulePadView, prefs: android.content.SharedPreferences) {
        var menu by remember { mutableStateOf(false) }
        var started by remember { mutableStateOf(false) }
        var speed by remember { mutableIntStateOf(1) }
        var skin by remember { mutableStateOf(settings.padSkin) }
        var editing by remember { mutableStateOf(false) }
        val landscape = LocalConfiguration.current.orientation == Configuration.ORIENTATION_LANDSCAPE
        val density = LocalDensity.current
        pad.accent = accent(tint)
        if (pad.skin != (if (landscape) "plain" else skin)) pad.skin = if (landscape) "plain" else skin
        pad.onDark = landscape || skin == "plain"
        pad.editing = editing
        // A friend asking to join this game (Friends.kt).
        Friends.incoming.value?.let { r ->
            androidx.compose.material3.AlertDialog(onDismissRequest = {}, containerColor = Capsule.panel,
                title = { Text("${r.fromName} veut te rejoindre") },
                text = { Text(if (r.already) "Sur ${r.game}. Il te rejoint dans ta partie."
                    else "Sur ${r.game}. Vos deux parties seront associées pour jouer à deux : vous vous verrez sur la carte.") },
                confirmButton = { androidx.compose.material3.TextButton({ Friends.answer(true) }) { Text("Accepter") } },
                dismissButton = { androidx.compose.material3.TextButton({ Friends.answer(false) }) { Text("Refuser") } })
        }
        BackHandler { if (editing) editing = false else menu = true }

        var panel by remember { mutableStateOf("") }
        LaunchedEffect(panel) {
            if (panel.isEmpty()) return@LaunchedEffect
            if (!started) { started = true; session.start(panel) } else session.setPanel(panel)
        }

        BoxWithConstraints(Modifier.fillMaxSize().background(Color.Black)) {
            val wPx = constraints.maxWidth
            val hPx = constraints.maxHeight
            val d = density.density
            val topInset = maxOf(WindowInsets.displayCutout.getTop(density), WindowInsets.statusBars.getTop(density))
            val bottomInset = WindowInsets.navigationBars.getBottom(density)
            val plain = skin == "plain"
            pad.portraitPlain = !landscape && plain
            if (landscape) {
                // Sideways: the picture on the whole screen, the controller over it.
                screen.align = 0
                panel = "${wPx}x$hPx"
                AndroidView({ screen }, Modifier.fillMaxSize())
                if (!padConnected) AndroidView({ pad }, Modifier.fillMaxSize().navigationBarsPadding().padding(8.dp))
                SmallButtons(Modifier.align(Alignment.TopEnd).padding(12.dp), speed, { speed = next(speed) }, { menu = true })
            } else if (plain) {
                // Upright, the iPhone's plain look (GameView.portraitLayout): the picture from the top of the screen, the
                // controls in their zone below over a shade; PokeDaisy is told the part clear of them, and a GBA / Game Boy
                // canvas runs on under them to the bottom edge (EmulatorSession.tallCanvas).
                val zone = if (padConnected) 64f * d else ((hPx / d) * 0.42f).coerceIn(300f, 380f) * d
                val areaH = (hPx - zone - bottomInset).coerceAtLeast(100f * d)
                panel = if (game.hasTouch) {
                    screen.align = 2
                    "${wPx}x$hPx:${areaH.toInt()}:$topInset"
                } else {
                    val gba = game.console == "GBA"
                    val gw = if (gba) 240 else 160
                    val gh = if (gba) 160 else 144
                    val scale = maxOf(wPx / gw, 1)
                    val half = gh * scale / 2f
                    val middle = maxOf(areaH - half - 4 * scale, topInset + half)
                    val tall = 2 * (hPx - middle)
                    val hidden = tall - hPx
                    val hudTop = maxOf(topInset - 20 * d, 10 * d)
                    screen.align = 1
                    screen.canvasHeight = tall.toInt()
                    "${wPx}x${tall.toInt()}:${(hudTop + hidden).toInt()}:${(areaH + hidden).toInt()}"
                }
                AndroidView({ screen }, Modifier.fillMaxSize())
                Column(Modifier.fillMaxSize()) {
                    Spacer(Modifier.height(with(density) { areaH.toDp() }))
                    Box(Modifier.fillMaxWidth().weight(1f)
                        .background(Brush.verticalGradient(0f to Color.Black.copy(alpha = 0.25f), 0.3f to Color.Black.copy(alpha = 0.45f),
                            1f to Color.Black.copy(alpha = 0.65f)))) {
                        if (!padConnected) AndroidView({ pad }, Modifier.fillMaxSize().padding(top = 10.dp, bottom = 14.dp + with(density) { bottomInset.toDp() }))
                        PlainToolbar(Modifier.align(Alignment.TopCenter).padding(top = 10.dp), speed, { speed = next(speed) }, { menu = true })
                    }
                }
            } else {
                // Upright, the Capsule card (GameView.capsuleLayout): the picture centred in the black above, the card below.
                val cardH = if (padConnected) 96f else ((hPx / d) * 0.51f).coerceIn(400f, 440f)
                Column(Modifier.fillMaxSize()) {
                    Box(Modifier.fillMaxWidth().weight(1f).padding(top = with(density) { topInset.toDp() })
                        .onSizeChanged { screen.align = 0; panel = "${it.width}x${it.height}" }) {
                        AndroidView({ screen }, Modifier.fillMaxSize())
                    }
                    Spacer(Modifier.height(5.dp))
                    Box(Modifier.fillMaxWidth().height(cardH.dp).padding(horizontal = 5.dp)
                        .background(Brush.linearGradient(stops(tint)), RoundedCornerShape(34.dp))) {
                        Column(Modifier.fillMaxSize().padding(bottom = with(density) { bottomInset.toDp() })) {
                            Row(Modifier.fillMaxWidth().padding(start = 22.dp, end = 12.dp, top = 18.dp),
                                verticalAlignment = Alignment.CenterVertically) {
                                Column(Modifier.weight(1f)) {
                                    Text(game.title, color = INK, fontSize = 20.sp, fontWeight = FontWeight.Bold, maxLines = 1)
                                    Text(game.console + if (speed > 1) "  ·  x$speed" else "", color = INK.copy(alpha = 0.6f),
                                        fontSize = 12.sp, fontWeight = FontWeight.SemiBold, letterSpacing = 1.5.sp)
                                }
                                SmallButtons(Modifier, speed, { speed = next(speed) }, { menu = true })
                            }
                            if (!padConnected) AndroidView({ pad }, Modifier.fillMaxWidth().weight(1f).padding(bottom = 16.dp, top = 8.dp))
                        }
                    }
                    Spacer(Modifier.height(5.dp))
                }
            }
            // The assistant's team in small, top left of the picture.
            val data = assist
            if (teamStrip && data != null && (data.team.isNotEmpty() || data.foe != null) && !editing) {
                TeamStrip(data, hudLook, Modifier.align(Alignment.TopStart).padding(start = 8.dp,
                    top = with(density) { topInset.toDp() } + 6.dp)) { assistTab = 0; assistMon = it; assistOpen = true }
            }
            // Capsule's HUD, in the player's corner: the map and the buttons (the core's HUD hidden while it's on).
            if (capsuleHud && data != null && !editing) {
                val look = hudLook
                val corner = when (look.corner) { 1 -> Alignment.TopStart; 2 -> Alignment.BottomEnd; 3 -> Alignment.BottomStart; else -> Alignment.TopEnd }
                CapsuleHud(data, assistMap, look, Modifier.align(corner).padding(horizontal = 8.dp)
                    .padding(top = if (look.top) with(density) { topInset.toDp() } + (if (look.corner == 1 && teamStrip) (64 * look.size).dp else 6.dp) else 0.dp,
                        bottom = if (look.top) 0.dp else 150.dp),
                    open = { tab -> assistTab = tab; assistMon = 0; assistOpen = true }, pc = { session.hudAction(1) })
            }
            if (editing) PadEditor(pad, game, Modifier.align(Alignment.TopCenter).statusBarsPadding().padding(top = 16.dp)) { editing = false }
        }
        session.speed = speed
        session.paused = editing || paused || assistOpen
        if (assistOpen) {
            LaunchedEffect(Unit) { session.refreshAssist() } // the latest read and the map, with the game waiting
            AssistantSheet(assist, assistMap, assistMon, assistTab, zoneAt = { x, y, done -> session.assistZone(x, y, done) }) { assistOpen = false; assistTab = 0 }
        }
        if (menu) GameMenu(game, speed, { speed = it }, skin, { skin = it; settings.padSkin = it }, { menu = false; editing = true }) { menu = false }
    }

    /** ÉVÉNEMENTS: the old distribution events of a GBA game (pd_events.inc): each one's ticket in the bag with the
     * ferry's flag, as the distribution did; the trip is the game's (its port, after the League). */
    @Composable
    private fun EventsPage(back: () -> Unit) {
        var json by remember { mutableStateOf<org.json.JSONObject?>(null) }
        var loaded by remember { mutableStateOf(false) }
        var message by remember { mutableStateOf<String?>(null) }
        val ui = remember { android.os.Handler(android.os.Looper.getMainLooper()) }
        fun reload() = session.perform { core ->
            val s = Native.events(core)
            ui.post { json = s?.let { runCatching { org.json.JSONObject(it) }.getOrNull() }; loaded = true }
        }
        LaunchedEffect(Unit) { reload() }
        ListItem(headlineContent = { Text("‹  Événements", fontWeight = FontWeight.Bold, fontSize = 18.sp) },
            modifier = Modifier.clickableRow { back() })
        val list = json?.optJSONArray("events")
        val ready = json?.optBoolean("ready") == true
        when {
            !loaded -> Text("…", Modifier.padding(24.dp))
            list == null || list.length() == 0 -> Text("Pas d'événement pour ce jeu (les jeux GBA d'origine de la 3e génération et Platine en ont).",
                Modifier.padding(horizontal = 24.dp, vertical = 8.dp), color = Color.Gray)
            else -> {
                for (i in 0 until list.length()) {
                    val e = list.getJSONObject(i)
                    ListItem(headlineContent = { Text(e.optString("monster"), fontWeight = FontWeight.SemiBold) },
                        supportingContent = { Text(e.optString("item") + "\n" + e.optString("where") + " · " + e.optString("when")) },
                        trailingContent = {
                            if (e.optBoolean("have")) Text("✓ Reçu", color = Color(0xFF81C784))
                            else TextButton({
                                val id = e.optInt("id")
                                session.perform { core ->
                                    val r = Native.eventGive(core, id)
                                    ui.post {
                                        message = when (r) {
                                            0 -> e.optString("item") + " reçu. " + e.optString("where") + "."
                                            1 -> "Tu l'as déjà."
                                            3 -> "Ta poche d'objets rares est pleine."
                                            2 -> "Pas maintenant : reviens en te promenant, hors d'un combat ou d'un menu."
                                            else -> "Ce jeu n'a pas cet événement."
                                        }
                                        reload()
                                    }
                                }
                            }, enabled = ready) { Text("Recevoir") }
                        })
                }
                Text(if (ready) "L'objet arrive dans ton sac (objets rares). Sauvegarde ensuite dans le jeu pour le garder."
                     else "Reviens ici hors d'un combat, une fois la partie lancée.",
                    Modifier.padding(horizontal = 24.dp, vertical = 8.dp), color = Color.Gray, fontSize = 13.sp)
                message?.let { Text(it, Modifier.padding(horizontal = 24.dp, vertical = 4.dp)) }
            }
        }
    }

    /** PERSONNALISER LES BOUTONS' panel: the group picked (or tapped on the controller), its size, back to the skin's. */
    @Composable
    private fun PadEditor(pad: CapsulePadView, game: Game, modifier: Modifier, done: () -> Unit) {
        var group by remember { mutableStateOf(pad.selected) }
        var scale by remember(group) { mutableStateOf(pad.selectedScale) }
        pad.onSelected = { group = it }
        Column(modifier.padding(horizontal = 16.dp).fillMaxWidth()
            .background(Color(0xE6202622), RoundedCornerShape(18.dp)).padding(14.dp)) {
            Text("Glisse un groupe de boutons pour le déplacer", color = Color.White.copy(alpha = 0.7f), fontSize = 13.sp)
            Row(Modifier.padding(vertical = 6.dp), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                for (g in PadLayout.Group.entries) {
                    val on = g == group
                    Text(g.title, Modifier.background(if (on) Color.White else Color.White.copy(alpha = 0.15f), RoundedCornerShape(12.dp))
                        .clickable { pad.selected = g; group = g }.padding(horizontal = 10.dp, vertical = 6.dp),
                        color = if (on) INK else Color.White, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                }
            }
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text("−", color = Color.White, fontSize = 20.sp)
                Slider(scale, { scale = it; pad.selectedScale = it }, Modifier.weight(1f).padding(horizontal = 8.dp),
                    valueRange = PadLayout.MIN_SCALE..PadLayout.MAX_SCALE)
                Text("+", color = Color.White, fontSize = 20.sp)
            }
            Row {
                TextButton({ pad.resetLayout(); scale = 1f }) { Text("Réinitialiser", color = Color(0xFFFF8A80)) }
                Spacer(Modifier.weight(1f))
                TextButton(done) { Text("Terminé", fontWeight = FontWeight.Bold, color = Color.White) }
            }
        }
    }

    /** Upright with the plain look: between L and R, the iPhone's toolbar - quit, the speed, the menu. */
    @Composable
    private fun PlainToolbar(modifier: Modifier, speed: Int, onSpeed: () -> Unit, onMenu: () -> Unit) {
        Row(modifier.height(44.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            IconButton({ quit() }, Modifier.size(40.dp)) { Icon(Icons.Filled.Close, "Quitter", tint = Color.White) }
            TextButton(onSpeed, Modifier.height(40.dp)) {
                Text("${speed}×", color = Color.White, fontSize = 18.sp, fontWeight = FontWeight.SemiBold)
            }
            IconButton(onMenu, Modifier.size(40.dp)) { Icon(Icons.Filled.MoreHoriz, "Menu", tint = Color.White) }
        }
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

    /** The game's menu, the iPhone's: restart, the picture's look, battle sprites, sound in FF, AMBIANCE, the controller's
     * look and PERSONNALISER LES BOUTONS, quit. No save states: one save per game, the game's own (the player's rule). */
    @OptIn(ExperimentalMaterial3Api::class)
    @Composable
    private fun GameMenu(game: Game, speed: Int, setSpeed: (Int) -> Unit, skin: String, setSkin: (String) -> Unit,
                         customize: () -> Unit, close: () -> Unit) {
        var page by remember { mutableStateOf("main") }
        var tick by remember { mutableIntStateOf(0) } // a setting changed: redraw
        val library = remember { GameLibrary(this) }
        val bw = remember { Carts.blackWhite(library) }
        val hg = remember { Carts.heartGold(library) }
        fun changed() { tick++; session.ambienceChanged() }
        ModalBottomSheet(onDismissRequest = close) {
            key(tick) {
            Column(Modifier.padding(bottom = 24.dp).verticalScroll(rememberScrollState())) {
                if (page == "main") {
                    Text(game.title, Modifier.padding(horizontal = 24.dp, vertical = 8.dp), fontSize = 18.sp, fontWeight = FontWeight.Bold)
                    Text("Vitesse", Modifier.padding(horizontal = 24.dp, vertical = 8.dp), fontWeight = FontWeight.SemiBold)
                    SingleChoiceSegmentedButtonRow(Modifier.fillMaxWidth().padding(horizontal = 24.dp)) {
                        val speeds = listOf(1, 2, 4)
                        speeds.forEachIndexed { i, s ->
                            SegmentedButton(selected = speed == s, onClick = { setSpeed(s) },
                                shape = SegmentedButtonDefaults.itemShape(i, speeds.size)) { Text("x$s") }
                        }
                    }
                    ListItem(headlineContent = { Text("Événements") },
                        supportingContent = { Text("Les monstres des anciens événements : leurs tickets") },
                        trailingContent = { Text("›", fontSize = 22.sp) }, modifier = Modifier.clickableRow { page = "events" })
                    run {
                        ListItem(headlineContent = { Text("Assistant") }, supportingContent = { Text("Équipe (IV, EV, nature, stats) et monstres de la zone") },
                            trailingContent = { Text("›", fontSize = 22.sp) }, modifier = Modifier.clickableRow { close(); assistMon = 0; assistOpen = true })
                        if (game.is3DS) {
                            Toggle("Un seul écran", "L'écran du haut ; l'écran tactile s'ouvre par-dessus quand le jeu en a besoin",
                                settings.oneScreen3DS, true) { settings.oneScreen3DS = it; session.setSingleScreen(it); tick++ }
                            if (settings.oneScreen3DS) {
                                ListItem(headlineContent = { Text("Écran tactile") }, supportingContent = { Text("L'ouvrir ou le fermer (L3) ; touche les côtés sombres pour le fermer") },
                                    modifier = Modifier.clickableRow {
                                        close()
                                        session.setKeys(padKeys or gamepadKeys or Native.KEY_L3)
                                        window.decorView.postDelayed({ session.setKeys(padKeys or gamepadKeys) }, 120)
                                    })
                            }
                        }
                        Toggle("Équipe en petit à l'écran", "Les PV de ton équipe en haut de l'image ; touche-la pour l'assistant",
                            settings.teamStrip, true) { settings.teamStrip = it; teamStrip = it; tick++ }
                        Toggle("HUD de Capsule", "Coupé, le HUD d'origine du jeu revient",
                            settings.capsuleHud, true) { settings.capsuleHud = it; capsuleHud = it; session.setCapsuleHud(it); tick++ }
                        if (settings.capsuleHud) {
                            fun look() { hudLook = settings.hudLook; tick++ }
                            Toggle("Carte", null, settings.hudMap, true) { settings.hudMap = it; look() }
                            Toggle("PC", null, settings.hudPC, true) { settings.hudPC = it; look() }
                            Toggle("Sac (Balls)", null, settings.hudBag, true) { settings.hudBag = it; look() }
                            Toggle("Zone (à attraper)", null, settings.hudZone, true) { settings.hudZone = it; look() }
                            Choice("Taille du HUD", HudLook.SIZES, settings.hudSize) { settings.hudSize = it; look() }
                            Choice("Opacité du HUD", HudLook.OPACITIES, settings.hudOpacity) { settings.hudOpacity = it; look() }
                            Choice("Coin du HUD", HudLook.CORNERS, settings.hudCorner) { settings.hudCorner = it; look() }
                        }
                    }
                    run {
                        // Presets: the look and every effect at once (a setting changed by hand: Personnalisé).
                        val now = Settings.Companion.Preset(settings.screenLook, settings.battleSprites, settings.dsWeather,
                            settings.dynamicWeather && settings.dsWeather, settings.nature, settings.seasons, settings.follower)
                        val at = Settings.PRESETS.indexOfFirst { it.second == now }
                        val options = Settings.PRESETS.mapIndexed { i, p -> i to p.first } + if (at < 0) listOf(-1 to "Personnalisé") else emptyList()
                        Choice("Préréglage graphique", options, at) { i ->
                            val p = Settings.PRESETS.getOrNull(i)?.second ?: return@Choice
                            settings.screenLook = p.look; screenView.look = p.look
                            settings.battleSprites = p.sprites; settings.dsWeather = p.dsWeather; settings.dynamicWeather = p.dynamic
                            settings.nature = p.nature; settings.seasons = p.seasons; settings.follower = p.follower
                            changed()
                        }
                    }
                    if (!game.isDS) Choice("Zoom de l'image", Settings.ZOOMS, settings.zoom) { settings.zoom = it; session.setZoom(it); tick++ }
                    if (!game.isDS) Choice("Difficulté des dresseurs", Settings.DIFFICULTIES, settings.difficulty) { settings.difficulty = it; changed() }
                    Choice("Rendu de l'image", Settings.LOOKS, settings.screenLook) { settings.screenLook = it; screenView.look = it; tick++ }
                    Toggle(if (bw == null) "Sprites animés (ajoute Noir/Blanc)" else "Sprites animés en combat", null,
                        settings.battleSprites, bw != null) { settings.battleSprites = it; changed() }
                    Toggle("Son en accéléré", "La musique et les bruitages à vitesse normale", settings.ffSound, true) {
                        settings.ffSound = it; session.ffSound = it; tick++
                    }
                    Toggle("Sprites en accéléré", "Les Pokémon animés des combats à vitesse normale", settings.ffSprites, true) {
                        settings.ffSprites = it; session.ffSprites = it; tick++
                    }
                    ListItem(headlineContent = { Text("Ambiance") }, supportingContent = { Text("Météo, nature, saisons, monstre qui suit") },
                        trailingContent = { Text("›", fontSize = 22.sp) }, modifier = Modifier.clickableRow { page = "ambience" })
                    HorizontalDivider()
                    Choice("Apparence de la manette", Settings.SKINS, skin) { setSkin(it); tick++ }
                    ListItem(headlineContent = { Text("Personnaliser les boutons") },
                        supportingContent = { Text("Taille et place de chaque groupe") }, modifier = Modifier.clickableRow { customize() })
                    HorizontalDivider()
                    ListItem(headlineContent = { Text("Redémarrer le jeu", color = Color(0xFFFF8A80)) },
                        supportingContent = { Text("Ce qui n'est pas sauvegardé dans le jeu sera perdu.") },
                        modifier = Modifier.clickableRow { session.reset(); close() })
                    ListItem(headlineContent = { Text("Quitter le jeu") }, leadingContent = { Icon(Icons.Filled.Close, null) },
                        modifier = Modifier.clickableRow { close(); quit() })
                } else if (page == "events") {
                    EventsPage { page = "main" }
                } else {
                    ListItem(headlineContent = { Text("‹  Ambiance", fontWeight = FontWeight.Bold, fontSize = 18.sp) },
                        modifier = Modifier.clickableRow { page = "main" })
                    Toggle(if (hg == null) "Météo DS (ajoute HeartGold/SoulSilver)" else "Météo DS",
                        if (game.isDS) "Les gouttes et flocons de HeartGold / SoulSilver" else "La pluie, la neige et le sable de HeartGold / SoulSilver",
                        settings.dsWeather, hg != null || game.isDS) { settings.dsWeather = it; changed() }
                    Toggle("Météo dynamique", "Pluie, orages ou neige qui vont et viennent dehors",
                        settings.dynamicWeather && settings.dsWeather, settings.dsWeather) { settings.dynamicWeather = it; changed() }
                    Toggle("Nature vivante", "Lucioles, étoiles filantes, brume, oiseaux, grillons, pas sous la pluie",
                        settings.nature, true) { settings.nature = it; changed() }
                    if (!game.isDS) {
                        Choice("Saisons", Settings.SEASONS, settings.seasons) { settings.seasons = it; changed() }
                        Toggle(if (hg == null) "Monstre qui suit (ajoute la cartouche DS)" else "Monstre qui suit", null,
                            settings.follower, hg != null) { settings.follower = it; changed() }
                    }
                }
                Spacer(Modifier.height(8.dp))
            }
            }
        }
    }

    @Composable
    private fun Toggle(title: String, subtitle: String?, on: Boolean, enabled: Boolean, set: (Boolean) -> Unit) {
        ListItem(headlineContent = { Text(title, color = if (enabled) Color.Unspecified else Color.Gray) },
            supportingContent = if (subtitle != null) ({ Text(subtitle) }) else null,
            trailingContent = { Switch(on, { set(it) }, enabled = enabled) })
    }

    /** A pick-list row: its value shown, a tap opens the choices. */
    @Composable
    private fun <T> Choice(title: String, options: List<Pair<T, String>>, value: T, set: (T) -> Unit) {
        var open by remember { mutableStateOf(false) }
        Box {
            ListItem(headlineContent = { Text(title) },
                supportingContent = { Text(options.firstOrNull { it.first == value }?.second ?: "") },
                modifier = Modifier.clickableRow { open = true })
            DropdownMenu(open, { open = false }) {
                for ((v, name) in options) DropdownMenuItem({ Text((if (v == value) "✓  " else "     ") + name) }, { open = false; set(v) })
            }
        }
    }

    private fun quit() {
        session.stop()
        finish()
    }

    override fun onPause() {
        super.onPause()
        Friends.appActive(this, false)
        if (!::session.isInitialized) return
        paused = true
        session.paused = true
        session.perform { Native.flushSave(it) }
    }

    override fun onResume() {
        super.onResume()
        Friends.appActive(this, true)
        if (!::session.isInitialized) return
        paused = false
        session.paused = false
    }

    override fun onDestroy() {
        inputManager.unregisterInputDeviceListener(deviceListener)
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
