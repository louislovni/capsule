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

/** The library: the games copied into Capsule, as cartridges; + adds some (a ROM or a .zip), a long press removes one. */
class MainActivity : ComponentActivity() {
    private lateinit var library: GameLibrary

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
        LaunchedEffect(Unit) { reload() }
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
            topBar = { LargeTopAppBar(title = { Text("Capsule", fontWeight = FontWeight.Bold) }) },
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
                title = { Text("Retirer ${g.title} ?") },
                text = { Text("La ROM est retirée de Capsule. Sa sauvegarde est gardée.") },
                confirmButton = { TextButton({ library.delete(g); removing = null; scope.launch { reload() } }) { Text("Retirer") } },
                dismissButton = { TextButton({ removing = null }) { Text("Annuler") } })
        }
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
