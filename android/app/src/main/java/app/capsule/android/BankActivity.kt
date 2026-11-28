package app.capsule.android

import android.content.Context
import android.content.Intent
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilterChip
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SegmentedButton
import androidx.compose.material3.SegmentedButtonDefaults
import androidx.compose.material3.SingleChoiceSegmentedButtonRow
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** The bank (every game's Pokémon kept outside the games, the same as the iPhone's through the account), a game's
 * PC beside it to move them in and out, and the Pokédex of everything caught. */
class BankActivity : ComponentActivity() {
    private lateinit var library: GameLibrary
    private lateinit var bank: BankStore

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        library = GameLibrary(this)
        bank = BankStore.get(this)
        val screen = intent.getStringExtra(EXTRA_SCREEN) ?: SCREEN_BANK
        val rom = intent.getStringExtra(EXTRA_ROM)
        setContent {
            MaterialTheme(colorScheme = darkColorScheme(primary = Color(0xFF9FD3B4))) {
                when (screen) {
                    SCREEN_DEX -> Pokedex()
                    SCREEN_TRANSFER -> rom?.let { path -> library.games().firstOrNull { it.file.path == path } }?.let { Transfer(it) }
                        ?: BankList()
                    else -> BankList()
                }
            }
        }
    }

    override fun onStop() {
        super.onStop()
        // What moved goes to the account (the iPhone sees it at its next sync).
        if (Cloud.email(this) != null) Thread { Cloud.sync(applicationContext) }.start()
    }

    @OptIn(ExperimentalMaterial3Api::class)
    @Composable
    private fun Page(title: String, content: @Composable (PaddingValues) -> Unit) {
        Scaffold(topBar = {
            TopAppBar(title = { Text(title, fontWeight = FontWeight.Bold) },
                navigationIcon = { IconButton({ finish() }) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Retour") } })
        }) { content(it) }
    }

    // ---- The bank

    @Composable
    private fun BankList() {
        val version by bank.version
        var shown by remember { mutableStateOf<BankEntry?>(null) }
        var games by remember { mutableStateOf<List<Game>>(emptyList()) }
        LaunchedEffect(Unit) { games = withContext(Dispatchers.IO) { library.games() } }
        Page("Banque") { inner ->
            val entries = remember(version) { bank.entries }
            var dexOf by remember { mutableStateOf<Map<String, Int?>>(emptyMap()) }
            LaunchedEffect(version) { dexOf = withContext(Dispatchers.IO) { library.games().filter { it.console == "GBA" }.let { gba -> entries.associate { it.id to it.nationalDex(library, gba) } } } }
            LazyVerticalGrid(GridCells.Adaptive(150.dp), Modifier.fillMaxSize().padding(inner),
                contentPadding = PaddingValues(14.dp, 4.dp, 14.dp, 30.dp),
                horizontalArrangement = Arrangement.spacedBy(10.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                item(span = { GridItemSpan(maxLineSpan) }) {
                    Column {
                        Caption(if (entries.size == 1) "1 POKÉMON" else "${entries.size} POKÉMON")
                        bank.lastError?.let { Text(it, color = Color(0xFFFF8A80), fontSize = 13.sp) }
                        if (Cloud.email(this@BankActivity) != null)
                            Text("La même banque que sur ton iPhone et ton PC : elle suit ton compte Capsule.",
                                color = Color.White.copy(alpha = 0.55f), fontSize = 13.sp)
                        else
                            Text("Connecte ton compte Capsule (bibliothèque > Compte) pour retrouver la banque de ton iPhone.",
                                color = Color.White.copy(alpha = 0.55f), fontSize = 13.sp)
                        Spacer(Modifier.height(10.dp))
                        val withSave = games.filter { library.saveFile(it).isFile }
                        if (withSave.isNotEmpty()) {
                            Caption("DÉPOSER OU RETIRER")
                            withSave.forEach { g ->
                                Row(Modifier.fillMaxWidth().padding(vertical = 3.dp)
                                    .background(Color.White.copy(alpha = 0.07f), RoundedCornerShape(12.dp))
                                    .clickable { openTransfer(this@BankActivity, g) }.padding(14.dp, 12.dp),
                                    verticalAlignment = Alignment.CenterVertically) {
                                    Text(g.title, color = Color.White, fontWeight = FontWeight.SemiBold, modifier = Modifier.weight(1f))
                                    Text("PC du jeu ›", color = MaterialTheme.colorScheme.primary, fontSize = 13.sp)
                                }
                            }
                            Spacer(Modifier.height(12.dp))
                        }
                        if (entries.isEmpty()) Text("La banque est vide. Ouvre le PC d'un jeu ci-dessus pour y déposer des Pokémon.",
                            color = Color.White.copy(alpha = 0.7f))
                    }
                }
                items(entries, key = { it.id }) { e -> EntryCard(e, dexOf[e.id]) { shown = e } }
            }
        }
        shown?.let { e -> EntryDialog(e) { shown = null } }
    }

    @Composable
    private fun EntryCard(e: BankEntry, dex: Int?, onClick: () -> Unit) {
        Column(Modifier.fillMaxWidth().background(tint(e.generation), RoundedCornerShape(16.dp)).clickable(onClick = onClick)
            .padding(12.dp)) {
            Box(Modifier.fillMaxWidth().height(80.dp), contentAlignment = Alignment.Center) {
                if (dex != null) PokemonSprite(dex, Modifier.size(80.dp), shiny = e.isShiny)
                else if (e.isEgg) Text("🥚", fontSize = 34.sp)
            }
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(e.displayName, color = Color.White, fontWeight = FontWeight.Bold, fontSize = 15.sp, maxLines = 2,
                    modifier = Modifier.weight(1f))
                if (e.isShiny) Text("✦", color = Color(0xFFFFD54F), fontSize = 16.sp)
            }
            Text(generationName(e.generation), color = Color.White.copy(alpha = 0.6f), fontSize = 12.sp)
            Text("Dresseur ${e.trainerName}", color = Color.White.copy(alpha = 0.6f), fontSize = 12.sp)
        }
    }

    @Composable
    private fun EntryDialog(e: BankEntry, dismiss: () -> Unit) {
        val dex = remember(e.id) { e.nationalDex(library) }
        val info = remember(e.id) { MonInfo.of(e.generation, e.data) }
        AlertDialog(onDismissRequest = dismiss, confirmButton = { TextButton(dismiss) { Text("OK") } },
            title = { Text(e.displayName) },
            text = {
                Column {
                    dex?.let { PokemonSprite(it, Modifier.size(120.dp).align(Alignment.CenterHorizontally), shiny = e.isShiny) }
                    dex?.let { Text("N° national ${"%03d".format(it)}") }
                    if (info != null && info.level > 0) Text("Niveau ${info.level}")
                    Text("Dresseur ${e.trainerName}")
                    Text("Vient de ${e.sourceGame.ifEmpty { "?" }} (${generationName(e.generation)})")
                    if (e.isShiny) Text("Chromatique ✦")
                    if (e.depositedAt > 0) Text("Déposé le " + java.text.DateFormat.getDateInstance().format(java.util.Date(e.depositedAt)))
                }
            })
    }

    // ---- A game's PC and the bank

    @OptIn(ExperimentalMaterial3Api::class)
    @Composable
    private fun Transfer(game: Game) {
        val scope = rememberCoroutineScope()
        var storage by remember { mutableStateOf<PcStorage?>(null) }
        var loadError by remember { mutableStateOf<String?>(null) }
        var boxes by remember { mutableStateOf<List<List<BoxedMon>>>(emptyList()) }
        var side by remember { mutableIntStateOf(0) }
        var error by remember { mutableStateOf<String?>(null) }
        var depositing by remember { mutableStateOf<BoxedMon?>(null) }
        var withdrawing by remember { mutableStateOf<BankEntry?>(null) }
        val version by bank.version
        var bankDex by remember { mutableStateOf<Map<String, Int?>>(emptyMap()) }
        LaunchedEffect(version) { bankDex = withContext(Dispatchers.IO) { library.games().filter { it.console == "GBA" }.let { gba -> bank.entries.associate { it.id to it.nationalDex(library, gba) } } } }

        fun reload() { storage?.let { s -> boxes = (0 until s.boxCount).map { s.mons(it) } } }
        fun reopen() {
            storage?.close()
            storage = runCatching { PcStorage.open(library, game) }.getOrNull()
            reload()
        }
        LaunchedEffect(Unit) {
            val opened = withContext(Dispatchers.IO) { Cloud.awaitIdle(); runCatching { PcStorage.open(library, game) } }
            storage = opened.getOrNull()
            loadError = opened.exceptionOrNull()?.message
            reload()
        }

        Page(game.title) { inner ->
            val s = storage
            when {
                loadError != null -> Box(Modifier.fillMaxSize().padding(inner).padding(32.dp), contentAlignment = Alignment.Center) {
                    Text(loadError!!, textAlign = TextAlign.Center, color = Color.White.copy(alpha = 0.8f))
                }
                s == null -> Box(Modifier.fillMaxSize().padding(inner), contentAlignment = Alignment.Center) { CircularProgressIndicator() }
                else -> LazyColumn(Modifier.fillMaxSize().padding(inner), contentPadding = PaddingValues(14.dp, 4.dp, 14.dp, 30.dp)) {
                    item {
                        Text("${s.gameFamily} · ${s.summaryLine}", color = Color.White.copy(alpha = 0.6f), fontSize = 13.sp)
                        Spacer(Modifier.height(10.dp))
                        SingleChoiceSegmentedButtonRow(Modifier.fillMaxWidth()) {
                            listOf("PC du jeu", "Banque").forEachIndexed { i, label ->
                                SegmentedButton(selected = side == i, onClick = { side = i },
                                    shape = SegmentedButtonDefaults.itemShape(i, 2)) { Text(label) }
                            }
                        }
                        Spacer(Modifier.height(8.dp))
                        Text(if (side == 0) "Touche un Pokémon pour le déposer dans la banque."
                            else "Touche un Pokémon pour le faire venir dans ce jeu.",
                            color = Color.White.copy(alpha = 0.5f), fontSize = 13.sp)
                    }
                    if (side == 0) {
                        boxes.forEachIndexed { box, mons ->
                            if (mons.isEmpty()) return@forEachIndexed
                            item(key = "box$box") { Caption(s.boxName(box).uppercase(), Modifier.padding(top = 14.dp, bottom = 4.dp)) }
                            items(mons, key = { "m${it.box}_${it.slot}" }) { m ->
                                MonRow(m.displayName, m.info.trainer, m.info.shiny, m.info.level, m.dex) { depositing = m }
                            }
                        }
                        if (boxes.all { it.isEmpty() }) item { Text("Les boîtes de ce jeu sont vides.", color = Color.White.copy(alpha = 0.7f),
                            modifier = Modifier.padding(top = 16.dp)) }
                    } else {
                        val compatible = bank.entries.filter { it.generation == s.generation }
                        val dexOf = bankDex
                        item(key = "bankcap$version") {
                            Caption(if (compatible.isEmpty()) "AUCUN POKÉMON DE CETTE GÉNÉRATION DANS LA BANQUE" else "${compatible.size} POUR CE JEU",
                                Modifier.padding(top = 14.dp, bottom = 4.dp))
                        }
                        items(compatible, key = { it.id }) { e ->
                            MonRow(e.displayName, e.trainerName, e.isShiny, 0, dexOf[e.id]) { withdrawing = e }
                        }
                    }
                }
            }
        }

        depositing?.let { m ->
            AlertDialog(onDismissRequest = { depositing = null },
                title = { Text("Déposer ${m.displayName} ?") },
                text = { Text("Il quitte le PC de ${game.title} pour la banque. La sauvegarde d'avant est gardée en copie.") },
                confirmButton = { TextButton({
                    depositing = null
                    val st = storage ?: return@TextButton
                    scope.launch {
                        error = withContext(Dispatchers.IO) {
                            val entry = BankEntry.make(m, st.generation, game.id)
                            try { bank.add(entry) } catch (e: Exception) { return@withContext "La banque n'a pas pu être enregistrée : ${e.message}" }
                            try { st.remove(m); st.write(); null } catch (e: Exception) {
                                // The save wasn't changed: the Pokémon goes back out of the bank.
                                runCatching { bank.remove(entry) }
                                reopen()
                                e.message
                            }
                        }
                        reload()
                    }
                }) { Text("Déposer") } },
                dismissButton = { TextButton({ depositing = null }) { Text("Annuler") } })
        }
        withdrawing?.let { e ->
            AlertDialog(onDismissRequest = { withdrawing = null },
                title = { Text("Retirer ${e.displayName} ?") },
                text = { Text("Il va dans la première place libre des boîtes de ${game.title}.") },
                confirmButton = { TextButton({
                    withdrawing = null
                    val st = storage ?: return@TextButton
                    scope.launch {
                        error = withContext(Dispatchers.IO) {
                            try { st.deposit(e.data); st.write() } catch (x: Exception) { reopen(); return@withContext x.message }
                            try { bank.remove(e); null } catch (x: Exception) {
                                "Le Pokémon est arrivé dans le jeu, mais la banque n'a pas pu être mise à jour : il y figure encore."
                            }
                        }
                        reload()
                    }
                }) { Text("Retirer") } },
                dismissButton = { TextButton({ withdrawing = null }) { Text("Annuler") } })
        }
        error?.let { msg ->
            AlertDialog(onDismissRequest = { error = null }, title = { Text("Transfert impossible") }, text = { Text(msg) },
                confirmButton = { TextButton({ error = null }) { Text("OK") } })
        }
    }

    @Composable
    private fun MonRow(name: String, trainer: String, shiny: Boolean, level: Int, dex: Int?, onClick: () -> Unit) {
        Row(Modifier.fillMaxWidth().padding(vertical = 3.dp).background(Color.White.copy(alpha = 0.07f), RoundedCornerShape(12.dp))
            .clickable(onClick = onClick).padding(8.dp, 4.dp), verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.size(52.dp), contentAlignment = Alignment.Center) {
                if (dex != null) PokemonSprite(dex, Modifier.fillMaxSize(), shiny = shiny)
            }
            Spacer(Modifier.width(8.dp))
            Column(Modifier.weight(1f)) {
                Text(name, color = Color.White, fontWeight = FontWeight.SemiBold)
                Text(listOfNotNull(level.takeIf { it > 0 }?.let { "N. $it" }, "Dresseur $trainer").joinToString(" · "),
                    color = Color.White.copy(alpha = 0.55f), fontSize = 12.sp)
            }
            if (shiny) Text("✦", color = Color(0xFFFFD54F), fontSize = 16.sp)
        }
    }

    // ---- The Pokédex

    private class Record {
        var bank = 0
        var shiny = false
        val games = sortedSetOf<String>()
        val seen = sortedSetOf<String>()
        val owned get() = bank > 0 || games.isNotEmpty()
    }

    private fun scanDex(): Map<Int, Record> {
        val records = HashMap<Int, Record>()
        val gba = library.games().filter { it.console == "GBA" }
        for (e in bank.entries) {
            val dex = e.nationalDex(library, gba)?.takeIf { it in 1..MAX_DEX } ?: continue
            records.getOrPut(dex, ::Record).apply { bank++; if (e.isShiny) shiny = true }
        }
        for (game in library.games()) {
            if (!library.saveFile(game).isFile) continue
            val s = runCatching { PcStorage.open(library, game) }.getOrNull() ?: continue
            try {
                val mons = (0 until s.boxCount).flatMap { b -> s.mons(b).mapNotNull { m -> m.dex?.let { it to m.info.shiny } } } + s.team()
                for ((dex, shiny) in mons) if (dex in 1..MAX_DEX) records.getOrPut(dex, ::Record).apply { games += game.title; if (shiny) this.shiny = true }
                s.pokedex()?.let { (caught, seen) ->
                    for (d in caught) if (d in 1..MAX_DEX) records.getOrPut(d, ::Record).games += game.title
                    for (d in seen) if (d in 1..MAX_DEX) records.getOrPut(d, ::Record).seen += game.title
                }
            } finally {
                s.close()
            }
        }
        return records
    }

    @Composable
    private fun Pokedex() {
        var records by remember { mutableStateOf<Map<Int, Record>?>(null) }
        var region by remember { mutableIntStateOf(0) }
        var shown by remember { mutableStateOf<Int?>(null) }
        LaunchedEffect(Unit) { records = withContext(Dispatchers.IO) { scanDex() } }
        Page("Pokédex") { inner ->
            val all = records
            if (all == null) {
                Box(Modifier.fillMaxSize().padding(inner), contentAlignment = Alignment.Center) { CircularProgressIndicator() }
                return@Page
            }
            val range = REGIONS[region].second
            LazyVerticalGrid(GridCells.Adaptive(104.dp), Modifier.fillMaxSize().padding(inner),
                contentPadding = PaddingValues(12.dp, 4.dp, 12.dp, 30.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                item(span = { GridItemSpan(maxLineSpan) }) {
                    Column {
                        val caught = all.values.count { it.owned }
                        Text("$caught attrapés · ${all.values.count { !it.owned }} vus", color = Color.White, fontWeight = FontWeight.Bold,
                            fontSize = 18.sp)
                        Text("Dans la banque et dans les sauvegardes de tes jeux.", color = Color.White.copy(alpha = 0.55f), fontSize = 13.sp)
                        Spacer(Modifier.height(8.dp))
                        Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                            REGIONS.forEachIndexed { i, (name, r) ->
                                val n = r.count { all[it]?.owned == true }
                                FilterChip(selected = region == i, onClick = { region = i },
                                    label = { Text("$name\n$n/${r.count()}", fontSize = 11.sp, lineHeight = 13.sp, textAlign = TextAlign.Center) })
                            }
                        }
                    }
                }
                items(range.toList(), key = { it }) { dex ->
                    val r = all[dex]
                    val owned = r?.owned == true
                    val name = if (r != null) Pk.speciesName(5, dex) else "???"
                    Column(Modifier.fillMaxWidth()
                        .background(if (owned) Color(0xFF2E4A3A) else Color.White.copy(alpha = if (r != null) 0.08f else 0.04f), RoundedCornerShape(12.dp))
                        .clickable { shown = dex }.padding(8.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text("%03d".format(dex), color = Color.White.copy(alpha = 0.5f), fontSize = 11.sp, modifier = Modifier.weight(1f))
                            if (owned) Box(Modifier.size(8.dp).background(MaterialTheme.colorScheme.primary, CircleShape))
                            if (owned && r?.shiny == true) { Spacer(Modifier.width(4.dp)); Text("✦", color = Color(0xFFFFD54F), fontSize = 11.sp) }
                        }
                        // Caught: in colour (shiny when one is); seen: faded; never met: a silhouette (as on iPhone).
                        Box(Modifier.size(64.dp).alpha(if (owned || r == null) 1f else 0.45f), contentAlignment = Alignment.Center) {
                            PokemonSprite(dex, Modifier.fillMaxSize(), shiny = owned && r?.shiny == true, known = r != null)
                        }
                        Text(name, color = if (owned) Color.White else Color.White.copy(alpha = 0.5f), fontSize = 13.sp,
                            fontWeight = if (owned) FontWeight.SemiBold else FontWeight.Normal, maxLines = 1)
                    }
                }
            }
        }
        shown?.let { dex ->
            val r = records?.get(dex)
            AlertDialog(onDismissRequest = { shown = null }, confirmButton = { TextButton({ shown = null }) { Text("OK") } },
                title = { Text(if (r != null) "${"%03d".format(dex)} ${Pk.speciesName(5, dex)}" else "%03d ???".format(dex)) },
                text = {
                    Column {
                        var shiny by remember(dex) { mutableStateOf(r?.owned == true && r?.shiny == true) }
                        Box(Modifier.fillMaxWidth().height(140.dp).clickable(enabled = r?.owned == true) { shiny = !shiny },
                            contentAlignment = Alignment.Center) {
                            PokemonSprite(dex, Modifier.size(140.dp), shiny = shiny, known = r != null)
                        }
                        if (r?.owned == true) Text(if (shiny) "Chromatique (touche pour la couleur normale)" else "Touche pour voir sa couleur chromatique",
                            color = Color.White.copy(alpha = 0.5f), fontSize = 12.sp, modifier = Modifier.align(Alignment.CenterHorizontally))
                        Spacer(Modifier.height(8.dp))
                        if (r == null) Text("Pas encore rencontré.")
                        else {
                            if (r.bank > 0) Text("Dans la banque : ${r.bank}")
                            if (r.games.isNotEmpty()) Text("Attrapé dans : " + r.games.joinToString(", "))
                            val onlySeen = r.seen - r.games
                            if (onlySeen.isNotEmpty()) Text("Vu dans : " + onlySeen.joinToString(", "))
                            if (r.shiny) Text("Tu en as un chromatique ✦")
                        }
                    }
                })
        }
    }

    @Composable
    private fun Caption(text: String, modifier: Modifier = Modifier) {
        Text(text, modifier.padding(bottom = 4.dp), color = Color.White.copy(alpha = 0.55f), fontSize = 12.sp,
            fontWeight = FontWeight.Bold, letterSpacing = 1.sp)
    }

    private fun tint(generation: Int) = when (generation) {
        1, 2 -> Color(0xFF4A3F2C)
        4, 5 -> Color(0xFF2E3850)
        else -> Color(0xFF3A2A5A)
    }

    private fun generationName(g: Int) = when (g) { 1 -> "Game Boy (1re gén.)"; 2 -> "Game Boy Color (2e gén.)"; 4 -> "DS (4e gén.)"; 5 -> "DS (5e gén.)"; else -> "GBA (3e gén.)" }

    companion object {
        const val EXTRA_SCREEN = "screen"
        const val EXTRA_ROM = "rom"
        const val SCREEN_BANK = "bank"
        const val SCREEN_TRANSFER = "transfer"
        const val SCREEN_DEX = "dex"
        const val MAX_DEX = 649
        val REGIONS = listOf("Kanto" to 1..151, "Johto" to 152..251, "Hoenn" to 252..386, "Sinnoh" to 387..493, "Unys" to 494..649)

        fun open(context: Context, screen: String) =
            context.startActivity(Intent(context, BankActivity::class.java).putExtra(EXTRA_SCREEN, screen))

        fun openTransfer(context: Context, game: Game) =
            context.startActivity(Intent(context, BankActivity::class.java).putExtra(EXTRA_SCREEN, SCREEN_TRANSFER)
                .putExtra(EXTRA_ROM, game.file.path))
    }
}
