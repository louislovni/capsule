package app.capsule.android

import android.content.Context
import android.util.Base64
import androidx.compose.runtime.mutableIntStateOf
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone
import java.util.UUID

/** One creature held by the bank, as the iPhone app writes it (BankEntry in App/Bank/BankStore.swift): the JSON object
 * is kept whole, so what only the iPhone fills in ("details", "tradedFor") goes back to the cloud untouched. */
class BankEntry(val json: JSONObject) {
    val id: String get() = json.optString("id")
    val data: ByteArray get() = runCatching { Base64.decode(json.optString("data"), Base64.DEFAULT) }.getOrDefault(ByteArray(0))
    val species: Int get() = json.optInt("species")
    val speciesName: String get() = json.optString("speciesName")
    val nickname: String get() = json.optString("nickname")
    val trainerName: String get() = json.optString("trainerName")
    val isShiny: Boolean get() = json.optBoolean("isShiny")
    val isEgg: Boolean get() = json.optBoolean("isEgg")
    val sourceGame: String get() = json.optString("sourceGame")
    val depositedAt: Long get() = BankStore.parseDate(json.optString("depositedAt"))
    /** 1 or 2 Game Boy, 4 or 5 DS; absent (3) for GBA. */
    val generation: Int get() = if (json.has("generation") && !json.isNull("generation")) json.optInt("generation", 3) else 3

    val displayName: String
        get() = when {
            isEgg -> "Œuf"
            nickname.isEmpty() || nickname.equals(speciesName, ignoreCase = true) -> speciesName
            else -> "$nickname ($speciesName)"
        }

    /** The National number: the iPhone's details when it saved them, else the bytes (a GBA one with its game's ROM). */
    fun nationalDex(library: GameLibrary, gbaGames: List<Game>? = null): Int? {
        if (isEgg) return null
        json.optJSONObject("details")?.optInt("nationalDex", 0)?.takeIf { it > 0 }?.let { return it }
        if (generation != 3) return MonInfo.of(generation, data)?.dex?.takeIf { it > 0 } ?: species.takeIf { it > 0 }
        val games = gbaGames ?: library.games().filter { it.console == "GBA" }
        val rom = games.firstOrNull { it.id == sourceGame } ?: games.firstOrNull()
        return rom?.let { RomTables.of(it.file)?.nationalDex(species) } ?: species.takeIf { it in 1..251 }
    }

    val valid: Boolean get() = id.isNotEmpty() && data.size == Pk.dataSize(generation)

    companion object {
        fun make(mon: BoxedMon, generation: Int, sourceGame: String) = BankEntry(JSONObject().apply {
            put("id", UUID.randomUUID().toString().uppercase())
            put("data", Base64.encodeToString(mon.raw, Base64.NO_WRAP))
            put("species", mon.info.species)
            put("speciesName", mon.speciesName)
            put("nickname", mon.info.nickname)
            put("trainerName", mon.info.trainer)
            put("isShiny", mon.info.shiny)
            put("isEgg", mon.info.egg)
            put("sourceGame", sourceGame)
            put("depositedAt", BankStore.formatDate(System.currentTimeMillis()))
            if (generation != 3) put("generation", generation)
        })
    }
}

/** The bank: Bank/banque.json and Bank/retires.json (the creature that left it, so the cloud's merge keeps them out),
 * the iPhone app's two files; in the cloud, the account's "#banque" file ({entries, removed}). */
class BankStore private constructor(context: Context) {
    private val dir = File(context.filesDir, "Bank").apply { mkdirs() }
    private val file = File(dir, "banque.json")
    private val removedFile = File(dir, "retires.json")

    var entries: List<BankEntry> = emptyList()
        private set
    var removed: Set<String> = emptySet()
        private set
    /** Bumped on every change: Compose screens read it to redraw. */
    val version = mutableIntStateOf(0)
    var lastError: String? = null

    init {
        load()
    }

    /** The bank's files again: another account's came in (Cloud.useAccountFolders). */
    @Synchronized fun reload() {
        entries = emptyList()
        removed = emptySet()
        load()
        version.intValue++
    }

    @Synchronized private fun load() {
        removed = runCatching { JSONArray(removedFile.readText()).let { a -> (0 until a.length()).map { a.getString(it).uppercase() }.toSet() } }
            .getOrDefault(emptySet())
        if (!file.exists()) return
        try {
            val a = JSONArray(file.readText())
            entries = (0 until a.length()).map { BankEntry(a.getJSONObject(it)) }
        } catch (e: Exception) {
            // Never overwrite a file that couldn't be read: it's kept aside.
            val aside = File(dir, "banque-illisible-${System.currentTimeMillis() / 1000}.json")
            file.renameTo(aside)
            lastError = "Le fichier de la banque était illisible. Il a été mis de côté sous le nom ${aside.name}."
        }
    }

    @Synchronized private fun persist() {
        val a = JSONArray()
        entries.forEach { a.put(it.json) }
        val tmp = File(dir, "banque.json.tmp")
        tmp.writeText(a.toString(2))
        if (!tmp.renameTo(file)) { file.writeText(a.toString(2)); tmp.delete() }
        removedFile.writeText(JSONArray(removed.sorted()).toString())
        version.intValue++
    }

    @Synchronized fun add(entry: BankEntry) {
        val before = entries to removed
        entries = entries + entry
        removed = removed - entry.id.uppercase()
        try { persist() } catch (e: Exception) { entries = before.first; removed = before.second; throw e }
    }

    @Synchronized fun remove(entry: BankEntry) {
        val before = entries to removed
        entries = entries.filter { it.id != entry.id }
        removed = removed + entry.id.uppercase()
        try { persist() } catch (e: Exception) { entries = before.first; removed = before.second; throw e }
    }

    // ---- Cloud

    /** The bank as the cloud keeps it. */
    @Synchronized fun cloudPayload(): ByteArray {
        val e = JSONArray()
        entries.sortedBy { it.id.uppercase() }.forEach { e.put(it.json) }
        return JSONObject().put("entries", e).put("removed", JSONArray(removed.sorted())).toString().toByteArray()
    }

    /** The cloud's bank merged in: its new creature come, the ones gone from it go. True when the cloud's has
     * nothing this one lacks (this one needn't go up). */
    @Synchronized fun mergeCloud(data: ByteArray): Boolean {
        val cloud = JSONObject(String(data))
        val ca = cloud.optJSONArray("entries") ?: JSONArray()
        val ra = cloud.optJSONArray("removed") ?: JSONArray()
        val cloudEntries = (0 until ca.length()).map { BankEntry(ca.getJSONObject(it)) }
        val cloudRemoved = (0 until ra.length()).map { ra.getString(it).uppercase() }.toSet()
        val allRemoved = removed + cloudRemoved
        var merged = entries.filter { it.id.uppercase() !in allRemoved }
        val known = merged.map { it.id.uppercase() }.toSet()
        merged = merged + cloudEntries.filter { it.id.uppercase() !in known && it.id.uppercase() !in allRemoved && it.valid }
        if (merged.map { it.id } != entries.map { it.id } || allRemoved != removed) {
            entries = merged
            removed = allRemoved
            persist()
        }
        val cloudIds = cloudEntries.map { it.id.uppercase() }.toSet()
        return entries.all { it.id.uppercase() in cloudIds } && removed.all { it in cloudRemoved }
    }

    companion object {
        @Volatile private var shared: BankStore? = null
        fun get(context: Context): BankStore = shared ?: synchronized(this) {
            shared ?: BankStore(context.applicationContext).also { shared = it }
        }

        private fun format() = SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.US).apply { timeZone = TimeZone.getTimeZone("UTC") }
        fun formatDate(millis: Long): String = format().format(Date(millis))
        fun parseDate(s: String): Long = runCatching {
            SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ssXXX", Locale.US).parse(s.replace(Regex("\\.\\d+"), ""))!!.time
        }.getOrDefault(0L)
    }
}
