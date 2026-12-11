package app.capsule.android

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import org.json.JSONObject
import java.io.File
import java.security.MessageDigest
import java.util.zip.ZipInputStream

/** A game in the library: its ROM in the app's own folder, its battery save beside it in saves/. */
data class Game(val file: File, val title: String, val console: String, val sha1: String) {
    val isDS get() = console == "NDS"
    /** A 3DS game (Azahar's core, libcapsule_3ds.so): two screens, the lower one touched, as a DS's. */
    val is3DS get() = console == "3DS"
    val hasTouch get() = isDS || is3DS
    val id get() = file.nameWithoutExtension
}

/** The library: ROMs copied into the app (never anywhere else), named from the iPhone app's compatible-games list
 * (by SHA-1 for a hack, by cartridge code for an official game) or from the file. */
class GameLibrary(private val context: Context) {
    val root: File = context.filesDir
    val romsDir = File(context.filesDir, "roms").apply { mkdirs() }
    val savesDir = File(context.filesDir, "saves").apply { mkdirs() }
    val statesDir = File(context.filesDir, "states").apply { mkdirs() }
    val dataDir = File(context.filesDir, "core").apply { mkdirs() }

    init {
        // The cores' folders from PokeDaisy's names moved over once to Capsule's (before a core or the app writes them).
        for ((from, to) in listOf("pokedaisy" to "capsule", "pokedaisy-ds" to "capsule-ds")) {
            val a = File(dataDir, from)
            val b = File(dataDir, to)
            if (a.isDirectory && !b.exists()) a.renameTo(b)
        }
    }

    /** The companion's settings start with EXPAND (the map drawn to the screen's edges, upright to its bottom)
     * rather than the game's bare picture, as on iPhone (EmulatorSession.prepareCompanionSettings). Only when no
     * aspect was chosen yet: a choice made in the companion stays. */
    fun prepareCompanionSettings() {
        // Once per install (a marker beside it): the companion writes every setting, aspect=0 included, as soon as one
        // changes, so an "aspect=" line isn't a choice made. After this, its own choice stays.
        val marker = File(dataDir, ".capsule-expand")
        if (marker.exists()) return
        val file = File(dataDir, "capsule/settings.ini")
        val kept = if (file.isFile) file.readLines().filter { !it.trim().startsWith("aspect=") && it.isNotBlank() } else emptyList()
        file.parentFile?.mkdirs()
        file.writeText((kept + "aspect=1").joinToString("\n") + "\n")
        marker.writeText("1")
    }

    private data class Known(val title: String, val console: String)
    private val bySha = HashMap<String, Known>()
    private val byCode = HashMap<String, Known>()

    init {
        runCatching {
            val json = context.assets.open("compat.json").bufferedReader().use { it.readText() }
            val games = JSONObject(json).getJSONArray("games")
            for (i in 0 until games.length()) {
                val g = games.getJSONObject(i)
                val known = Known(g.optString("title"), g.optString("console"))
                val shas = g.optJSONArray("sha1")
                if (shas != null) for (k in 0 until shas.length()) bySha[shas.getString(k).lowercase()] = known
                val code = g.optString("code")
                if (code.isNotEmpty() && !byCode.containsKey(code)) byCode[code] = known
            }
        }
    }

    fun saveFile(game: Game) = File(savesDir, game.id + ".sav")
    fun stateFile(game: Game, slot: Int = 0) = File(statesDir, "${game.id}.st$slot")

    fun games(): List<Game> =
        (romsDir.listFiles() ?: emptyArray())
            .filter { it.extension.lowercase() in ROM_EXTENSIONS }
            .map { describe(it) }
            .sortedBy { it.title.lowercase() }

    private fun describe(file: File): Game {
        if (file.extension.lowercase() in THREE_DS)
            return Game(file, file.nameWithoutExtension.replace('_', ' '), "3DS", "3ds-${file.length()}-${file.lastModified()}")
        val shaFile = File(file.parentFile, "." + file.name + ".sha1")
        val sha = if (shaFile.exists() && shaFile.lastModified() >= file.lastModified()) shaFile.readText().trim()
        else sha1(file).also { runCatching { shaFile.writeText(it) } }
        val ext = file.extension.lowercase()
        val console = when (ext) { "nds" -> "NDS"; "gb" -> "GB"; "gbc" -> "GBC"; else -> "GBA" }
        val known = bySha[sha] ?: code(file, console)?.let { byCode[it] }
        val title = known?.title ?: file.nameWithoutExtension.replace('_', ' ')
        return Game(file, title, console, sha)
    }

    /** The cartridge's code: a GBA game's at 0xAC, a DS game's at 0x0C. */
    private fun code(file: File, console: String): String? {
        val at = when (console) { "GBA" -> 0xACL; "NDS" -> 0x0CL; else -> return null }
        return runCatching {
            file.inputStream().use { input ->
                input.skip(at)
                val b = ByteArray(4)
                if (input.read(b) == 4) String(b, Charsets.US_ASCII) else null
            }
        }.getOrNull()
    }

    /** Copies a picked file in (a .zip: the ROM inside it). Returns the ROM, or null if it isn't one. */
    fun import(uri: Uri): File? {
        val resolver = context.contentResolver
        val name = resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
            if (c.moveToFirst()) c.getString(0) else null
        } ?: uri.lastPathSegment ?: "game"
        val input = resolver.openInputStream(uri) ?: return null
        input.use { stream ->
            if (name.lowercase().endsWith(".zip")) {
                ZipInputStream(stream).use { zip ->
                    while (true) {
                        val entry = zip.nextEntry ?: break
                        val inner = File(entry.name).name
                        if (!entry.isDirectory && File(inner).extension.lowercase() in ROM_EXTENSIONS) {
                            val out = File(romsDir, inner)
                            out.outputStream().use { zip.copyTo(it) }
                            return out
                        }
                    }
                }
                return null
            }
            if (File(name).extension.lowercase() !in ROM_EXTENSIONS) return null
            val out = File(romsDir, File(name).name)
            out.outputStream().use { stream.copyTo(it) }
            return out
        }
    }

    fun delete(game: Game) {
        game.file.delete()
        File(game.file.parentFile, "." + game.file.name + ".sha1").delete()
        File(game.file.parentFile, "." + game.file.name + ".crc").delete()
    }

    /** The ROM's CRC32 ("%08X"), the game's cloud key on every device (kept beside it, read once). */
    fun crc32(game: Game): String {
        val f = File(game.file.parentFile, "." + game.file.name + ".crc")
        if (f.exists() && f.lastModified() >= game.file.lastModified()) f.readText().trim().takeIf { it.length == 8 }?.let { return it }
        val crc = java.util.zip.CRC32()
        game.file.inputStream().use { input ->
            val buf = ByteArray(1 shl 16)
            while (true) {
                val n = input.read(buf)
                if (n <= 0) break
                crc.update(buf, 0, n)
            }
        }
        return "%08X".format(crc.value).also { runCatching { f.writeText(it) } }
    }

    companion object {
        val ROM_EXTENSIONS = setOf("gba", "gb", "gbc", "nds", "3ds", "cci", "cxi", "3dsx")
        /** A 3DS game: gigabytes, not hashed (its name and size stand for it). */
        val THREE_DS = setOf("3ds", "cci", "cxi", "3dsx")

        /** A 3DS ROM's title ID (16 upper-case hex digits): a cart image's (NCSD) first partition, or a .cxi's NCCH. */
        fun threeDSTitle(file: File): String? = runCatching {
            java.io.RandomAccessFile(file, "r").use { f ->
                val head = ByteArray(0x200)
                f.readFully(head)
                val magic = String(head, 0x100, 4, Charsets.US_ASCII)
                val ncch = when (magic) {
                    "NCSD" -> (java.nio.ByteBuffer.wrap(head, 0x120, 4).order(java.nio.ByteOrder.LITTLE_ENDIAN).int.toLong() and 0xFFFFFFFFL) * 0x200
                    "NCCH" -> 0L
                    else -> return@use null
                }
                val n = ByteArray(0x200)
                f.seek(ncch)
                f.readFully(n)
                if (String(n, 0x100, 4, Charsets.US_ASCII) != "NCCH") return@use null
                val id = java.nio.ByteBuffer.wrap(n, 0x118, 8).order(java.nio.ByteOrder.LITTLE_ENDIAN).long
                if (id == 0L) null else "%016X".format(id)
            }
        }.getOrNull()

        fun sha1(file: File): String {
            val md = MessageDigest.getInstance("SHA-1")
            file.inputStream().use { input ->
                val buf = ByteArray(1 shl 16)
                while (true) {
                    val n = input.read(buf)
                    if (n <= 0) break
                    md.update(buf, 0, n)
                }
            }
            return md.digest().joinToString("") { "%02x".format(it) }
        }
    }
}
