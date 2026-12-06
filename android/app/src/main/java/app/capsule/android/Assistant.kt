package app.capsule.android

import androidx.compose.runtime.mutableStateOf
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.foundation.gestures.detectTapGestures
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
import androidx.compose.ui.draw.drawBehind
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
 * same on iPhone and PC) - the team with IVs / EVs / nature / stats, and the place's wild creature with their odds. */
object Assist {
    class Move(val name: String, val pp: Int)
    class NextMove(val name: String, val level: Int)
    class Evolution(val name: String, val national: Int, val how: String, val level: Int)
    class Mon(
        val national: Int, val name: String, val nickname: String, val level: Int, val hp: Int, val maxHp: Int,
        val status: String, val shiny: Boolean, val egg: Boolean, val item: String?, val moves: List<Move>,
        val ivs: List<Int>?, val evs: List<Int>?, val stats: List<Int>?, val nature: String?, val natureUp: Int,
        val natureDown: Int, val hiddenPower: String?,
        /** What comes next: the moves at the levels ahead, and its evolutions. */
        val nextMoves: List<NextMove> = emptyList(), val evolutions: List<Evolution> = emptyList(),
        /** A foe's types and what hits it how (x: percent of a normal hit: 400, 200, 50, 25, 0). */
        val types: List<String> = emptyList(), val weak: List<Matchup> = emptyList(),
        val resist: List<Matchup> = emptyList(), val immune: List<Matchup> = emptyList(),
    ) {
        val title get() = if (egg) "Œuf" else nickname.ifBlank { name }
        /** The IVs added up, out of 186 (6 x 31). */
        val ivTotal get() = ivs?.sum()
    }
    class Matchup(val type: String, val x: Int)
    class Item(val name: String, val count: Int)
    class Pocket(val name: String, val items: List<Item>)
    class Wild(val national: Int, val name: String, val minLevel: Int, val maxLevel: Int, val percent: Int, val caught: Boolean)
    class Method(val id: Int, val name: String, val wild: List<Wild>)
    class Data(
        val place: String, val money: Long, val team: List<Mon>, val foe: Mon?, val wildBattle: Boolean,
        val wild: List<Method>, val bag: List<Pocket>, val missing: Int?,
        /** The game's PC can be opened here; the REPEL's steps left; the balls in the bag. */
        val pc: Boolean = false, val repel: Int = 0, val balls: Int = 0,
        /** The map's items (on the ground, hidden, given by someone) and how many are still to take. */
        val items: List<ZoneItem> = emptyList(), val itemsLeft: Int? = null,
    )
    class ZoneItem(val name: String, val kind: String, val got: Boolean)
    /** A place picked on the map (lr_assist_zone): its wild monster and items. */
    class Zone(val place: String, val here: Boolean, val data: Data)

    fun parseZone(json: String): Zone? = runCatching {
        val o = JSONObject(json)
        parse(json)?.let { Zone(o.optString("place"), o.optBoolean("here"), it) }
    }.getOrNull()

    private fun ints(a: JSONArray?) = a?.let { arr -> (0 until arr.length()).map { arr.getInt(it) } }

    private fun mon(o: JSONObject) = Mon(
        o.optInt("national"), o.optString("name"), o.optString("nickname"), o.optInt("level"), o.optInt("hp"),
        o.optInt("maxHp"), o.optString("status"), o.optBoolean("shiny"), o.optBoolean("egg"),
        o.optString("item").ifBlank { null },
        o.optJSONArray("moves")?.let { a -> (0 until a.length()).map { Move(a.getJSONObject(it).optString("name"), a.getJSONObject(it).optInt("pp")) } } ?: emptyList(),
        ints(o.optJSONArray("ivs")), ints(o.optJSONArray("evs")), ints(o.optJSONArray("stats")),
        o.optString("nature").ifBlank { null }, o.optInt("natureUp", -1), o.optInt("natureDown", -1),
        o.optString("hiddenPower").ifBlank { null },
        o.optJSONArray("nextMoves")?.let { a -> (0 until a.length()).map { NextMove(a.getJSONObject(it).optString("name"), a.getJSONObject(it).optInt("level")) } } ?: emptyList(),
        o.optJSONArray("evolutions")?.let { a -> (0 until a.length()).map { i -> a.getJSONObject(i).let { e ->
            Evolution(e.optString("name"), e.optInt("national"), e.optString("how"), e.optInt("level")) } } } ?: emptyList(),
        o.optJSONArray("types")?.let { a -> (0 until a.length()).map { a.getString(it) } } ?: emptyList(),
        matchups(o.optJSONArray("weak")), matchups(o.optJSONArray("resist")), matchups(o.optJSONArray("immune")),
    )

    private fun matchups(a: JSONArray?) =
        a?.let { arr -> (0 until arr.length()).map { Matchup(arr.getJSONObject(it).optString("type"), arr.getJSONObject(it).optInt("x")) } }
            ?: emptyList()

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
            o.optBoolean("pc"), o.optInt("repel"), o.optInt("balls"),
            o.optJSONArray("items")?.let { a -> (0 until a.length()).map { i -> a.getJSONObject(i).let { ZoneItem(it.optString("name"), it.optString("kind"), it.optBoolean("got")) } } } ?: emptyList(),
            if (o.has("itemsLeft")) o.optInt("itemsLeft") else null)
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

/** The team in small, in the HUD's pixel art: a Gen 3 menu frame, each one's picture and a pixel HP bar in the games'
 *  colours (a tap opens the assistant on it); in a battle, the foe first in a red frame with its IVs added up. The HUD's
 *  size and opacity apply (look). */
@Composable
fun TeamStrip(data: Assist.Data, look: HudLook, modifier: Modifier = Modifier, open: (Int) -> Unit) {
    val p = Pixel.unit(look.size)
    Row(modifier.alpha(look.opacity), horizontalArrangement = Arrangement.spacedBy(p)) {
        data.foe?.takeIf { !it.egg }?.let { foe ->
            // In a battle: the foe, with its IVs added up (a wild one's tell if it's worth catching).
            Column(Modifier.clickable { open(0) }.pixelFrame(p, rim = Color(0xFFE08078), fill = Color(0xFFFADED6)).padding(p * 2)
                .width(p * 18), horizontalAlignment = Alignment.CenterHorizontally) {
                MonSprite(foe.national, Modifier.size(p * 15), shiny = foe.shiny)
                Text(foe.ivTotal?.let { "IV$it" } ?: "IV?", color = Pixel.INK, fontWeight = FontWeight.Black, maxLines = 1,
                    fontSize = with(androidx.compose.ui.platform.LocalDensity.current) { (p * 4.5f).toSp() },
                    fontFamily = androidx.compose.ui.text.font.FontFamily.Monospace)
            }
        }
        Row(Modifier.pixelFrame(p).padding(p * 3), horizontalArrangement = Arrangement.spacedBy(p)) {
            data.team.forEachIndexed { i, m ->
                Column(Modifier.width(p * 17).clickable { open(i) }, horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(p)) {
                    Box(Modifier.size(p * 15), contentAlignment = Alignment.Center) {
                        if (!m.egg && m.national > 0) MonSprite(m.national, Modifier.size(p * 15), shiny = m.shiny)
                        else Text("🥚", fontSize = with(androidx.compose.ui.platform.LocalDensity.current) { (p * 7.5f).toSp() })
                    }
                    PixelHPBar(if (m.maxHp > 0) m.hp.toFloat() / m.maxHp else 0f, p)
                }
            }
        }
    }
}

/** A Gen 3 HP bar in pixels: a dark outline, the empty part dark green, the HP green, yellow below half, red below a fifth. */
@Composable
fun PixelHPBar(f: Float, p: androidx.compose.ui.unit.Dp) {
    androidx.compose.foundation.Canvas(Modifier.size(p * 16, p * 4)) {
        val px = p.toPx()
        fun r(x: Float, y: Float, w: Float, h: Float, c: Color) =
            drawRect(c, androidx.compose.ui.geometry.Offset(x * px, y * px), androidx.compose.ui.geometry.Size(w * px, h * px))
        r(1f, 0f, 14f, 4f, Pixel.INK)
        r(0f, 1f, 16f, 2f, Pixel.INK)
        r(1f, 1f, 14f, 2f, Color(0xFF4F6859))
        val fill = kotlin.math.ceil(14 * f.coerceIn(0f, 1f))
        val c = when { f > 0.5f -> Color(0xFF70F8A8); f > 0.2f -> Color(0xFFF8E038); else -> Color(0xFFF85838) }
        if (fill > 0) r(1f, 1f, fill, 2f, c)
    }
}

/** The assistant: ÉQUIPE (every member's IVs, EVs, nature, stats, moves) and ZONE (the place's wild creature, with their odds). */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun AssistantSheet(data: Assist.Data?, map: android.graphics.Bitmap?, firstMon: Int, firstTab: Int = 0,
                   zoneAt: ((Int, Int, (Assist.Zone?) -> Unit) -> Unit)? = null, close: () -> Unit) {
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
                else -> MapPage(map, zoneAt)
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
        SmallCaps(if (data.wildBattle) "Sauvage" else "Adversaire")
        Spacer(Modifier.height(6.dp))
        MonCard(it)
        Spacer(Modifier.height(12.dp))
        SmallCaps("Ton équipe")
        Spacer(Modifier.height(6.dp))
    }
    if (data.team.isEmpty()) { Text("Pas encore de monstre dans l'équipe.", color = Capsule.cream.copy(alpha = 0.6f)); return }
    val i = picked.coerceIn(0, data.team.size - 1)
    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        data.team.forEachIndexed { k, m ->
            Box(Modifier.size(48.dp).clip(RoundedCornerShape(14.dp)).background(if (k == i) Capsule.accent.copy(alpha = 0.35f) else Capsule.panel)
                .clickable { pick(k) }, contentAlignment = Alignment.Center) {
                if (!m.egg && m.national > 0) MonSprite(m.national, Modifier.size(44.dp), shiny = m.shiny) else Text("🥚")
            }
        }
    }
    Spacer(Modifier.height(10.dp))
    MonCard(data.team[i])
}

@Composable
private fun BagPage(data: Assist.Data) {
    val pockets = data.bag.filter { it.items.isNotEmpty() }
    if (pockets.isEmpty() && data.items.isEmpty()) {
        Text("Le sac est vide.", color = Capsule.cream.copy(alpha = 0.6f), modifier = Modifier.padding(vertical = 12.dp))
        return
    }
    LazyColumn(Modifier.fillMaxWidth().height(520.dp), contentPadding = PaddingValues(bottom = 12.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp)) {
        if (data.items.isNotEmpty()) {
            val left = data.itemsLeft ?: 0
            item(key = "zl") {
                Text(when (left) { 0 -> "Tous les objets d'ici sont pris !"; 1 -> "1 objet à récupérer ici"; else -> "$left objets à récupérer ici" },
                    color = if (left == 0) Color(0xFF81D981) else Capsule.accent, fontWeight = FontWeight.Black, fontSize = 15.sp)
            }
            items(data.items.size, key = { "z$it" }) { k ->
                val it = data.items[k]
                Row(Modifier.fillMaxWidth().panel(14).padding(horizontal = 14.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text(it.name, Modifier.weight(1f), color = Capsule.cream.copy(alpha = if (it.got) 0.4f else 1f), fontWeight = FontWeight.SemiBold,
                        fontSize = 15.sp, textDecoration = if (it.got) androidx.compose.ui.text.style.TextDecoration.LineThrough else null)
                    SmallCaps(if (it.got) "pris" else it.kind, alpha = if (it.got) 0.35f else 0.6f)
                }
            }
            if (pockets.isNotEmpty()) item(key = "sac") { SmallCaps("Sac", Modifier.padding(top = 10.dp)) }
        }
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
private fun MapPage(map: android.graphics.Bitmap?, zoneAt: ((Int, Int, (Assist.Zone?) -> Unit) -> Unit)?) {
    if (map == null) {
        Text("Pas de carte pour ce jeu.", color = Capsule.cream.copy(alpha = 0.6f), modifier = Modifier.padding(vertical = 12.dp))
        return
    }
    var zone by remember { mutableStateOf<Assist.Zone?>(null) }
    var empty by remember { mutableStateOf(false) }
    var width by remember { mutableIntStateOf(1) }
    Column(Modifier.fillMaxWidth().height(560.dp).verticalScroll(rememberScrollState())) {
        androidx.compose.foundation.Image(map.asImageBitmap(), "Carte", Modifier.fillMaxWidth().aspectRatio(map.width.toFloat() / map.height)
            .clip(RoundedCornerShape(16.dp))
            .onSizeChanged { width = it.width.coerceAtLeast(1) }
            .pointerInput(map, zoneAt) {
                detectTapGestures { p ->
                    val scale = map.width.toFloat() / width
                    zoneAt?.invoke((p.x * scale).toInt(), (p.y * scale).toInt()) { z -> zone = z; empty = z == null }
                }
            }, filterQuality = androidx.compose.ui.graphics.FilterQuality.None,
            contentScale = androidx.compose.ui.layout.ContentScale.Fit)
        SmallCaps(if (zoneAt == null) "Ta tête marque où tu es." else "Ta tête marque où tu es. Touche un endroit : ses Pokémon et ses objets.",
            Modifier.padding(top = 8.dp), alpha = 0.4f)
        zone?.let { z ->
            Text(z.place + if (z.here) " · tu es ici" else "", color = Capsule.cream, fontWeight = FontWeight.Black, fontSize = 18.sp,
                modifier = Modifier.padding(top = 10.dp, bottom = 6.dp))
            val d = z.data
            if (d.wild.isEmpty()) Text("Pas de monstres sauvages.", color = Capsule.cream.copy(alpha = 0.6f))
            else {
                d.missing?.let { n ->
                    Text(when (n) { 0 -> "Tout est attrapé !"; 1 -> "1 monstre pas encore attrapé"; else -> "$n monstres pas encore attrapés" },
                        color = if (n == 0) Color(0xFF81D981) else Capsule.accent, fontWeight = FontWeight.Black, fontSize = 15.sp)
                }
                d.wild.forEach { method ->
                    SmallCaps(Assist.methodName(method), Modifier.padding(top = 8.dp, bottom = 4.dp))
                    method.wild.forEach { w ->
                        Row(Modifier.fillMaxWidth().padding(bottom = 4.dp).panel(18).padding(8.dp), verticalAlignment = Alignment.CenterVertically) {
                            Box(Modifier.size(40.dp), contentAlignment = Alignment.Center) { if (w.national > 0) MonSprite(w.national, Modifier.size(40.dp)) }
                            Spacer(Modifier.width(8.dp))
                            Column(Modifier.weight(1f)) {
                                Text(w.name + if (w.caught) "  ●" else "", color = Capsule.cream, fontWeight = FontWeight.SemiBold, fontSize = 15.sp)
                                SmallCaps(if (w.minLevel == w.maxLevel) "N. ${w.minLevel}" else "N. ${w.minLevel}–${w.maxLevel}", alpha = 0.5f)
                            }
                            Text("${w.percent} %", color = Capsule.cream, fontWeight = FontWeight.Black, fontSize = 16.sp)
                        }
                    }
                }
            }
            Spacer(Modifier.height(8.dp))
            if (d.items.isEmpty()) Text("Pas d'objet repéré.", color = Capsule.cream.copy(alpha = 0.6f))
            else {
                val left = d.itemsLeft ?: 0
                Text(when (left) { 0 -> "Tous les objets sont pris !"; 1 -> "1 objet à récupérer"; else -> "$left objets à récupérer" },
                    color = if (left == 0) Color(0xFF81D981) else Capsule.accent, fontWeight = FontWeight.Black, fontSize = 15.sp,
                    modifier = Modifier.padding(bottom = 4.dp))
                d.items.forEach {
                    Row(Modifier.fillMaxWidth().padding(bottom = 4.dp).panel(14).padding(horizontal = 14.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
                        Text(it.name, Modifier.weight(1f), color = Capsule.cream.copy(alpha = if (it.got) 0.4f else 1f), fontWeight = FontWeight.SemiBold,
                            fontSize = 15.sp, textDecoration = if (it.got) androidx.compose.ui.text.style.TextDecoration.LineThrough else null)
                        SmallCaps(if (it.got) "pris" else it.kind, alpha = if (it.got) 0.35f else 0.6f)
                    }
                }
            }
        }
        if (empty) Text("Rien de connu à cet endroit.", color = Capsule.cream.copy(alpha = 0.6f), modifier = Modifier.padding(top = 8.dp))
    }
}

@Composable
private fun MonCard(m: Assist.Mon) {
    Column(Modifier.fillMaxWidth().panel(24).padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            if (!m.egg && m.national > 0) MonSprite(m.national, Modifier.size(72.dp), shiny = m.shiny)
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
        if (m.types.isNotEmpty()) Matchups(m)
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
        if (m.nextMoves.isNotEmpty() || m.evolutions.isNotEmpty()) {
            // The moves ahead and the evolutions in one list by level (one without a level - a stone, a trade - last).
            class Step(val level: Int, val order: Int, val whenText: String, val what: String, val how: String?, val dex: Int?)
            val steps = (m.nextMoves.mapIndexed { i, mv -> Step(mv.level, i, "N. ${mv.level}", mv.name, null, null) } +
                m.evolutions.mapIndexed { i, e ->
                    Step(if (e.level > 0) e.level else 999, 100 + i, if (e.level > 0) "N. ${e.level}" else "Évol.", "→ ${e.name}",
                        if (e.level > 0 && e.how == "N. ${e.level}") null else e.how, e.national.takeIf { it > 0 })
                }).sortedWith(compareBy({ it.level }, { it.order }))
            Head("Prochains paliers", 0, Modifier.padding(top = 4.dp))
            Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                steps.forEach { st ->
                    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(Color(0xFF26221F))
                        .padding(10.dp, if (st.dex == null) 7.dp else 4.dp), verticalAlignment = Alignment.CenterVertically) {
                        Text(st.whenText, Modifier.width(48.dp), color = Capsule.cream.copy(alpha = 0.6f), fontSize = 12.sp, fontWeight = FontWeight.Bold)
                        st.dex?.let { MonSprite(it, Modifier.size(28.dp)); Spacer(Modifier.width(6.dp)) }
                        Text(st.what, Modifier.weight(1f), color = if (st.dex == null) Capsule.cream else Capsule.accent, fontSize = 13.sp,
                            fontWeight = if (st.dex == null) FontWeight.Normal else FontWeight.Bold, maxLines = 1)
                        st.how?.let { Text(it, color = Capsule.cream.copy(alpha = 0.55f), fontSize = 12.sp, maxLines = 1) }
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
        Text(when (n) { 0 -> "Tout est attrapé ici !"; 1 -> "1 monstre pas encore attrapé ici"; else -> "$n monstres pas encore attrapés ici" },
            color = if (n == 0) Color(0xFF81D981) else Capsule.accent, fontWeight = FontWeight.Black, fontSize = 16.sp,
            modifier = Modifier.padding(bottom = 6.dp))
    }
    if (data.wild.isEmpty()) {
        Text("Pas de monstres sauvages ici.", color = Capsule.cream.copy(alpha = 0.6f), modifier = Modifier.padding(vertical = 12.dp))
        return
    }
    LazyColumn(Modifier.fillMaxWidth().height(460.dp), contentPadding = PaddingValues(bottom = 12.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp)) {
        data.wild.forEach { method ->
            item(key = "m${method.id}") { SmallCaps(Assist.methodName(method), Modifier.padding(top = 8.dp)) }
            // keyed by place in the list: a species' forms share their national number and levels (Unbound's
            // Flabébé), and a key used twice stops the app
            items(method.wild.size, key = { "w${method.id}_$it" }) { k ->
                val w = method.wild[k]
                Row(Modifier.fillMaxWidth().panel(18).padding(8.dp), verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(48.dp), contentAlignment = Alignment.Center) {
                        if (w.national > 0) MonSprite(w.national, Modifier.size(48.dp))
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

/** Capsule's HUD: the region map with the player (a tap: the assistant's map), Gen 3 menu-frame buttons with pixel icons -
 *  the game's PC, the bag (its balls), the place's wild creature (how many are left to catch) - and the REPEL's steps.
 *  Each part, the size, the opacity and the corner are the player's (HudLook). */
@Composable
fun CapsuleHud(data: Assist.Data, map: android.graphics.Bitmap?, look: HudLook, modifier: Modifier = Modifier,
               open: (Int) -> Unit, pc: () -> Unit) {
    val k = look.size
    val p = Pixel.unit(k)
    Column(modifier.alpha(look.opacity), horizontalAlignment = if (look.leading) Alignment.Start else Alignment.End,
        verticalArrangement = Arrangement.spacedBy((5 * k).dp)) {
        val buttons = @Composable {
            Row(horizontalArrangement = Arrangement.spacedBy((5 * k).dp)) {
                if (look.pc && data.pc) HudButton(Pixel.PC, null, k, onClick = pc)
                if (look.bag) HudButton(Pixel.BALL, data.itemsLeft?.takeIf { it > 0 }?.toString(), k,
                    done = data.itemsLeft == 0 && data.items.isNotEmpty()) { open(2) }
                if (look.zone && data.wild.isNotEmpty())
                    HudButton(Pixel.GRASS, data.missing?.takeIf { it > 0 }?.toString(), k, done = data.missing == 0) { open(1) }
            }
            if (false && look.repel && data.repel > 0) // Capsule: no REPEL in the HUD (the player asked)
                Row(Modifier.pixelFrame(p).padding(horizontal = p * 4, vertical = p * 3), verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(p * 2)) {
                    PixelIcon(Pixel.REPEL, p)
                    Text("${data.repel}", color = Pixel.INK, fontSize = (11 * k).sp, fontWeight = FontWeight.Black,
                        fontFamily = androidx.compose.ui.text.font.FontFamily.Monospace)
                }
        }
        if (!look.top) buttons()
        if (look.map && map != null)
            androidx.compose.foundation.Image(map.asImageBitmap(), "Carte", Modifier.clickable { open(3) }.pixelFrame(p)
                .padding(p * 3).width((96 * k).dp).aspectRatio(map.width.toFloat() / map.height),
                filterQuality = androidx.compose.ui.graphics.FilterQuality.None,
                contentScale = androidx.compose.ui.layout.ContentScale.Fit)
        if (look.top) buttons()
    }
}

/** The HUD's pixel art (AssistantView.swift's Pixel): Gen 3 menu frames - a dark edge, a light rim, a cream inside,
 *  corners in steps - and icons drawn pixel by pixel. */
object Pixel {
    val INK = Color(0xFF303840)
    val RIM = Color(0xFFA8B8D0)
    val PAPER = Color(0xFFF8F8F0)
    val PALETTE = mapOf('k' to INK, 'w' to Color(0xFFF8F8F8), 'r' to Color(0xFFE04038), 'b' to Color(0xFF598FE0),
        'g' to Color(0xFF59B847), 'p' to Color(0xFF8F59BF))

    /** One game pixel, on whole screen pixels so the edges stay sharp. */
    @Composable
    fun unit(k: Float): androidx.compose.ui.unit.Dp {
        val d = androidx.compose.ui.platform.LocalDensity.current.density
        return (maxOf(1f, Math.round(2 * k * d).toFloat()) / d).dp
    }

    val BALL = listOf("...kkkk...", ".kkrrrrkk.", ".krrwrrrk.", "krrrrrrrrk", "kkkkwwkkkk",
        "kwwkwwkwwk", "kwwwkkwwwk", ".kwwwwwwk.", ".kkwwwwkk.", "...kkkk...")
    val PC = listOf("kkkkkkkkkk", "kbbbbbbbbk", "kbwwbbbbbk", "kbwbbbbbbk", "kbbbbbbbbk",
        "kbbbbbbbbk", "kkkkkkkkkk", "....kk....", "..kkkkkk..", "..........")
    val GRASS = listOf("....k.....", "...kgk..k.", ".k.kgk.kgk", "kgkkgkkggk", "kgkgggkggk",
        "kggggggggk", "kggggggggk", "kgggwggggk", "kkkkkkkkkk", "..........")
    val REPEL = listOf("....kk....", "...kwwk...", "...kkkk...", "..kppppk..", "..kpwppk..",
        "..kpwppk..", "..kppppk..", "..kppppk..", "..kkkkkk..", "..........")
}

/** A Gen 3 menu frame behind the content: `p` a pixel; the edge, the rim (or none) and the inside each a stepped rectangle. */
fun Modifier.pixelFrame(p: androidx.compose.ui.unit.Dp, edge: Color = Pixel.INK, rim: Color? = Pixel.RIM,
                        fill: Color = Pixel.PAPER) = drawBehind {
    val px = p.toPx()
    val w = (size.width / px).toInt().toFloat(); val h = (size.height / px).toInt().toFloat()
    fun stepped(i: Float, c: Color) {
        val ww = w - 2 * i; val hh = h - 2 * i
        if (ww < 2 || hh < 2) return
        for ((x, y, rw, rh) in listOf(listOf(i + 2, i, ww - 4, hh), listOf(i, i + 2, ww, hh - 4), listOf(i + 1, i + 1, ww - 2, hh - 2)))
            if (rw > 0 && rh > 0) drawRect(c, androidx.compose.ui.geometry.Offset(x * px, y * px),
                androidx.compose.ui.geometry.Size(rw * px, rh * px))
    }
    stepped(0f, edge)
    if (rim != null) { stepped(1f, rim); stepped(2f, fill) } else stepped(1f, fill)
}

/** A pixel icon from rows of palette letters ("." clear). */
@Composable
fun PixelIcon(rows: List<String>, p: androidx.compose.ui.unit.Dp) {
    androidx.compose.foundation.Canvas(Modifier.size(p * (rows.firstOrNull()?.length ?: 0), p * rows.size)) {
        val px = p.toPx()
        rows.forEachIndexed { y, row ->
            row.forEachIndexed { x, c ->
                Pixel.PALETTE[c]?.let { drawRect(it, androidx.compose.ui.geometry.Offset(x * px, y * px),
                    androidx.compose.ui.geometry.Size(px, px)) }
            }
        }
    }
}

/** A HUD button: a 16-pixel Gen 3 frame with its pixel icon, a number in a small red frame at its top right (a count), or a
 *  green pixel square (all done). */
@Composable
private fun HudButton(icon: List<String>, badge: String?, k: Float, done: Boolean = false, onClick: () -> Unit) {
    val p = Pixel.unit(k)
    Box {
        Box(Modifier.size(p * 16).pixelFrame(p).clickable(onClick = onClick), contentAlignment = Alignment.Center) {
            PixelIcon(icon, p)
        }
        if (badge != null) Text(badge, Modifier.align(Alignment.TopEnd).offset(x = p * 4, y = -p * 3)
            .pixelFrame(p, rim = null, fill = Pixel.PALETTE.getValue('r')).padding(horizontal = p * 2.5f, vertical = p * 1.5f),
            color = Color.White, fontSize = (9 * k).sp, fontWeight = FontWeight.Black,
            fontFamily = androidx.compose.ui.text.font.FontFamily.Monospace)
        else if (done) Box(Modifier.align(Alignment.TopEnd).offset(x = p * 2, y = -p * 2).size(p * 6)
            .pixelFrame(p, rim = null, fill = Pixel.PALETTE.getValue('g')))
    }
}


/** A foe's types and what hits it how: coloured chips, a row each (Type, Faible à, Résiste à, Immunisé). */
private val TYPE_COLOURS = mapOf(
    "Normal" to 0xFF9A9A7A, "Combat" to 0xFFB8392F, "Fighting" to 0xFFB8392F, "Vol" to 0xFF8F7FE0, "Flying" to 0xFF8F7FE0,
    "Poison" to 0xFF9545A0, "Sol" to 0xFFC9A24E, "Ground" to 0xFFC9A24E, "Roche" to 0xFFA8923A, "Rock" to 0xFFA8923A,
    "Insecte" to 0xFF93A51F, "Bug" to 0xFF93A51F, "Spectre" to 0xFF6A5594, "Ghost" to 0xFF6A5594, "Acier" to 0xFF9A9AB8,
    "Steel" to 0xFF9A9AB8, "Feu" to 0xFFE8732A, "Fire" to 0xFFE8732A, "Eau" to 0xFF5B84E6, "Water" to 0xFF5B84E6,
    "Plante" to 0xFF62B24A, "Grass" to 0xFF62B24A, "Électrik" to 0xFFE3B81C, "Electric" to 0xFFE3B81C, "Psy" to 0xFFE8507A,
    "Psychic" to 0xFFE8507A, "Glace" to 0xFF7FC9C9, "Ice" to 0xFF7FC9C9, "Dragon" to 0xFF6A3EE8, "Ténèbres" to 0xFF6A5446,
    "Dark" to 0xFF6A5446, "Fée" to 0xFFE08FB0, "Fairy" to 0xFFE08FB0,
)

@Composable
private fun Matchups(m: Assist.Mon) {
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        MatchupRow("Type", m.types.map { it to null })
        MatchupRow("Faible à", m.weak.map { it.type to it.x })
        MatchupRow("Résiste à", m.resist.map { it.type to it.x })
        MatchupRow("Immunisé", m.immune.map { it.type to null })
    }
}

@Composable
private fun MatchupRow(label: String, chips: List<Pair<String, Int?>>) {
    if (chips.isEmpty()) return
    Row {
        Text(label, Modifier.width(72.dp).padding(top = 3.dp), color = Capsule.cream.copy(alpha = 0.55f), fontSize = 12.sp)
        Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
            chips.chunked(3).forEach { line ->
                Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                    line.forEach { (name, x) ->
                        val times = x?.let { " ×" + when (it) { 25 -> "¼"; 50 -> "½"; else -> "${it / 100}" } } ?: ""
                        Text(name + times, color = Color.White, fontWeight = FontWeight.Bold, fontSize = 11.5.sp, maxLines = 1,
                            modifier = Modifier.background(Color(TYPE_COLOURS[name] ?: 0xFF777777), RoundedCornerShape(50))
                                .padding(horizontal = 8.dp, vertical = 3.dp))
                    }
                }
            }
        }
    }
}
