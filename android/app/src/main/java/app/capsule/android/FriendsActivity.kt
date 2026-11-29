package app.capsule.android

import android.content.Intent
import android.os.Bundle
import android.text.format.DateUtils
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay

/** "Amis", as on iPhone (App/Online/AccountViews.swift): the friend code, adding friends, who is online and on what
 * game, and asking to join a friend's game (Friends.kt). */
class FriendsActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        Friends.init(this)
        setContent { CapsuleTheme { Screen() } }
    }

    @OptIn(ExperimentalMaterial3Api::class)
    @Composable
    private fun Screen() {
        val friends by Friends.friends
        val statuses by Friends.statuses
        val outgoing by Friends.outgoing
        val err by Friends.error
        val busy by Friends.busy
        var addCode by remember { mutableStateOf("") }
        var renaming by remember { mutableStateOf<String?>(null) }

        LaunchedEffect(Unit) {
            Friends.refresh()
            while (true) {
                delay(20_000)
                Friends.refreshStatuses()
            }
        }

        Scaffold(containerColor = Capsule.black, topBar = {
            TopAppBar(title = { Text("Amis", fontWeight = FontWeight.Black, fontSize = 24.sp, color = Capsule.cream) },
                colors = TopAppBarDefaults.topAppBarColors(containerColor = Capsule.black),
                navigationIcon = { IconButton({ finish() }) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Retour") } },
                actions = { if (busy) CircularProgressIndicator(Modifier.size(20.dp).padding(end = 4.dp), strokeWidth = 2.dp) })
        }) { inner ->
            if (Cloud.uid(this) == null) {
                Box(Modifier.fillMaxSize().padding(inner).padding(24.dp)) {
                    Text("Connecte-toi d'abord à ton compte (sur l'accueil : Compte) pour avoir des amis.", color = Color.White.copy(alpha = 0.7f))
                }
                return@Scaffold
            }
            LazyColumn(Modifier.fillMaxSize().padding(inner), contentPadding = PaddingValues(16.dp, 4.dp, 16.dp, 40.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp)) {
                item {
                    Column(Modifier.fillMaxWidth().background(Capsule.panel, RoundedCornerShape(22.dp)).padding(16.dp)) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text(Friends.name.value.ifEmpty { "…" }, color = Color.White, fontWeight = FontWeight.Bold, fontSize = 18.sp,
                                modifier = Modifier.weight(1f))
                            TextButton({ renaming = Friends.name.value }) { Text("Renommer") }
                        }
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text("Ton code ami", color = Color.White.copy(alpha = 0.6f), modifier = Modifier.weight(1f))
                            Text(Friends.code.value, color = Capsule.cream, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Black, fontSize = 20.sp)
                            TextButton({
                                startActivity(Intent.createChooser(Intent(Intent.ACTION_SEND).setType("text/plain")
                                    .putExtra(Intent.EXTRA_TEXT, "Mon code ami Capsule : ${Friends.code.value}"), null))
                            }) { Text("Partager") }
                        }
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            OutlinedTextField(addCode, { addCode = it.uppercase() }, Modifier.weight(1f), singleLine = true,
                                label = { Text("Code d'un ami") })
                            Spacer(Modifier.width(8.dp))
                            Button({ Friends.addFriend(addCode); addCode = "" }, enabled = addCode.count { !it.isWhitespace() } == 6) { Text("Ajouter") }
                        }
                    }
                }

                outgoing?.let { o ->
                    item { Caption("REJOINDRE") }
                    item {
                        Column(Modifier.fillMaxWidth().background(Capsule.panel, RoundedCornerShape(18.dp)).padding(14.dp),
                            verticalArrangement = Arrangement.spacedBy(6.dp)) {
                            when (o) {
                                is Friends.Outgoing.Waiting -> Row(verticalAlignment = Alignment.CenterVertically) {
                                    CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp)
                                    Spacer(Modifier.width(10.dp))
                                    Text("Demande envoyée à ${o.friend}…", color = Color.White, modifier = Modifier.weight(1f))
                                    TextButton({ Friends.clearOutgoing() }) { Text("Annuler") }
                                }
                                is Friends.Outgoing.Pairing -> Row(verticalAlignment = Alignment.CenterVertically) {
                                    CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp)
                                    Spacer(Modifier.width(10.dp))
                                    Text("${o.friend} a accepté : connexion…", color = Color.White)
                                }
                                is Friends.Outgoing.Ready -> {
                                    Text("✓ ${o.friend} t'attend", color = Color(0xFF81C784), fontWeight = FontWeight.SemiBold)
                                    Button({
                                        Friends.clearOutgoing()
                                        startActivity(Intent(this@FriendsActivity, GameActivity::class.java).putExtra(GameActivity.EXTRA_ROM, o.game.file.path))
                                    }) { Text("Jouer") }
                                }
                                is Friends.Outgoing.Failed -> {
                                    Text(o.text, color = Color.White.copy(alpha = 0.75f))
                                    TextButton({ Friends.clearOutgoing() }) { Text("OK") }
                                }
                            }
                        }
                    }
                }

                val received = friends.filter { !it.accepted && !it.mine }
                if (received.isNotEmpty()) {
                    item { Caption("DEMANDES REÇUES") }
                    items(received, key = { "r" + it.pair }) { f ->
                        Row(Modifier.fillMaxWidth().background(Capsule.panel, RoundedCornerShape(18.dp)).padding(14.dp, 8.dp),
                            verticalAlignment = Alignment.CenterVertically) {
                            Text(f.name, color = Color.White, modifier = Modifier.weight(1f))
                            Button({ Friends.accept(f) }) { Text("Accepter") }
                            TextButton({ Friends.remove(f) }) { Text("Refuser", color = Color(0xFFFF8A80)) }
                        }
                    }
                }

                item { Caption("AMIS") }
                val accepted = friends.filter { it.accepted }.sortedBy { if (statuses[it.uid]?.online == true) 0 else 1 }
                if (accepted.isEmpty()) item {
                    Text("Pas encore d'amis : partage ton code, ou entre celui d'un ami.", color = Color.White.copy(alpha = 0.55f))
                }
                items(accepted, key = { "f" + it.pair }) { f ->
                    val st = statuses[f.uid]
                    var confirmRemove by remember { mutableStateOf(false) }
                    Row(Modifier.fillMaxWidth().background(Capsule.panel, RoundedCornerShape(18.dp)).padding(14.dp, 10.dp),
                        verticalAlignment = Alignment.CenterVertically) {
                        Box(Modifier.size(10.dp).background(if (st?.online == true) Color(0xFF66BB6A) else Color.Gray.copy(alpha = 0.5f), CircleShape))
                        Spacer(Modifier.width(10.dp))
                        Column(Modifier.weight(1f)) {
                            Text(f.name, color = Color.White, fontWeight = FontWeight.SemiBold)
                            Text(statusText(st), color = Color.White.copy(alpha = 0.55f), fontSize = 13.sp, maxLines = 1)
                        }
                        if (st != null && st.online && st.playing && st.coopKey.isNotEmpty())
                            Button({ join(f, st) }, enabled = outgoing == null) { Text("Rejoindre") }
                        TextButton({ confirmRemove = true }) { Text("⋯", color = Color.White.copy(alpha = 0.6f)) }
                    }
                    if (confirmRemove) AlertDialog(onDismissRequest = { confirmRemove = false }, containerColor = Capsule.panel,
                        title = { Text("Retirer ${f.name} ?") },
                        confirmButton = { TextButton({ confirmRemove = false; Friends.remove(f) }) { Text("Retirer", color = Color(0xFFFF8A80)) } },
                        dismissButton = { TextButton({ confirmRemove = false }) { Text("Annuler") } })
                }

                val sent = friends.filter { !it.accepted && it.mine }
                if (sent.isNotEmpty()) {
                    item { Caption("DEMANDES ENVOYÉES") }
                    items(sent, key = { "s" + it.pair }) { f ->
                        Row(Modifier.fillMaxWidth().background(Capsule.panel, RoundedCornerShape(18.dp)).padding(14.dp, 8.dp),
                            verticalAlignment = Alignment.CenterVertically) {
                            Text(f.name, color = Color.White, modifier = Modifier.weight(1f))
                            Text("En attente", color = Color.White.copy(alpha = 0.5f))
                            TextButton({ Friends.remove(f) }) { Text("Annuler") }
                        }
                    }
                }
            }
        }

        err?.let {
            AlertDialog(onDismissRequest = { Friends.error.value = null }, containerColor = Capsule.panel,
                title = { Text("Erreur") }, text = { Text(it) },
                confirmButton = { TextButton({ Friends.error.value = null }) { Text("OK") } })
        }
        renaming?.let { current ->
            var text by remember { mutableStateOf(current) }
            AlertDialog(onDismissRequest = { renaming = null }, containerColor = Capsule.panel,
                title = { Text("Ton nom") },
                text = { OutlinedTextField(text, { text = it.take(40) }, singleLine = true, label = { Text("Le nom que tes amis voient") }) },
                confirmButton = { TextButton({ renaming = null; Friends.rename(text) }) { Text("Enregistrer") } },
                dismissButton = { TextButton({ renaming = null }) { Text("Annuler") } })
        }
    }

    private fun statusText(st: Friends.Status?): String = when {
        st == null || st.at == 0L -> "Hors ligne"
        !st.online -> "Vu " + DateUtils.getRelativeTimeSpanString(st.at, System.currentTimeMillis(), DateUtils.MINUTE_IN_MILLIS)
        st.playing -> "Joue à ${st.game}"
        else -> "En ligne"
    }

    /** Asks to join [f]'s game with this player's game of the same ROM. */
    private fun join(f: Friends.Friend, st: Friends.Status) {
        val mine = GameLibrary(this).games().firstOrNull { it.sha1.equals(st.rom, ignoreCase = true) }
        if (mine == null) {
            Friends.error.value = "Il te faut le même jeu que ${f.name} (${st.game}), la même version de la cartouche."
            return
        }
        Friends.askToJoin(f, st, mine)
    }

    @Composable
    private fun Caption(text: String) {
        Text(text, Modifier.padding(top = 14.dp, bottom = 2.dp), color = Color.White.copy(alpha = 0.55f), fontSize = 12.sp,
            fontWeight = FontWeight.Bold, letterSpacing = 1.sp)
    }
}
