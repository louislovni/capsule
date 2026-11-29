package app.capsule.android

import android.content.Context
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import androidx.compose.runtime.mutableStateOf
import org.json.JSONArray
import org.json.JSONObject

/**
 * Friends, as on iPhone (App/Online/AccountStore.swift and Social.swift), in the same Firestore documents so the two
 * see each other: profiles/UID (name and friend code), codes/CODE, friendships/A_B, presence/UID (online, on what
 * game, the co-op key) and joins/ID (asking a friend to join their game). Accepted, the two devices pair their co-op
 * saves through the relay if they aren't already (CoopService.pairWithFriend). The network on its own thread.
 */
object Friends {
    data class Friend(val pair: String, val uid: String, val name: String, val accepted: Boolean, val mine: Boolean)
    data class Status(val at: Long, val game: String, val console: String, val rom: String, val coopKey: String, val playing: Boolean) {
        val online get() = System.currentTimeMillis() - at < 150_000
    }
    data class Request(val id: String, val fromName: String, val fromKey: String, val game: String, val already: Boolean)
    sealed class Outgoing {
        data class Waiting(val friend: String) : Outgoing()
        data class Pairing(val friend: String) : Outgoing()
        data class Ready(val friend: String, val game: Game) : Outgoing()
        data class Failed(val text: String) : Outgoing()
    }

    val name = mutableStateOf("")
    val code = mutableStateOf("")
    val friends = mutableStateOf(emptyList<Friend>())
    val statuses = mutableStateOf(emptyMap<String, Status>())
    val incoming = mutableStateOf<Request?>(null)
    val outgoing = mutableStateOf<Outgoing?>(null)
    val error = mutableStateOf<String?>(null)
    val busy = mutableStateOf(false)

    private val thread = HandlerThread("capsule-friends").apply { start() }
    private val net = Handler(thread.looper)
    private val main = Handler(Looper.getMainLooper())
    private lateinit var app: Context

    private class Playing(val title: String, val console: String, val rom: String, val coop: Boolean)
    @Volatile private var playing: Playing? = null
    @Volatile private var coopKey = ""
    @Volatile private var active = false
    private val answered: MutableSet<String> = java.util.Collections.synchronizedSet(HashSet())

    private fun uid() = Cloud.uid(app)
    private fun s(v: String) = JSONObject().put("stringValue", v)
    private fun b(v: Boolean) = JSONObject().put("booleanValue", v)
    private fun t(v: String) = JSONObject().put("timestampValue", v)
    private fun strs(vararg v: String) = JSONObject().put("arrayValue", JSONObject().put("values", JSONArray().apply { v.forEach { put(s(it)) } }))
    private fun JSONObject.str(k: String) = optJSONObject(k)?.optString("stringValue") ?: ""
    private fun JSONObject.bool(k: String) = optJSONObject(k)?.optBoolean("booleanValue") ?: false
    private fun JSONObject.time(k: String) = optJSONObject(k)?.optString("timestampValue")?.let { Cloud.timeOf(it) } ?: 0L
    private fun JSONObject.list(k: String): List<String> {
        val a = optJSONObject(k)?.optJSONObject("arrayValue")?.optJSONArray("values") ?: return emptyList()
        return (0 until a.length()).map { a.getJSONObject(it).optString("stringValue") }
    }
    private fun JSONObject.map(k: String) = optJSONObject(k)?.optJSONObject("mapValue")?.optJSONObject("fields") ?: JSONObject()

    fun init(context: Context) {
        if (::app.isInitialized) return
        app = context.applicationContext
        CoopService.key(app) { coopKey = it }
    }

    /** Runs [body] on the network thread; a failure goes to [error]. */
    private fun work(quiet: Boolean = false, body: () -> Unit) = net.post {
        if (!::app.isInitialized || uid() == null) return@post
        if (!quiet) main.post { busy.value = true }
        try {
            body()
        } catch (e: Exception) {
            if (!quiet) main.post { error.value = e.message ?: e.toString() }
        } finally {
            if (!quiet) main.post { busy.value = false }
        }
    }

    // ---- Profile and friends

    private val ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"

    fun refresh() = work {
        val me = uid()!!
        loadProfile(me)
        loadFriends(me)
        loadStatuses()
    }

    private fun loadProfile(me: String) {
        val profile = Cloud.fsGet(app, "profiles/$me")
        var n = profile?.str("name").orEmpty()
        var c = profile?.str("code").orEmpty()
        if (c.isEmpty()) {
            for (i in 0 until 8) {
                val candidate = (1..6).map { ALPHABET.random() }.joinToString("")
                if (Cloud.fsCreate(app, "codes", candidate, JSONObject().put("uid", s(me))) != null) { c = candidate; break }
            }
            if (c.isEmpty()) throw IllegalStateException("pas de code ami disponible")
            if (n.isEmpty()) n = Cloud.email(app)?.substringBefore('@')?.take(40)?.ifEmpty { null } ?: "Dresseur"
            Cloud.fsPatch(app, "profiles/$me", JSONObject().put("name", s(n)).put("code", s(c)).put("updatedAt", t(Cloud.stampNow())))
        }
        main.post { name.value = n; code.value = c }
    }

    private fun loadFriends(me: String) {
        val list = Cloud.fsArrayContains(app, "friendships", "members", me).mapNotNull { (id, f) ->
            val other = f.list("members").firstOrNull { it != me } ?: return@mapNotNull null
            Friend(id, other, f.map("names").str(other).ifEmpty { "?" }, f.bool("accepted"), f.str("requester") == me)
        }.sortedBy { it.name.lowercase() }
        main.post { friends.value = list }
    }

    private fun loadStatuses() {
        val found = HashMap<String, Status>()
        for (f in friends.value.filter { it.accepted }) {
            val d = runCatching { Cloud.fsGet(app, "presence/${f.uid}") }.getOrNull() ?: continue
            found[f.uid] = Status(d.time("at"), d.str("game"), d.str("console"), d.str("rom"), d.str("coopKey"), d.bool("playing"))
        }
        main.post { statuses.value = found }
    }

    fun refreshStatuses() = work(quiet = true) { loadStatuses() }

    fun rename(newName: String) = work {
        val n = newName.trim().take(40)
        if (n.isEmpty()) return@work
        Cloud.fsPatch(app, "profiles/${uid()}", JSONObject().put("name", s(n)).put("updatedAt", t(Cloud.stampNow())), listOf("name", "updatedAt"))
        main.post { name.value = n }
    }

    fun addFriend(rawCode: String) = work {
        val me = uid()!!
        val c = rawCode.uppercase().filter { !it.isWhitespace() }
        val other = (if (c.length == 6) Cloud.fsGet(app, "codes/$c") else null)?.str("uid")
            ?: throw IllegalStateException("Aucun joueur avec le code $c.")
        if (other == me) throw IllegalStateException("C'est ton propre code.")
        val pair = if (me < other) "${me}_$other" else "${other}_$me"
        val otherName = Cloud.fsGet(app, "profiles/$other")?.str("name").orEmpty().ifEmpty { "?" }
        val fields = JSONObject()
            .put("members", strs(me, other))
            .put("names", JSONObject().put("mapValue", JSONObject().put("fields", JSONObject().put(me, s(name.value)).put(other, s(otherName)))))
            .put("requester", s(me)).put("accepted", b(false)).put("createdAt", t(Cloud.stampNow()))
        if (Cloud.fsCreate(app, "friendships", pair, fields) == null) {
            // Already there: their request to me is accepted by mine.
            val existing = Cloud.fsGet(app, "friendships/$pair")
            if (existing != null && existing.str("requester") == other && !existing.bool("accepted"))
                Cloud.fsPatch(app, "friendships/$pair", JSONObject().put("accepted", b(true)), listOf("accepted"))
        }
        loadFriends(me)
    }

    fun accept(f: Friend) = work {
        Cloud.fsPatch(app, "friendships/${f.pair}", JSONObject().put("accepted", b(true)), listOf("accepted"))
        loadFriends(uid()!!)
    }

    fun remove(f: Friend) = work {
        Cloud.fsDelete(app, "friendships/${f.pair}")
        loadFriends(uid()!!)
    }

    // ---- Presence: every minute while the app is in front

    private val beat = object : Runnable {
        override fun run() {
            if (!active) return
            writePresence(true)
            net.postDelayed(this, 60_000)
        }
    }

    fun appActive(context: Context, on: Boolean) {
        init(context)
        active = on
        net.removeCallbacks(beat)
        if (on) net.post(beat) else net.post { writePresence(false) }
    }

    fun gameStarted(context: Context, game: Game) {
        init(context)
        val coop = CoopService.isCoopGame(game)
        playing = Playing(game.title, game.console, if (coop) game.sha1 else "", coop)
        net.post { writePresence(true) }
        if (coop) net.post(watch)
    }

    fun gameStopped() {
        playing = null
        net.removeCallbacks(watch)
        main.post { incoming.value = null }
        net.post { writePresence(true) }
    }

    private fun writePresence(online: Boolean) {
        if (uid() == null) return
        val p = playing
        val at = Cloud.stampAt(System.currentTimeMillis() - if (online) 0 else 3_600_000)
        runCatching {
            Cloud.fsPatch(app, "presence/${uid()}", JSONObject()
                .put("name", s(name.value)).put("at", t(at)).put("game", s(p?.title.orEmpty()))
                .put("console", s(p?.console.orEmpty())).put("rom", s(p?.rom.orEmpty()))
                .put("coopKey", s(if (p?.coop == true) coopKey else "")).put("playing", b(p != null)))
        }
    }

    // ---- Asking to join

    /** Asks [f] to join their game with [game] (the same ROM here). */
    fun askToJoin(f: Friend, status: Status, game: Game) {
        outgoing.value = Outgoing.Waiting(f.name)
        CoopService.partnerKey(app, game) { partner ->
            when {
                partner == null -> outgoing.value = Outgoing.Failed("Cette partie ne peut pas jouer à deux (lance-la et sauvegarde une fois).")
                partner.isNotEmpty() && partner != status.coopKey -> outgoing.value =
                    Outgoing.Failed("Ta partie a déjà un partenaire de jeu à deux. Oublie-le dans « Jouer à deux », ou prends une autre partie.")
                else -> sendJoin(f, status, game, already = partner == status.coopKey)
            }
        }
    }

    private fun sendJoin(f: Friend, status: Status, game: Game, already: Boolean) = work(quiet = true) {
        val me = uid()!!
        val id = Cloud.fsCreate(app, "joins", null, JSONObject()
            .put("from", s(me)).put("to", s(f.uid)).put("members", strs(me, f.uid)).put("pair", s(f.pair))
            .put("fromName", s(name.value)).put("fromKey", s(coopKey)).put("game", s(game.title)).put("rom", s(status.rom))
            .put("already", b(already)).put("status", s("asked")).put("at", t(Cloud.stampNow())))
        if (id == null) { main.post { outgoing.value = Outgoing.Failed("La demande n'est pas partie. Vérifie ta connexion.") }; return@work }
        // Their answer (two minutes at most).
        for (i in 0 until 60) {
            Thread.sleep(2000)
            if (outgoing.value !is Outgoing.Waiting) { Cloud.fsDelete(app, "joins/$id"); return@work }
            when (runCatching { Cloud.fsGet(app, "joins/$id") }.getOrNull()?.str("status")) {
                "accepted" -> {
                    Cloud.fsDelete(app, "joins/$id")
                    main.post {
                        if (already) outgoing.value = Outgoing.Ready(f.name, game)
                        else {
                            outgoing.value = Outgoing.Pairing(f.name)
                            CoopService.pairWithFriend(app, status.coopKey, game) { ok ->
                                outgoing.value = if (ok) Outgoing.Ready(f.name, game)
                                    else Outgoing.Failed("La connexion avec ${f.name} n'a pas abouti. Réessaie dans un instant.")
                            }
                        }
                    }
                    return@work
                }
                "declined" -> {
                    Cloud.fsDelete(app, "joins/$id")
                    main.post { outgoing.value = Outgoing.Failed("${f.name} a refusé.") }
                    return@work
                }
            }
        }
        Cloud.fsDelete(app, "joins/$id")
        main.post { outgoing.value = Outgoing.Failed("${f.name} n'a pas répondu.") }
    }

    fun clearOutgoing() { outgoing.value = null }

    /** While a co-op game is played: the requests to join it, every 5 seconds. */
    private val watch = object : Runnable {
        override fun run() {
            val p = playing ?: return
            val me = uid()
            if (me != null && incoming.value == null) {
                val rows = runCatching { Cloud.fsArrayContains(app, "joins", "members", me) }.getOrDefault(emptyList())
                rows.firstOrNull { (id, d) ->
                    d.str("to") == me && d.str("status") == "asked" && id !in answered &&
                        System.currentTimeMillis() - d.time("at") <= 120_000 && d.str("rom") == p.rom
                }?.let { (id, d) ->
                    val r = Request(id, d.str("fromName").ifEmpty { "Un ami" }, d.str("fromKey"), d.str("game").ifEmpty { p.title }, d.bool("already"))
                    main.post { incoming.value = r }
                }
            }
            net.postDelayed(this, 5000)
        }
    }

    /** The answer to the request shown in the game. */
    fun answer(accept: Boolean) {
        val r = incoming.value ?: return
        incoming.value = null
        answered += r.id
        work(quiet = true) {
            Cloud.fsPatch(app, "joins/${r.id}", JSONObject().put("status", s(if (accept) "accepted" else "declined")), listOf("status"))
            if (accept && !r.already && r.fromKey.length == 64) CoopService.pairWithFriend(r.fromKey, inGame = true) {}
        }
    }
}
