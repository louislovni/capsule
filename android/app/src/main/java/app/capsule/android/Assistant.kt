package app.capsule.android

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.foundation.layout.Box
import androidx.compose.ui.draw.alpha
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import org.json.JSONArray
import org.json.JSONObject

/** Capsule's own companion, the assistant: what the core reads of the running game (retro_pd_assist's JSON, the
 * same on iPhone and PC) - the team with IVs / EVs / nature / stats, and the place's wild Pokémon with their odds. */
object Assist {
    class Move(val name: String, val pp: Int)
    class Mon(
        val national: Int, val name: String, val nickname: String, val level: Int, val hp: Int, val maxHp: Int,
        val status: String, val shiny: Boolean, val egg: Boolean, val item: String?, val moves: List<Move>,
        val ivs: List<Int>?, val evs: List<Int>?, val stats: List<Int>?, val nature: String?, val natureUp: Int,
        val natureDown: Int, val hiddenPower: String?,
    ) {
        val title get() = if (egg) "Œuf" else nickname.ifBlank { name }
        /** The IVs added up, out of 186 (6 x 31). */
        val ivTotal get() = ivs?.sum()
    }
    class Item(val name: String, val count: Int)
    class Pocket(val name: String, val items: List<Item>)
    class Wild(val national: Int, val name: String, val minLevel: Int, val maxLevel: Int, val percent: Int, val caught: Boolean)
    class Method(val id: Int, val name: String, val wild: List<Wild>)
    class Data(
        val place: String, val money: Long, val team: List<Mon>, val foe: Mon?, val wildBattle: Boolean,
        val wild: List<Method>, val bag: List<Pocket>, val missing: Int?,
        /** The game's PC can be opened here; the REPEL's steps left; the Poké Balls in the bag. */
        val pc: Boolean = false, val repel: Int = 0, val balls: Int = 0,
    )

    private fun ints(a: JSONArray?) = a?.let { arr -> (0 until arr.length()).map { arr.getInt(it) } }

    private fun mon(o: JSONObject) = Mon(
        o.optInt("national"), o.optString("name"), o.optString("nickname"), o.optInt("level"), o.optInt("hp"),
        o.optInt("maxHp"), o.optString("status"), o.optBoolean("shiny"), o.optBoolean("egg"),
        o.optString("item").ifBlank { null },
        o.optJSONArray("moves")?.let { a -> (0 until a.length()).map { Move(a.getJSONObject(it).optString("name"), a.getJSONObject(it).optInt("pp")) } } ?: emptyList(),
        ints(o.optJSONArray("ivs")), ints(o.optJSONArray("evs")), ints(o.optJSONArray("stats")),
        o.optString("nature").ifBlank { null }, o.optInt("natureUp", -1), o.optInt("natureDown", -1),
        o.optString("hiddenPower").ifBlank { null },
    )

    fun parse(json: String): Data? = runCatching {
        val o = JSONObject(json)
        val team = o.optJSONArray("team")?.let { a -> (0 until a.length()).map { mon(a.getJSONObject(it)) } } ?: emptyList()
        val wild = o.optJSONArray("wild")?.let { a ->
            (0 until a.length()).map { i ->
                val m = a.getJSONObject(i)
                val list = m.optJSONArray("mons") ?: JSONArray()
                Method(m.optInt("methodId"), m.optString("method"), (0 until list.length()).map { j ->
                    val w = list.getJSONObject(j)
                    Wild(w.optInt("national"), w.optString("name"), w.optInt("minLevel"), w.optInt("maxLevel"), w.optInt("percent"), w.optBoolean("caught"))
                })
            }
        } ?: emptyList()
        val bag = o.optJSONArray("bag")?.let { a ->
            (0 until a.length()).map { i ->
                val p = a.getJSONObject(i)
                val list = p.optJSONArray("items") ?: JSONArray()
                Pocket(p.optString("pocket"), (0 until list.length()).map { j ->
                    Item(list.getJSONObject(j).optString("name"), list.getJSONObject(j).optInt("count"))
                })
            }
        } ?: emptyList()
        Data(o.optString("place"), o.optLong("money", -1), team, o.optJSONObject("foe")?.let(::mon),
            o.optBoolean("wildBattle"), wild, bag, if (o.has("missing")) o.optInt("missing") else null,
            o.optBoolean("pc"), o.optInt("repel"), o.optInt("balls"))
    }.getOrNull()

    /** pd_guide.h's PD_WILD_METHODS, in French. */
    fun methodName(m: Method) = if (m.id >= 100) m.name.ifBlank { "Autre" } else methodName(m.id)

    fun methodName(id: Int) = when (id) {
        0 -> "Herbes / grotte"; 1 -> "Surf"; 2 -> "Éclate-Roc"; 3 -> "Canne"; 4 -> "Super Canne"; 5 -> "Méga Canne"
        6 -> "Coup d'Boule"; 7 -> "Arbres rares"; else -> "Autre"
    }

    /** The stats' order in the JSON (HP, Atk, Def, Speed, Sp. Atk, Sp. Def) shown as the game's summary has them. */
    val ORDER = listOf(0, 1, 2, 4, 5, 3)
    val LABELS = listOf("PV", "Attaque", "Défense", "Atq. Spé.", "Déf. Spé.", "Vitesse")
}

private fun hpColor(f: Float) = when { f > 0.5f -> Color(0xFF6FD46F); f > 0.2f -> Color(0xFFF2C84B); else -> Color(0xFFE5534B) }

/** The team in small: each one's picture and HP bar (a tap opens the assistant on it). */
@Composable
fun TeamStrip(data: Assist.Data, modifier: Modifier = Modifier, open: (Int) -> Unit) {
    Row(modifier.clip(RoundedCornerShape(14.dp)).background(Color.Black.copy(alpha = 0.45f)).padding(horizontal = 4.dp, vertical = 3.dp),
        horizontalArrangement = Arrangement.spacedBy(2.dp)) {
        data.foe?.takeIf { !it.egg }?.let { foe ->
            // In a battle: the foe, with its IVs added up (a wild one's tell if it's worth catching).
            Column(Modifier.width(38.dp).clip(RoundedCornerShape(10.dp)).background(Color(0x8CBF3333)).clickable { open(0) },
                horizontalAlignment = Alignment.CenterHorizontally) {
                PokemonSprite(foe.national, Modifier.size(30.dp), shiny = foe.shiny)
                Text(foe.ivTotal?.let { "IV $it" } ?: "IV ?", color = Capsule.cream, fontSize = 8.sp, fontWeight = FontWeight.Black)
            }
        }
        data.team.forEachIndexed { i, m ->
            Column(Modifier.width(34.dp).clickable { open(i) }, horizontalAlignment = Alignment.CenterHorizontally) {
                Box(Modifier.size(30.dp), contentAlignment = Alignment.Center) {
                    if (!m.egg && m.national > 0) PokemonSprite(m.national, Modifier.size(30.dp), shiny = m.shiny)
                    else Text("🥚", fontSize = 16.sp)
                }
                val f = if (m.maxHp > 0) m.hp.toFloat() / m.maxHp else 0f
                Box(Modifier.width(28.dp).height(3.dp).clip(CircleShape).background(Color.White.copy(alpha = 0.2f))) {
                    Box(Modifier.fillMaxWidth(f.coerceIn(0f, 1f)).fillMaxHeight().background(hpColor(f)))
                }
            }
        }
    }
}

/** The assistant: ÉQUIPE (every member's IVs, EVs, nature, stats, moves) and ZONE (the place's wild Pokémon, with their odds). */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun AssistantSheet(data: Assist.Data?, map: android.graphics.Bitmap?, firstMon: Int, firstTab: Int = 0, close: () -> Unit) {
    var tab by remember { mutableIntStateOf(firstTab.coerceIn(0, 3)) }
    var picked by remember { mutableIntStateOf(firstMon) }
    ModalBottomSheet(onDismissRequest = close, sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true),
        containerColor = Capsule.black) {
        Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp)) {
            BigTitle("Assistant", size = 28)
            Row(Modifier.padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                listOf("Équipe", "Zone", "Sac", "Carte").forEachIndexed { i, label ->
                    Text(label, Modifier.weight(1f).clip(CircleShape)
                        .background(if (tab == i) Capsule.accent else Capsule.panel).clickable { tab = i }
                        .padding(vertical = 8.dp), color = Color.White, fontWeight = FontWeight.SemiBold, fontSize = 14.sp,
                        textAlign = androidx.compose.ui.text.style.TextAlign.Center)
                }
            }
            if (data == null) {
                Text("Pas de données pour ce jeu (pour l'instant : les jeux GBA et DS).", color = Capsule.cream.copy(alpha = 0.6f),
                    modifier = Modifier.padding(vertical = 24.dp))
                return@Column
            }
            SmallCaps(data.place.ifBlank { "Lieu inconnu" } + if (data.money >= 0) " · ${data.money} ¥" else "", Modifier.padding(top = 4.dp, bottom = 10.dp))
            when (tab) {
                0 -> TeamPage(data, picked) { picked = it }
                1 -> ZonePage(data)
                2 -> BagPage(data)
                else -> MapPage(map)
            }
            Spacer(Modifier.height(20.dp))
        }
    }
}

@Composable
private fun TeamPage(data: Assist.Data, picked: Int, pick: (Int) -> Unit) {
    Column(Modifier.fillMaxWidth().height(520.dp).verticalScroll(rememberScrollState())) { TeamPageBody(data, picked, pick) }
}

@Composable
private fun TeamPageBody(data: Assist.Data, picked: Int, pick: (Int) -> Unit) {
    data.foe?.let {
        // In a battle the foe comes first: a wild one's IVs say if it's worth catching.
        SmallCaps(if (data.wildBattle) "Pokémon sauvage" else "Adversaire")
        Spacer(Modifier.height(6.dp))
        MonCard(it)
        Spacer(Modifier.height(12.dp))
        SmallCaps("Ton équipe")
        Spacer(Modifier.height(6.dp))
    }
    if (data.team.isEmpty()) { Text("Pas encore de Pokémon dans l'équipe.", color = Capsule.cream.copy(alpha = 0.6f)); return }
    val i = picked.coerceIn(0, data.team.size - 1)
    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        data.team.forEachIndexed { k, m ->
            Box(Modifier.size(48.dp).clip(RoundedCornerShape(14.dp)).background(if (k == i) Capsule.accent.copy(alpha = 0.35f) else Capsule.panel)
                .clickable { pick(k) }, contentAlignment = Alignment.Center) {
                if (!m.egg && m.national > 0) PokemonSprite(m.national, Modifier.size(44.dp), shiny = m.shiny) else Text("🥚")
            }
        }
    }
    Spacer(Modifier.height(10.dp))
    MonCard(data.team[i])
}

@Composable
private fun BagPage(data: Assist.Data) {
    val pockets = data.bag.filter { it.items.isNotEmpty() }
    if (pockets.isEmpty()) {
        Text("Le sac est vide.", color = Capsule.cream.copy(alpha = 0.6f), modifier = Modifier.padding(vertical = 12.dp))
        return
    }
    LazyColumn(Modifier.fillMaxWidth().height(520.dp), contentPadding = PaddingValues(bottom = 12.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp)) {
        pockets.forEachIndexed { p, pocket ->
            item(key = "p$p") { SmallCaps(pocket.name, Modifier.padding(top = 8.dp)) }
            items(pocket.items.size, key = { "i${p}_$it" }) { k ->
                val item = pocket.items[k]
                Row(Modifier.fillMaxWidth().panel(14).padding(horizontal = 14.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text(item.name, Modifier.weight(1f), color = Capsule.cream, fontWeight = FontWeight.SemiBold, fontSize = 15.sp)
                    Text("× ${item.count}", color = Capsule.cream.copy(alpha = 0.7f), fontWeight = FontWeight.Black, fontSize = 15.sp)
                }
            }
        }
    }
}

@Composable
private fun MapPage(map: android.graphics.Bitmap?) {
    if (map == null) {
        Text("Pas de carte pour ce jeu.", color = Capsule.cream.copy(alpha = 0.6f), modifier = Modifier.padding(vertical = 12.dp))
        return
    }
    androidx.compose.foundation.Image(map.asImageBitmap(), "Carte", Modifier.fillMaxWidth().aspectRatio(map.width.toFloat() / map.height)
        .clip(RoundedCornerShape(16.dp)), filterQuality = androidx.compose.ui.graphics.FilterQuality.None,
        contentScale = androidx.compose.ui.layout.ContentScale.Fit)
    SmallCaps("Ta tête marque où tu es.", Modifier.padding(top = 8.dp), alpha = 0.4f)
}

@Composable
private fun MonCard(m: Assist.Mon) {
    Column(Modifier.fillMaxWidth().panel(24).padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            if (!m.egg && m.national > 0) PokemonSprite(m.national, Modifier.size(72.dp), shiny = m.shiny)
            Spacer(Modifier.width(10.dp))
            Column(Modifier.weight(1f)) {
                Text(m.title + if (m.shiny) " ✦" else "", color = Capsule.cream, fontWeight = FontWeight.Black, fontSize = 20.sp)
                SmallCaps(listOfNotNull(if (m.nickname.isNotBlank() && m.nickname != m.name) m.name else null, "N. ${m.level}",
                    "PV ${m.hp}/${m.maxHp}", m.status.ifBlank { null }).joinToString(" · "))
                if (m.nature != null) Text("Nature ${m.nature}" + (m.hiddenPower?.let { " · Puissance Cachée $it" } ?: ""),
                    color = Capsule.cream.copy(alpha = 0.75f), fontSize = 13.sp)
                m.item?.let { Text("Objet : $it", color = Capsule.cream.copy(alpha = 0.75f), fontSize = 13.sp) }
            }
        }
        if (m.ivs != null || m.evs != null || m.stats != null) {
            Row { Spacer(Modifier.width(78.dp)); Head("Stat", 46); Head("IV", 0, Modifier.weight(1f)); Head("EV", 0, Modifier.weight(1f)) }
            Assist.ORDER.forEachIndexed { row, s ->
                val up = m.natureUp == s
                val down = m.natureDown == s
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(Assist.LABELS[row] + if (up) " +" else if (down) " −" else "", Modifier.width(78.dp), fontSize = 13.sp,
                        color = when { up -> Color(0xFFFF8A65); down -> Color(0xFF64B5F6); else -> Capsule.cream.copy(alpha = 0.8f) })
                    Text(m.stats?.getOrNull(s)?.toString() ?: "–", Modifier.width(46.dp), color = Capsule.cream, fontWeight = FontWeight.Bold, fontSize = 14.sp)
                    Bar(m.ivs?.getOrNull(s), 31, Color(0xFF81C784), Modifier.weight(1f))
                    Spacer(Modifier.width(8.dp))
                    Bar(m.evs?.getOrNull(s), 252, Color(0xFF64B5F6), Modifier.weight(1f))
                }
            }
            SmallCaps(listOfNotNull(m.ivTotal?.let { "IV : $it / 186" }, m.evs?.let { "EV : ${it.sum()} / 510" }).joinToString(" · "), alpha = 0.45f)
        }
        if (m.moves.isNotEmpty()) {
            Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                m.moves.chunked(2).forEach { pair ->
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        pair.forEach { mv ->
                            Row(Modifier.weight(1f).clip(RoundedCornerShape(12.dp)).background(Color(0xFF26221F)).padding(10.dp, 8.dp)) {
                                Text(mv.name, Modifier.weight(1f), color = Capsule.cream, fontSize = 13.sp, maxLines = 1)
                                Text("${mv.pp} PP", color = Capsule.cream.copy(alpha = 0.5f), fontSize = 12.sp)
                            }
                        }
                        if (pair.size == 1) Spacer(Modifier.weight(1f))
                    }
                }
            }
        }
    }
}

@Composable
private fun Head(text: String, width: Int, modifier: Modifier = Modifier) {
    Text(text.uppercase(), if (width > 0) modifier.width(width.dp) else modifier, color = Capsule.cream.copy(alpha = 0.45f),
        fontSize = 10.sp, letterSpacing = 1.2.sp)
}

@Composable
private fun Bar(value: Int?, max: Int, color: Color, modifier: Modifier) {
    Row(modifier, verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.weight(1f).height(6.dp).clip(CircleShape).background(Color.White.copy(alpha = 0.1f))) {
            if (value != null) Box(Modifier.fillMaxWidth((value.toFloat() / max).coerceIn(0f, 1f)).fillMaxHeight()
                .background(if (max == 31 && value == 31) Color(0xFFFFD54F) else color))
        }
        Text(value?.toString() ?: "–", Modifier.width(30.dp).padding(start = 4.dp), color = Capsule.cream, fontSize = 12.sp)
    }
}

@Composable
private fun ZonePage(data: Assist.Data) {
    if (data.wild.isNotEmpty()) data.missing?.let { n ->
        Text(when (n) { 0 -> "Tout est attrapé ici !"; 1 -> "1 Pokémon pas encore attrapé ici"; else -> "$n Pokémon pas encore attrapés ici" },
            color = if (n == 0) Color(0xFF81D981) else Capsule.accent, fontWeight = FontWeight.Black, fontSize = 16.sp,
            modifier = Modifier.padding(bottom = 6.dp))
    }
    if (data.wild.isEmpty()) {
        Text("Pas de Pokémon sauvages ici.", color = Capsule.cream.copy(alpha = 0.6f), modifier = Modifier.padding(vertical = 12.dp))
        return
    }
    LazyColumn(Modifier.fillMaxWidth().height(460.dp), contentPadding = PaddingValues(bottom = 12.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp)) {
        data.wild.forEach { method ->
            item(key = "m${method.id}") { SmallCaps(Assist.methodName(method), Modifier.padding(top = 8.dp)) }
            items(method.wild, key = { "w${method.id}_${it.national}_${it.minLevel}" }) { w ->
                Row(Modifier.fillMaxWidth().panel(18).padding(8.dp), verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(48.dp), contentAlignment = Alignment.Center) {
                        if (w.national > 0) PokemonSprite(w.national, Modifier.size(48.dp))
                    }
                    Spacer(Modifier.width(8.dp))
                    Column(Modifier.weight(1f)) {
                        Text(w.name + if (w.caught) "  ●" else "", color = Capsule.cream, fontWeight = FontWeight.SemiBold, fontSize = 15.sp)
                        SmallCaps(if (w.minLevel == w.maxLevel) "N. ${w.minLevel}" else "N. ${w.minLevel}–${w.maxLevel}", alpha = 0.5f)
                    }
                    Column(horizontalAlignment = Alignment.End) {
                        Text("${w.percent} %", color = Capsule.cream, fontWeight = FontWeight.Black, fontSize = 17.sp)
                        Box(Modifier.width(70.dp).height(5.dp).clip(CircleShape).background(Color.White.copy(alpha = 0.1f))) {
                            Box(Modifier.fillMaxWidth((w.percent / 100f).coerceIn(0f, 1f)).fillMaxHeight().background(Capsule.accent))
                        }
                    }
                }
            }
        }
        item { SmallCaps("● = déjà attrapé", Modifier.padding(top = 6.dp), alpha = 0.4f) }
    }
}

/** The HUD's choices: which parts show, the size, how see-through, the corner (0 top right, 1 top left, 2 bottom right,
 *  3 bottom left). */
data class HudLook(
    val map: Boolean = true, val pc: Boolean = true, val bag: Boolean = true, val zone: Boolean = true, val repel: Boolean = true,
    val size: Float = 1f, val opacity: Float = 0.85f, val corner: Int = 0,
) {
    val leading get() = corner == 1 || corner == 3
    val top get() = corner <= 1

    companion object {
        val SIZES = listOf(0 to "Petite", 1 to "Normale", 2 to "Grande")
        val OPACITIES = listOf(40, 55, 70, 85, 100).map { it to "$it %" }
        val CORNERS = listOf(0 to "En haut à droite", 1 to "En haut à gauche", 2 to "En bas à droite", 3 to "En bas à gauche")
    }
}

/** Capsule's HUD: the region map with the player (a tap: the assistant's map), small round buttons - the game's PC, the bag
 *  (its Poké Balls), the place's wild Pokémon (how many are left to catch) - and the REPEL's steps. Minimal: icons and a
 *  number; each part, the size, the opacity and the corner are the player's (HudLook). */
@Composable
fun CapsuleHud(data: Assist.Data, map: android.graphics.Bitmap?, look: HudLook, modifier: Modifier = Modifier,
               open: (Int) -> Unit, pc: () -> Unit) {
    val k = look.size
    Column(modifier.alpha(look.opacity), horizontalAlignment = if (look.leading) Alignment.Start else Alignment.End,
        verticalArrangement = Arrangement.spacedBy((5 * k).dp)) {
        val buttons = @Composable {
            Row(horizontalArrangement = Arrangement.spacedBy((5 * k).dp)) {
                if (look.pc && data.pc) HudButton("PC", null, k, onClick = pc)
                if (look.bag) HudButton("◓", data.balls.takeIf { it > 0 }?.toString(), k) { open(2) }
                if (look.zone && data.wild.isNotEmpty())
                    HudButton("✿", data.missing?.takeIf { it > 0 }?.toString(), k, done = data.missing == 0) { open(1) }
            }
            if (look.repel && data.repel > 0) Text("◇ ${data.repel}", Modifier.clip(CircleShape).background(Color(0x66000000))
                .padding(horizontal = (7 * k).dp, vertical = (3 * k).dp), color = Color.White, fontSize = (10 * k).sp,
                fontWeight = FontWeight.Bold)
        }
        if (!look.top) buttons()
        if (look.map && map != null)
            androidx.compose.foundation.Image(map.asImageBitmap(), "Carte", Modifier.width((96 * k).dp)
                .aspectRatio(map.width.toFloat() / map.height).clip(RoundedCornerShape((8 * k).dp)).clickable { open(3) },
                filterQuality = androidx.compose.ui.graphics.FilterQuality.None,
                contentScale = androidx.compose.ui.layout.ContentScale.Fit)
        if (look.top) buttons()
    }
}

@Composable
private fun HudButton(label: String, badge: String?, k: Float, done: Boolean = false, onClick: () -> Unit) {
    Box {
        Box(Modifier.size((32 * k).dp).clip(CircleShape).background(Color(0x66000000)).clickable(onClick = onClick),
            contentAlignment = Alignment.Center) {
            Text(label, color = Color.White, fontSize = (if (label.length > 1) 10 else 15).times(k).sp, fontWeight = FontWeight.Bold)
        }
        if (badge != null) Text(badge, Modifier.align(Alignment.TopEnd).offset(x = (5 * k).dp, y = (-3 * k).dp).clip(CircleShape)
            .background(Capsule.accent).padding(horizontal = (4 * k).dp), color = Color.White, fontSize = (9 * k).sp,
            fontWeight = FontWeight.Bold)
        else if (done) Box(Modifier.align(Alignment.TopEnd).size((8 * k).dp).clip(CircleShape).background(Color(0xFF73D173)))
    }
}
