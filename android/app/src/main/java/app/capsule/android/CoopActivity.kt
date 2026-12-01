package app.capsule.android

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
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
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

/** "Jouer ensemble", as on iPhone (App/Coop/CoopView.swift): pick your Emerald, FireRed or LeafGreen game, pair it with a
 * player nearby (both on the same Wi-Fi, iPhone, PC or Android), then play: each sees the other's hero on the map,
 * joins the other's battles (Emerald) and trades from the game's menu. */
class CoopActivity : ComponentActivity() {
    private var pairing = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        CoopService.start(this)
        setContent { CapsuleTheme { Screen() } }
    }

    override fun onDestroy() {
        super.onDestroy()
        if (pairing && isFinishing) CoopService.closePairing()
    }

    @OptIn(ExperimentalMaterial3Api::class)
    @Composable
    private fun Screen() {
        val st by CoopService.state
        val ready by CoopService.gameReady
        var candidates by remember { mutableStateOf<List<Game>?>(null) }
        var picked by remember { mutableStateOf<Game?>(null) }
        var codeText by remember { mutableStateOf("") }

        fun pick(g: Game) {
            if (pairing) { CoopService.closePairing(); pairing = false }
            picked = g
            CoopService.use(this, g)
        }

        LaunchedEffect(Unit) {
            val found = withContext(Dispatchers.IO) { GameLibrary(this@CoopActivity).games().filter { CoopService.isCoopGame(it) } }
            candidates = found
            found.firstOrNull()?.let { pick(it) }
        }

        Scaffold(containerColor = Capsule.black, topBar = {
            TopAppBar(title = { Text("Jouer ensemble", fontWeight = FontWeight.Black, fontSize = 24.sp, color = Capsule.cream) }, colors = androidx.compose.material3.TopAppBarDefaults.topAppBarColors(containerColor = Capsule.black),
                navigationIcon = { IconButton({ finish() }) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Retour") } })
        }) { inner ->
            LazyColumn(Modifier.fillMaxSize().padding(inner), contentPadding = PaddingValues(16.dp, 4.dp, 16.dp, 40.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp)) {
                item {
                    Column(Modifier.fillMaxWidth().background(Capsule.panel, RoundedCornerShape(24.dp)).padding(14.dp),
                        verticalArrangement = Arrangement.spacedBy(5.dp)) {
                        listOf(
                            "Jusqu'à 4 joueurs : vous vous voyez sur la carte, chacun dans sa propre partie",
                            "Avec « Monstre qui suit », chacun voit aussi celui qui suit les autres (ta cartouche DS de 4e génération sert à les dessiner)",
                            "Un combat qui commence près de l'autre (8 pas au plus) peut se faire à deux : il est invité à le rejoindre",
                            "Champions et dresseurs de l'histoire : tenez-vous tous les deux devant lui, puis chacun lui parle",
                            "Échanges : depuis le menu du jeu, avec le joueur le plus proche de toi sur la carte, aussi avec un iPhone ou un PC",
                            "Un jeu GBA compatible avec le jeu à deux, le même des deux côtés (français ou anglais)",
                            if (CoopService.remoteAvailable) "Sur le même Wi-Fi, ou à distance (4G, autre Wi-Fi) avec un code" else "Sur le même Wi-Fi pour l'instant",
                        ).forEach { Text("• $it", color = Color.White.copy(alpha = 0.65f), fontSize = 13.sp) }
                    }
                }
                item { Caption("TA PARTIE") }
                val list = candidates
                when {
                    list == null -> item {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp)
                            Spacer(Modifier.width(10.dp))
                            Text("Recherche des jeux compatibles dans tes jeux…", color = Color.White.copy(alpha = 0.6f))
                        }
                    }
                    list.isEmpty() -> item {
                        Text("Aucun jeu compatible avec le jeu à deux dans tes jeux (la cartouche d'origine, en français ou en anglais).",
                            color = Color.White.copy(alpha = 0.6f))
                    }
                    else -> {
                        items(list, key = { it.file.path }) { g ->
                            Row(Modifier.fillMaxWidth().background(Capsule.panel, RoundedCornerShape(18.dp))
                                .clickable { pick(g) }.padding(14.dp, 12.dp), verticalAlignment = Alignment.CenterVertically) {
                                Text(g.title, color = Color.White, modifier = Modifier.weight(1f))
                                if (picked == g) Text("✓", color = Capsule.accent, fontWeight = FontWeight.Bold)
                            }
                        }
                        if (picked != null && !ready) item {
                            Text("Lance d'abord cette partie et sauvegarde une fois : il faut un dresseur dans la sauvegarde.",
                                color = Color.White.copy(alpha = 0.55f), fontSize = 13.sp)
                        }
                    }
                }

                val group = st.pairs.filter { it.current }
                if (group.isNotEmpty() && picked != null) {
                    item { Caption(if (group.size > 1) "TON GROUPE" else "TON PARTENAIRE") }
                    item {
                        group.forEach { Text("✓ ${it.partner}", color = Color.White, fontWeight = FontWeight.SemiBold) }
                        Text((if (CoopService.remoteAvailable) "Lancez le jeu chacun de votre côté, où que vous soyez : vous vous verrez sur la carte." else "Lancez le jeu chacun de votre côté, sur le même Wi-Fi : vous vous verrez sur la carte.") + " Les échanges marchent sur les jeux compatibles, avec le joueur le plus proche ; les combats à deux, sur certains jeux seulement.",
                            color = Color.White.copy(alpha = 0.55f), fontSize = 13.sp)
                        TextButton({ CoopService.forget(group.first()) }) {
                            Text(if (group.size > 1) "Quitter le groupe" else "Oublier ce partenaire", color = Color(0xFFFF8A80))
                        }
                    }
                }
                if (picked != null && ready && group.size < CoopService.GROUP_MAX) {
                    // A room: one player creates it (a code, and listed on the Wi-Fi), up to 3 others come in with it.
                    val dim = Color.White.copy(alpha = 0.6f)
                    if (st.roomOpen) {
                        item { Caption("TA SALLE") }
                        item {
                            Column(Modifier.fillMaxWidth().background(Capsule.panel, RoundedCornerShape(18.dp)).padding(14.dp),
                                verticalArrangement = Arrangement.spacedBy(6.dp)) {
                                if (CoopService.remoteAvailable) {
                                    val code = CoopService.remoteCode.value
                                    Row(verticalAlignment = Alignment.CenterVertically) {
                                        Text("Code de la salle", color = Color.White, modifier = Modifier.weight(1f))
                                        if (code.isNullOrEmpty()) {
                                            if (code != null) CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp)
                                        } else {
                                            Text(code, color = Color.White, fontWeight = FontWeight.Black, fontSize = 22.sp,
                                                fontFamily = androidx.compose.ui.text.font.FontFamily.Monospace)
                                            TextButton({
                                                startActivity(android.content.Intent.createChooser(android.content.Intent(android.content.Intent.ACTION_SEND)
                                                    .setType("text/plain").putExtra(android.content.Intent.EXTRA_TEXT, "Le code de ma salle pour jouer ensemble sur Capsule : $code"), null))
                                            }) { Text("Partager") }
                                        }
                                    }
                                    CoopService.remoteError.value?.let { Text(it, color = Color(0xFFFF8A80), fontSize = 13.sp) }
                                }
                                Text("Joueurs : ${group.size + 1} / 4", color = Color.White, fontWeight = FontWeight.SemiBold)
                                Row(verticalAlignment = Alignment.CenterVertically) {
                                    CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp)
                                    Spacer(Modifier.width(10.dp)); Text("En attente des joueurs…", color = dim)
                                }
                                Text(if (CoopService.remoteAvailable) "Donne le code aux autres joueurs (il marche 15 minutes) : chacun le tape dans « Rejoindre une salle ». Sur le même Wi-Fi, ta salle apparaît aussi chez eux. Garde cet écran ouvert pendant qu'ils arrivent."
                                    else "Sur le même Wi-Fi, ta salle apparaît chez les autres joueurs. Garde cet écran ouvert pendant qu'ils arrivent.",
                                    color = Color.White.copy(alpha = 0.5f), fontSize = 12.sp)
                                TextButton({ pairing = false; CoopService.closePairing() }) { Text("Fermer la salle", color = Color(0xFFFF8A80)) }
                            }
                        }
                    } else when (st.pairStep) {
                        CoopNative.PAIR_CONNECTING, CoopNative.PAIR_CONFIRM, CoopNative.PAIR_WAITING -> {
                            item { Caption("REJOINDRE UNE SALLE") }
                            item {
                                Row(verticalAlignment = Alignment.CenterVertically) {
                                    CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp)
                                    Spacer(Modifier.width(10.dp))
                                    Text(if (st.partnerName.isEmpty()) "Connexion à la salle…" else "Entrée dans la salle de ${st.partnerName}…", color = Color.White)
                                }
                                TextButton({ pairing = false; CoopService.closePairing() }) { Text("Annuler") }
                            }
                        }
                        CoopNative.PAIR_FAILED -> {
                            item { Caption("SALLE") }
                            item {
                                Text(failText(st.pairFail), color = Color.White.copy(alpha = 0.7f))
                                Button({ pairing = false; CoopService.closePairing() }) { Text("OK") }
                            }
                        }
                        else -> {
                            item {
                                Button({ pairing = true; CoopService.openRoom() }, Modifier.fillMaxWidth()) {
                                    Text(if (group.isEmpty()) "Créer une salle" else "Ouvrir la salle à d'autres joueurs")
                                }
                                Text("Tu crées la salle, les autres la rejoignent avec son code : jusqu'à 4 joueurs.",
                                    color = Color.White.copy(alpha = 0.5f), fontSize = 12.sp)
                            }
                            item { Caption("REJOINDRE UNE SALLE") }
                            item {
                                Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                                    if (CoopService.remoteAvailable) {
                                        OutlinedTextField(codeText, { codeText = it.uppercase() }, Modifier.fillMaxWidth(),
                                            label = { Text("Code de la salle") }, singleLine = true)
                                        if (codeText.count { it.isLetterOrDigit() } >= 6)
                                            Button({ pairing = true; CoopService.joinRoom(codeText) }) { Text("Rejoindre") }
                                        CoopService.remoteError.value?.let { Text(it, color = Color(0xFFFF8A80), fontSize = 13.sp) }
                                    }
                                    if (st.nearby.isEmpty()) Text("Les salles ouvertes sur ton Wi-Fi apparaissent ici.", color = dim, fontSize = 13.sp)
                                    st.nearby.forEach { p ->
                                        Row(Modifier.fillMaxWidth().background(Color(0xFF26221F), RoundedCornerShape(18.dp))
                                            .clickable { pairing = true; CoopService.joinRoomKey(p.key) }.padding(14.dp, 12.dp)) {
                                            Text("Salle de " + p.label.ifEmpty { "un joueur" }, color = Color.White)
                                        }
                                    }
                                    TextButton({ CoopService.refreshNearby() }) { Text("Chercher à nouveau") }
                                }
                            }
                        }
                    }
                }

                val others = st.pairs.filter { !it.current }
                if (others.isNotEmpty()) {
                    item { Caption("AUTRES PARTENAIRES") }
                    items(others, key = { "p${it.index}" }) { p ->
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text(p.partner, color = Color.White, modifier = Modifier.weight(1f))
                            TextButton({ CoopService.forget(p) }) { Text("Oublier", color = Color(0xFFFF8A80)) }
                        }
                    }
                }
            }
        }

        if (st.pairStep == CoopNative.PAIR_CONFIRM) {
            AlertDialog(onDismissRequest = {},
                title = { Text("Jouer avec ${st.partnerName} ?") },
                text = { Text("Dresseur ${st.partnerName}, ID ${"%05d".format(st.partnerId)}. Accepte seulement si c'est bien la personne avec qui tu veux jouer.") },
                confirmButton = { TextButton({ CoopService.accept() }) { Text("Accepter") } },
                dismissButton = { TextButton({ CoopService.deny() }) { Text("Refuser") } })
        }
    }

    private fun failText(code: Int) = when (code) {
        1 -> "L'autre appareil a une version de la coop différente : mets à jour les deux apps."
        2 -> "L'autre joueur n'a pas le même jeu (ou pas la même version)."
        3 -> "C'est la même sauvegarde des deux côtés : chacun doit avoir sa propre partie."
        4 -> "La salle est complète (4 joueurs au plus)."
        5 -> "L'association a été refusée."
        7 -> "Pas de réponse à temps."
        8 -> "Ce code d'invitation n'est pas valable."
        9 -> "Choisis d'abord ta partie."
        else -> if (CoopService.remoteAvailable) "La connexion n'a pas abouti. À distance : l'autre joueur doit avoir « Jouer ensemble » ouvert sur l'invitation." else "La connexion n'a pas abouti. Vérifiez que vous êtes sur le même Wi-Fi."
    }

    @Composable
    private fun Caption(text: String) {
        Text(text, Modifier.padding(top = 14.dp, bottom = 2.dp), color = Color.White.copy(alpha = 0.55f), fontSize = 12.sp,
            fontWeight = FontWeight.Bold, letterSpacing = 1.sp)
    }
}
