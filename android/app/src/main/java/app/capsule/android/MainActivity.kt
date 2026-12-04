package app.capsule.android

import android.content.Intent
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.systemBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.filled.Archive
import androidx.compose.material.icons.filled.MoreHoriz
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.AccountCircle
import androidx.compose.material.icons.filled.People
import androidx.compose.material.icons.filled.Group
import androidx.compose.material.icons.filled.Inventory2
import androidx.compose.material.icons.filled.MenuBook
import androidx.compose.material3.IconButton
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ExtendedFloatingActionButton
import androidx.compose.material3.Icon
import androidx.compose.material3.LargeTopAppBar
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** The library: the games copied into Capsule, as cartridges; + adds some (a ROM or a .zip), a long press opens its PC (the bank) or removes it.
 * The bar: the bank, the dex and the Capsule account (the iPhone's), whose saves and bank follow it. */
class MainActivity : ComponentActivity() {
    private lateinit var library: GameLibrary

    /** Bumped when the library comes back to the front: the games are read again (a save may have come down). */
    private val resumed = mutableStateOf(0)

    override fun onResume() {
        super.onResume()
        resumed.value++
        Updater.check(this)
        Friends.appActive(this, true)
        // Back in the library (from a game, the bank or the sign-in page): saves and bank with the account.
        if (Cloud.email(this) != null && !Cloud.busy) Thread {
            Cloud.sync(applicationContext)
            runOnUiThread { resumed.value++ }
        }.start()
    }

    override fun onPause() {
        super.onPause()
        Friends.appActive(this, false)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        library = GameLibrary(this)
        enableEdgeToEdge(androidx.activity.SystemBarStyle.dark(android.graphics.Color.TRANSPARENT),
            androidx.activity.SystemBarStyle.dark(android.graphics.Color.TRANSPARENT))
        setContent {
            CapsuleTheme { Library() }
        }
    }

    @Composable
    private fun Library() {
        var games by remember { mutableStateOf<List<Game>?>(null) }
        var busy by remember { mutableStateOf(false) }
        var menu by remember { mutableStateOf<Game?>(null) }
        var removing by remember { mutableStateOf<Game?>(null) }
        var erasing by remember { mutableStateOf<Game?>(null) }
        var caught by remember { mutableStateOf(Dex.lastCaught(this)) }
        val bankVersion by BankStore.get(this).version
        val scope = rememberCoroutineScope()
        suspend fun reload() { games = withContext(Dispatchers.IO) { library.games() } }
        val tick by resumed
        LaunchedEffect(tick) {
            reload()
            caught = withContext(Dispatchers.IO) { runCatching { Dex.scan(this@MainActivity).values.count { it.owned } }.getOrDefault(caught) }
        }
        var account by remember { mutableStateOf(false) }
        val tilt = rememberTilt()
        val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { uris ->
            if (uris.isEmpty()) return@rememberLauncherForActivityResult
            busy = true
            scope.launch {
                withContext(Dispatchers.IO) { uris.forEach { runCatching { library.import(it) } } }
                reload()
                busy = false
            }
        }
        val list = games ?: emptyList()
        var backdrop by remember { mutableStateOf(Backdrop.load(this@MainActivity)) }
        val homeTint = remember(list) { list.firstOrNull()?.let { Capsule.tint(it) } }
        val drift = rememberDrift()
        LazyColumn(Modifier.fillMaxSize().background(Capsule.black).backdrop(backdrop, homeTint, drift).systemBarsPadding(),
            contentPadding = PaddingValues(14.dp, 8.dp, 14.dp, 30.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            item {
                Row(Modifier.fillMaxWidth().padding(top = 8.dp, bottom = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        BigTitle("Capsule", size = 44)
                        Spacer(Modifier.height(4.dp))
                        SmallCaps("${list.size} jeu${if (list.size > 1) "x" else ""} · $caught espèce${if (caught > 1) "s" else ""} obtenue${if (caught > 1) "s" else ""}")
                        SyncBadge { account = true }
                    }
                    if (busy) CircularProgressIndicator(Modifier.size(28.dp), color = Capsule.cream, strokeWidth = 2.dp)
                    else GlassCircle(Icons.Filled.Add, "Importer des jeux", size = 48) { picker.launch(arrayOf("*/*")) }
                }
            }
            if (games != null && list.isEmpty()) item {
                Column(Modifier.fillMaxWidth().pastel(Color(0.6f, 0.5f, 0.85f), 32).padding(22.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Text("Aucun jeu pour l'instant", color = Capsule.ink, fontSize = 26.sp, fontWeight = FontWeight.Black)
                    Text("Touche + pour importer tes ROM (.gba, .gb, .gbc, .nds, ou un .zip) et tes sauvegardes .sav si tu en as.",
                        color = Capsule.ink.copy(alpha = 0.75f), fontSize = 15.sp)
                }
            }
            // Two games a row: more of them at once.
            items(list.chunked(2), key = { row -> row.first().file.path }) { row ->
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    for (game in row) Box(Modifier.weight(1f)) {
                        GameCard(game, tilt, play = { play(game) }, more = { menu = game })
                    }
                    if (row.size == 1) Spacer(Modifier.weight(1f))
                }
            }
            item {
                val bank = remember(bankVersion) { BankStore.get(this@MainActivity).entries.size }
                Column(Modifier.padding(top = 6.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                        HomeTile(Icons.Filled.MenuBook, "Encyclopédie", "$caught / ${Dex.MAX}", caught / Dex.MAX.toFloat(), Modifier.weight(1f)) {
                            BankActivity.open(this@MainActivity, BankActivity.SCREEN_DEX)
                        }
                        HomeTile(Icons.Filled.Inventory2, "Banque", when (bank) { 0 -> "La banque est vide"; 1 -> "1 monstre en banque"; else -> "$bank monstres en banque" },
                            null, Modifier.weight(1f)) { BankActivity.open(this@MainActivity, BankActivity.SCREEN_BANK) }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                        HomeTile(Icons.Filled.People, "Jouer ensemble", if (CoopService.remoteAvailable) "Près ou à distance" else "Sur le même Wi-Fi", null, Modifier.weight(1f)) {
                            startActivity(Intent(this@MainActivity, CoopActivity::class.java))
                        }
                        HomeTile(Icons.Filled.AccountCircle, "Compte", Cloud.email(this@MainActivity)?.let { "Sauvegardes et banque synchronisées" }
                            ?: "Le même que sur iPhone", null, Modifier.weight(1f)) { account = true }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                        HomeTile(Icons.Filled.Group, "Amis", "Qui est en ligne, rejoindre une partie", null, Modifier.weight(1f)) {
                            startActivity(Intent(this@MainActivity, FriendsActivity::class.java))
                        }
                    }
                    BackdropPicker(backdrop, homeTint) { backdrop = it; Backdrop.save(this@MainActivity, it) }
                    SmallCaps("Capsule ${BuildConfig.VERSION_NAME}", Modifier.fillMaxWidth().padding(top = 16.dp), alpha = 0.35f)
                }
            }
        }
        menu?.let { g ->
            AlertDialog(onDismissRequest = { menu = null }, containerColor = Capsule.panel,
                title = { Text(g.title, fontWeight = FontWeight.Black) },
                text = {
                    Column {
                        if (library.saveFile(g).isFile)
                            TextButton({ menu = null; BankActivity.openTransfer(this@MainActivity, g) }) { Text("Boîtes et banque", color = Capsule.cream) }
                        if (library.saveFile(g).isFile)
                            TextButton({ menu = null; erasing = g }) { Text("Supprimer la sauvegarde", color = Capsule.danger) }
                        TextButton({ menu = null; removing = g }) { Text("Supprimer le jeu", color = Capsule.danger) }
                    }
                },
                confirmButton = {},
                dismissButton = { TextButton({ menu = null }) { Text("Annuler") } })
        }
        removing?.let { g ->
            AlertDialog(onDismissRequest = { removing = null }, containerColor = Capsule.panel,
                title = { Text("Supprimer la ROM ?") },
                text = { Text("Seul le fichier du jeu est supprimé. La sauvegarde et ses copies de secours sont conservées.") },
                confirmButton = { TextButton({ library.delete(g); removing = null; scope.launch { reload() } }) {
                    Text("Supprimer ${g.title}", color = Capsule.danger)
                } },
                dismissButton = { TextButton({ removing = null }) { Text("Annuler") } })
        }
        erasing?.let { g ->
            AlertDialog(onDismissRequest = { erasing = null }, containerColor = Capsule.panel,
                title = { Text("Supprimer la sauvegarde ?") },
                text = { Text("${g.title} repartira d'une nouvelle partie. La sauvegarde est aussi supprimée de ton compte " +
                    "(tes autres appareils la suppriment à leur prochaine synchronisation). Une copie est gardée dans l'appli.") },
                confirmButton = { TextButton({
                    erasing = null
                    scope.launch {
                        withContext(Dispatchers.IO) {
                            Cloud.awaitIdle()
                            Cloud.deleteSave(this@MainActivity, g)
                        }
                        reload()
                        if (Cloud.email(this@MainActivity) != null) Thread {
                            Cloud.sync(applicationContext)
                            runOnUiThread { resumed.value++ }
                        }.start()
                    }
                }) { Text("Supprimer et repartir à zéro", color = Capsule.danger) } },
                dismissButton = { TextButton({ erasing = null }) { Text("Annuler") } })
        }
        if (account) AccountDialog { account = false }
        UpdateDialog()
    }

    private fun play(game: Game) {
        startActivity(Intent(this, GameActivity::class.java).putExtra(GameActivity.EXTRA_ROM, game.file.path))
    }

    /** A game on the home screen, half the width: its cartridge (a tap plays it), when it was last saved, Jouer and
     *  the menu (boxes, saves, delete). */
    @Composable
    private fun GameCard(game: Game, tilt: kotlin.Pair<() -> Float, () -> Float>, play: () -> Unit, more: () -> Unit) {
        val tint = remember(game) { Capsule.tint(game) }
        val kind = CartridgeKind.of(game)
        Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(28.dp)).background(Color.Black.copy(alpha = 0.28f))
            .background(Brush.radialGradient(listOf(tint.copy(alpha = 0.32f), Color.Transparent), radius = 420f))
            .border(1.dp, Color.White.copy(alpha = 0.08f), RoundedCornerShape(28.dp)).padding(12.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Box(Modifier.fillMaxWidth().height(100.dp).padding(top = 6.dp), contentAlignment = Alignment.Center) {
                CartridgeFace(game, Modifier.fillMaxWidth(when (kind) { CartridgeKind.WIDE -> 1f; CartridgeKind.TALL -> 0.55f; else -> 0.62f })
                    .squish(play), tilt)
            }
            SmallCaps(Capsule.platform(game) + "\n" + Capsule.savedLine(library.saveFile(game)), Modifier.fillMaxWidth(), alpha = 0.6f)
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Row(Modifier.weight(1f).height(40.dp).clip(CircleShape)
                    .background(Brush.verticalGradient(listOf(Capsule.lighter(Capsule.strong(tint), 0.25f), Capsule.strong(tint))))
                    .squish(play), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.Center) {
                    Icon(Icons.Filled.PlayArrow, null, tint = Color.White, modifier = Modifier.size(16.dp))
                    Spacer(Modifier.width(5.dp))
                    Text("Jouer", color = Color.White, fontWeight = FontWeight.Bold, fontSize = 14.sp)
                }
                GlassCircle(Icons.Filled.MoreHoriz, "Plus", size = 40, onClick = more)
            }
        }
    }

    /** The home screen's dex, bank, co-op and account tiles. */
    @Composable
    private fun HomeTile(icon: androidx.compose.ui.graphics.vector.ImageVector, title: String, detail: String, progress: Float?,
                         modifier: Modifier, onClick: () -> Unit) {
        Column(modifier.heightIn(min = 150.dp).clip(RoundedCornerShape(28.dp)).background(Color.Black.copy(alpha = 0.26f))
            .border(1.dp, Color.White.copy(alpha = 0.08f), RoundedCornerShape(28.dp)).squish(onClick).padding(18.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Box(Modifier.size(44.dp), contentAlignment = Alignment.Center) {
                if (progress != null) {
                    CircularProgressIndicator(progress = { 1f }, Modifier.fillMaxSize(), color = Capsule.cream.copy(alpha = 0.12f), strokeWidth = 4.dp)
                    CircularProgressIndicator(progress = { progress.coerceIn(0f, 1f) }, Modifier.fillMaxSize(), color = Capsule.accent,
                        strokeWidth = 4.dp, strokeCap = androidx.compose.ui.graphics.StrokeCap.Round, trackColor = Color.Transparent)
                } else {
                    Box(Modifier.fillMaxSize().clip(CircleShape).background(Capsule.cream.copy(alpha = 0.08f)))
                }
                Icon(icon, null, tint = Capsule.cream, modifier = Modifier.size(20.dp))
            }
            Spacer(Modifier.weight(1f, fill = false))
            Text(title, color = Capsule.cream, fontSize = 20.sp, fontWeight = FontWeight.Black)
            SmallCaps(detail, alpha = 0.5f)
        }
    }

    /** Signed in: the sync's state, a small pill (a tap opens the account). */
    @Composable
    private fun SyncBadge(open: () -> Unit) {
        val st by Cloud.status
        val email = remember(st, resumed.value) { Cloud.email(this) }
        if (!Cloud.enabled || email == null) return
        val (dot, text) = when {
            st.syncing -> Capsule.accent to "Synchronisation…"
            st.failed -> Capsule.danger to "Cloud : ${st.message ?: "échec"}"
            st.last > 0 -> Color(0xFF81C784) to ("Synchronisé · " + java.text.SimpleDateFormat("HH:mm", java.util.Locale.FRANCE).format(java.util.Date(st.last)))
            else -> Color(0xFF81C784) to "Connecté"
        }
        Row(Modifier.padding(top = 8.dp).clip(CircleShape).background(Capsule.panel).squish(open).padding(horizontal = 12.dp, vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.size(7.dp).clip(CircleShape).background(dot))
            Spacer(Modifier.width(7.dp))
            Text(text, color = Capsule.cream.copy(alpha = 0.75f), fontSize = 12.sp, maxLines = 1)
        }
    }

    /** A newer Capsule: offered, downloaded (with its progress), then Android's installer asks to confirm. */
    @Composable
    private fun UpdateDialog() {
        val st by Updater.step
        when (val s = st) {
            is Updater.Step.Available -> AlertDialog(onDismissRequest = { Updater.dismiss() },
                title = { Text("Mise à jour disponible") },
                text = {
                    Column {
                        Text("Capsule ${s.release.name} (tu as la ${BuildConfig.VERSION_NAME}).")
                        Spacer(Modifier.height(6.dp))
                        Text("Tes jeux, tes sauvegardes et ta banque sont gardés.", color = Color.White.copy(alpha = 0.6f), fontSize = 13.sp)
                        if (!Updater.canInstall(this@MainActivity)) {
                            Spacer(Modifier.height(6.dp))
                            Text("Android va d'abord te demander d'autoriser Capsule à installer des applications : active-le, puis reviens ici.",
                                color = Color(0xFFFFD54F), fontSize = 13.sp)
                        }
                    }
                },
                confirmButton = { TextButton({
                    if (Updater.canInstall(this@MainActivity)) Updater.install(this@MainActivity, s.release)
                    else Updater.openInstallSettings(this@MainActivity)
                }) { Text(if (Updater.canInstall(this@MainActivity)) "Mettre à jour" else "Autoriser") } },
                dismissButton = { TextButton({ Updater.skip(this@MainActivity, s.release) }) { Text("Plus tard") } })
            is Updater.Step.Downloading -> AlertDialog(onDismissRequest = {},
                title = { Text("Mise à jour ${s.release.name}") },
                text = {
                    Column {
                        Text("Téléchargement… ${(s.progress * 100).toInt()} %")
                        Spacer(Modifier.height(10.dp))
                        androidx.compose.material3.LinearProgressIndicator(progress = { s.progress }, modifier = Modifier.fillMaxWidth())
                    }
                },
                confirmButton = {})
            is Updater.Step.Failed -> AlertDialog(onDismissRequest = { Updater.dismiss() },
                title = { Text("Mise à jour") }, text = { Text(s.message) },
                confirmButton = { TextButton({ Updater.dismiss() }) { Text("OK") } })
            else -> {}
        }
    }

    /** The Capsule account: the iPhone's and the PC's (Google). Saves and bank follow it. */
    @Composable
    private fun AccountDialog(dismiss: () -> Unit) {
        var email by remember { mutableStateOf(Cloud.email(this)) }
        var waiting by remember { mutableStateOf(false) }
        var error by remember { mutableStateOf<String?>(null) }
        AlertDialog(onDismissRequest = dismiss,
            title = { Text("Compte Capsule") },
            text = {
                Column {
                    when {
                        !Cloud.enabled -> Text("Cette version a été construite sans connexion au cloud.")
                        email != null -> {
                            Text("Connecté : $email")
                            Spacer(Modifier.height(6.dp))
                            Text("Tes sauvegardes et ta banque sont les mêmes que sur ton iPhone et ton PC (même compte Google). " +
                                "Les sauvegardes vont par jeu : la même ROM sur chaque appareil.", color = Color.White.copy(alpha = 0.7f), fontSize = 14.sp)
                        }
                        waiting -> Text("Termine la connexion dans le navigateur, puis reviens ici.")
                        else -> Text("Connecte-toi avec le compte Google de ton iPhone : tes sauvegardes et ta banque arrivent ici.",
                            color = Color.White.copy(alpha = 0.8f))
                    }
                    error?.let { Spacer(Modifier.height(6.dp)); Text(it, color = Color(0xFFFF8A80), fontSize = 13.sp) }
                    Spacer(Modifier.height(10.dp))
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text("Capsule ${BuildConfig.VERSION_NAME}", color = Color.White.copy(alpha = 0.5f), fontSize = 12.sp,
                            modifier = Modifier.weight(1f))
                        TextButton({ Updater.check(this@MainActivity, force = true); dismiss() }) {
                            Text("Mises à jour", fontSize = 12.sp)
                        }
                    }
                }
            },
            confirmButton = {
                when {
                    !Cloud.enabled -> TextButton(dismiss) { Text("OK") }
                    email != null -> TextButton({
                        dismiss()
                        Thread { Cloud.sync(applicationContext); runOnUiThread { resumed.value++ } }.start()
                    }) { Text("Synchroniser") }
                    else -> TextButton({
                        waiting = true
                        error = null
                        runCatching {
                            Cloud.signIn(this@MainActivity) { mail, why ->
                                runOnUiThread {
                                    waiting = false
                                    email = mail
                                    error = why?.let { "Connexion impossible : $it" }
                                    if (mail != null) Thread { Cloud.sync(applicationContext); runOnUiThread { resumed.value++ } }.start()
                                }
                            }
                        }.onFailure { waiting = false; error = it.message }
                    }) { Text(if (waiting) "En attente…" else "Se connecter avec Google") }
                }
            },
            dismissButton = {
                if (email != null) TextButton({ Cloud.signOut(this@MainActivity); email = null }) {
                    Text("Se déconnecter", color = Color(0xFFFF8A80))
                } else TextButton(dismiss) { Text("Fermer") }
            })
    }
}
