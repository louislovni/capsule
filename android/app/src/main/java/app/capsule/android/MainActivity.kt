package app.capsule.android

import android.content.Intent
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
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
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.AccountCircle
import androidx.compose.material.icons.filled.People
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
 * The bar: the bank, the Pokédex and the Capsule account (the iPhone's), whose saves and bank follow it. */
class MainActivity : ComponentActivity() {
    private lateinit var library: GameLibrary

    /** Bumped when the library comes back to the front: the games are read again (a save may have come down). */
    private val resumed = mutableStateOf(0)

    override fun onResume() {
        super.onResume()
        resumed.value++
        Updater.check(this)
        // Back in the library (from a game, the bank or the sign-in page): saves and bank with the account.
        if (Cloud.email(this) != null && !Cloud.busy) Thread {
            Cloud.sync(applicationContext)
            runOnUiThread { resumed.value++ }
        }.start()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        library = GameLibrary(this)
        setContent {
            MaterialTheme(colorScheme = darkColorScheme(primary = Color(0xFF9FD3B4))) { Library() }
        }
    }

    @OptIn(ExperimentalMaterial3Api::class, ExperimentalFoundationApi::class)
    @Composable
    private fun Library() {
        var games by remember { mutableStateOf<List<Game>?>(null) }
        var busy by remember { mutableStateOf(false) }
        var removing by remember { mutableStateOf<Game?>(null) }
        val scope = rememberCoroutineScope()
        suspend fun reload() { games = withContext(Dispatchers.IO) { library.games() } }
        val tick by resumed
        LaunchedEffect(tick) { reload() }
        var account by remember { mutableStateOf(false) }
        val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { uris ->
            if (uris.isEmpty()) return@rememberLauncherForActivityResult
            busy = true
            scope.launch {
                withContext(Dispatchers.IO) { uris.forEach { runCatching { library.import(it) } } }
                reload()
                busy = false
            }
        }
        Scaffold(
            topBar = {
                LargeTopAppBar(title = {
                    Column {
                        Text("Capsule", fontWeight = FontWeight.Bold)
                        CloudLine()
                    }
                }, actions = {
                    IconButton({ BankActivity.open(this@MainActivity, BankActivity.SCREEN_BANK) }) { Icon(Icons.Filled.Inventory2, "Banque") }
                    IconButton({ BankActivity.open(this@MainActivity, BankActivity.SCREEN_DEX) }) { Icon(Icons.Filled.MenuBook, "Pokédex") }
                    IconButton({ startActivity(android.content.Intent(this@MainActivity, CoopActivity::class.java)) }) {
                        Icon(Icons.Filled.People, "Jouer à deux")
                    }
                    IconButton({ account = true }) { Icon(Icons.Filled.AccountCircle, "Compte") }
                })
            },
            floatingActionButton = {
                ExtendedFloatingActionButton(onClick = { picker.launch(arrayOf("*/*")) },
                    icon = { Icon(Icons.Filled.Add, null) }, text = { Text(if (busy) "Ajout…" else "Ajouter un jeu") })
            },
        ) { inner ->
            val list = games
            if (list != null && list.isEmpty()) {
                Box(Modifier.fillMaxSize().padding(inner).padding(32.dp), contentAlignment = Alignment.Center) {
                    Text("Ajoute tes jeux (GBA, GB, GBC, DS : la ROM ou un .zip) avec le bouton en bas.",
                        textAlign = TextAlign.Center, color = Color.White.copy(alpha = 0.7f))
                }
            } else if (list != null) {
                LazyVerticalGrid(GridCells.Adaptive(160.dp), Modifier.fillMaxSize().padding(inner),
                    contentPadding = PaddingValues(16.dp, 8.dp, 16.dp, 96.dp),
                    horizontalArrangement = Arrangement.spacedBy(12.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    items(list, key = { it.file.path }) { game ->
                        Cartridge(game, Modifier.combinedClickable(
                            onClick = { startActivity(Intent(this@MainActivity, GameActivity::class.java)
                                .putExtra(GameActivity.EXTRA_ROM, game.file.path)) },
                            onLongClick = { removing = game }))
                    }
                }
            }
        }
        removing?.let { g ->
            AlertDialog(onDismissRequest = { removing = null },
                title = { Text(g.title) },
                text = {
                    Column {
                        TextButton({ removing = null; BankActivity.openTransfer(this@MainActivity, g) }) { Text("PC du jeu et banque") }
                        TextButton({ library.delete(g); removing = null; scope.launch { reload() } }) {
                            Text("Retirer la ROM (la sauvegarde est gardée)", color = Color(0xFFFF8A80))
                        }
                    }
                },
                confirmButton = {},
                dismissButton = { TextButton({ removing = null }) { Text("Annuler") } })
        }
        if (account) AccountDialog { account = false }
        UpdateDialog()
    }

    @Composable
    private fun CloudLine() {
        val st by Cloud.status
        val email = remember(st, resumed.value) { Cloud.email(this) }
        val text = when {
            !Cloud.enabled || email == null -> return
            st.syncing -> "Synchronisation…"
            st.failed -> "Cloud : ${st.message ?: "échec"}"
            st.message != null -> st.message!!
            else -> "Connecté : $email"
        }
        Text(text, fontSize = 12.sp, fontWeight = FontWeight.Normal, color = Color.White.copy(alpha = if (st.failed) 0.9f else 0.55f), maxLines = 1)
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
                        if (s.release.notes.isNotBlank()) {
                            Spacer(Modifier.height(6.dp))
                            Text(s.release.notes, color = Color.White.copy(alpha = 0.6f), fontSize = 13.sp)
                        }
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

    @Composable
    private fun Cartridge(game: Game, modifier: Modifier) {
        val colors = when (game.console) {
            "NDS" -> listOf(Color(0xFF5B6B8C), Color(0xFF2E3850))
            "GB", "GBC" -> listOf(Color(0xFF8C7A5B), Color(0xFF4A3F2C))
            else -> listOf(Color(0xFF6B4C9A), Color(0xFF3A2A5A))
        }
        Column(modifier.fillMaxWidth().background(Brush.verticalGradient(colors), RoundedCornerShape(18.dp)).padding(14.dp)) {
            Box(Modifier.fillMaxWidth().aspectRatio(1.5f).background(Color.White.copy(alpha = 0.12f), RoundedCornerShape(10.dp)),
                contentAlignment = Alignment.Center) {
                Text(game.console, color = Color.White.copy(alpha = 0.8f), fontSize = 22.sp, fontWeight = FontWeight.Black,
                    letterSpacing = 3.sp)
            }
            Spacer(Modifier.height(10.dp))
            Text(game.title, color = Color.White, fontWeight = FontWeight.SemiBold, fontSize = 15.sp, maxLines = 2)
        }
    }
}
