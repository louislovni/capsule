package app.capsule.android

import java.io.File

/** pkcore.h through pk_jni.c: a save's PC (GBA, Game Boy, DS alike) and one creature's bytes. */
object Pk {
    init {
        System.loadLibrary("capsulejni")
    }

    const val KIND_GBA = 3
    const val KIND_GB = 1
    const val KIND_NDS = 4

    @JvmStatic external fun open(kind: Int, data: ByteArray): Long
    @JvmStatic external fun lastError(): Int
    @JvmStatic external fun close(h: Long)
    @JvmStatic external fun generation(h: Long): Int
    @JvmStatic external fun game(h: Long): Int
    @JvmStatic external fun hgEngine(h: Long): Boolean
    @JvmStatic external fun trainerName(h: Long): String
    @JvmStatic external fun playTime(h: Long): Int
    @JvmStatic external fun boxCount(h: Long): Int
    @JvmStatic external fun cfruRom(h: Long, romPath: String): Boolean
    @JvmStatic external fun currentBox(h: Long): Int
    @JvmStatic external fun boxName(h: Long, box: Int): String
    @JvmStatic external fun boxSlots(h: Long, box: Int): Int
    @JvmStatic external fun boxMon(h: Long, box: Int, slot: Int): ByteArray?
    @JvmStatic external fun deposit(h: Long, raw: ByteArray): Int
    @JvmStatic external fun remove(h: Long, box: Int, slot: Int): Int
    @JvmStatic external fun write(h: Long): ByteArray?
    @JvmStatic external fun dexFlags(h: Long): ByteArray?
    @JvmStatic external fun party(h: Long): Array<ByteArray>
    @JvmStatic external fun decode(generation: Int, raw: ByteArray): String
    @JvmStatic external fun decodeIn(h: Long, raw: ByteArray): String
    @JvmStatic external fun take(h: Long, raw: ByteArray): ByteArray?
    @JvmStatic external fun gen3Item(item: Int): Boolean
    @JvmStatic external fun regionalName(base: String, regional: Int): String
    @JvmStatic external fun speciesName(generation: Int, dex: Int): String
    @JvmStatic external fun romOpen(path: String): Long
    @JvmStatic external fun romClose(h: Long)
    @JvmStatic external fun romSpeciesName(h: Long, species: Int): String
    @JvmStatic external fun romNationalDex(h: Long, species: Int): Int

    /** The bytes a bank entry holds, by generation (BankEntry.dataSize). */
    fun dataSize(generation: Int) = when (generation) { 1 -> 56; 2 -> 55; 4, 5 -> 136; else -> 80 }

    fun errorText(code: Int) = when (code) {
        1 -> "Ce fichier n'est pas une sauvegarde lisible par la banque (taille inattendue)."
        2 -> "Aucune partie enregistrée dans ce fichier. Lance le jeu et sauvegarde une fois depuis son menu."
        3 -> "Le PC de cette sauvegarde n'a pas le format attendu (jeu modifié ou fichier abîmé). Par prudence, la banque n'y touche pas."
        4 -> "Mémoire insuffisante."
        5 -> "Emplacement de boîte invalide."
        6 -> "Ce monstre est illisible et ne peut pas être transféré."
        7 -> "Plus de place dans les boîtes du jeu."
        8 -> "Il tient un objet qui n'existe pas dans ce jeu (une Méga-Gemme, un objet propre au romhack…) : il reste dans la banque avec son objet."
        else -> "Erreur inconnue ($code)."
    }
}

/** What the bank shows of one creature ([Pk.decode]). [species]: a GBA game's own index, else the National number. */
class MonInfo(val species: Int, val dex: Int, val shiny: Boolean, val egg: Boolean, val level: Int, val moves: List<Int>,
              val heldItem: Int, val ability: Int, val nickname: String, val trainer: String, val regional: Int = 0) {
    companion object {
        fun of(generation: Int, raw: ByteArray): MonInfo? = parse(Pk.decode(generation, raw))

        /** A DS creature of this save, as its game numbers them (a ROM hack's own ids, its regional forms). */
        fun ofSave(handle: Long, raw: ByteArray): MonInfo? = parse(Pk.decodeIn(handle, raw))

        private fun parse(text: String): MonInfo? {
            val f = text.split('\u001f')
            if (f.size < 11 || f[0] != "1") return null
            return MonInfo(f[1].toInt(), f[2].toInt(), f[3] == "1", f[4] == "1", f[5].toInt(),
                f[6].split(',').map { it.toIntOrNull() ?: 0 }, f[7].toInt(), f[8].toInt(), f[9], f[10],
                f.getOrNull(11)?.toIntOrNull() ?: 0)
        }
    }
}

/** A GBA ROM's own species names and National numbers (hacks number theirs their own way). */
class RomTables private constructor(private val handle: Long) {
    fun speciesName(species: Int): String? = Pk.romSpeciesName(handle, species).takeIf { it.isNotBlank() }
    fun nationalDex(species: Int): Int? = Pk.romNationalDex(handle, species).takeIf { it > 0 }

    companion object {
        private val cache = HashMap<String, RomTables?>()
        @Synchronized fun of(rom: File): RomTables? = cache.getOrPut(rom.path) {
            Pk.romOpen(rom.path).takeIf { it != 0L }?.let { RomTables(it) }
        }
    }
}

/** A creature in a game's PC: where it is, its bytes, how it shows. */
class BoxedMon(val box: Int, val slot: Int, val raw: ByteArray, val info: MonInfo, val speciesName: String, val dex: Int?) {
    val displayName: String
        get() = when {
            info.egg -> "Œuf"
            info.nickname.isEmpty() || info.nickname.equals(speciesName, ignoreCase = true) -> speciesName
            else -> "${info.nickname} ($speciesName)"
        }
}

class PcError(message: String) : Exception(message)

/** A game's save, opened for its PC (the iPhone app's PCStorage: SaveFile, GBSaveFile, NDSSaveFile). Writing it
 * keeps a copy of the save as it was first (backups/). */
class PcStorage private constructor(private val game: Game, private val file: File, private val handle: Long,
                                    private val backups: File) {
    val generation = Pk.generation(handle)
    val boxCount = Pk.boxCount(handle)
    /** CFRU's expanded PC (Unbound): its moves' PP from the ROM; its species, moves and items past the
     *  official games'. */
    private val cfru = generation == 3 && Pk.cfruRom(handle, game.file.path)
    private val rom = if (generation == 3) RomTables.of(game.file) else null
    private var backedUp = false

    val trainerName: String get() = Pk.trainerName(handle)

    val gameFamily: String
        get() = when (generation) {
            3 -> when (Pk.game(handle)) { 1 -> "Rubis / Saphir"; 2 -> "Rouge Feu / Vert Feuille"; 3 -> "Émeraude"; else -> "GBA" }
            1 -> "Rouge / Bleu / Jaune"
            2 -> if (Pk.game(handle) == 2) "Or / Argent" else "Cristal"
            else -> when (Pk.game(handle)) { 1 -> "Diamant / Perle"; 2 -> "Platine"; 3 -> "HeartGold / SoulSilver"; 4 -> "Noir / Blanc"; else -> "Noir 2 / Blanc 2" }
        }

    val summaryLine: String
        get() {
            val time = Pk.playTime(handle)
            return "Dresseur $trainerName" + if (time >= 0) " · ${time shr 16} h ${time and 0xFFFF} min" else ""
        }

    fun boxName(box: Int): String = Pk.boxName(handle, box).ifBlank { "Boîte ${box + 1}" }

    fun speciesName(info: MonInfo): String = when {
        generation == 3 -> rom?.speciesName(info.species) ?: "Monstre n°${info.species}"
        info.dex == 0 -> "Forme spéciale"
        else -> Pk.speciesName(generation, info.dex).ifBlank { "Monstre n°${info.dex}" }
            .let { if (info.regional > 0) Pk.regionalName(it, info.regional) else it }
    }

    /** One of this save's creatures: a DS one as its game numbers them. */
    private fun info(raw: ByteArray): MonInfo? =
        if (generation >= 4) MonInfo.ofSave(handle, raw) else MonInfo.of(generation, raw)

    fun nationalDex(info: MonInfo): Int? = when {
        info.egg -> null
        generation == 3 -> rom?.nationalDex(info.species) ?: info.species.takeIf { it in 1..251 }
        else -> info.dex.takeIf { it > 0 }
    }

    /** A hack's form (Unbound's Alolan Sandshrew...): a species past the games' 411 whose National number an earlier one
     * has - not that creature, for the dex. */
    private val firstOfNational: Map<Int, Int> by lazy {
        val m = HashMap<Int, Int>()
        rom?.let { r -> for (sp in 1 until 2048) r.nationalDex(sp)?.let { n -> if (n > 0 && n !in m) m[n] = sp } }
        m
    }
    fun isHackForm(info: MonInfo): Boolean {
        if (generation != 3 || info.species <= 411) return false
        val n = rom?.nationalDex(info.species) ?: return false
        return firstOfNational[n]?.let { it != info.species } ?: false
    }

    fun mons(box: Int): List<BoxedMon> = (0 until Pk.boxSlots(handle, box)).mapNotNull { slot ->
        val stored = Pk.boxMon(handle, box, slot) ?: return@mapNotNull null
        // DS: what the bank keeps is the bank's form, alike for every game (a ROM hack's ids and form numbers made the
        // official ones); one it can't tell (a Chaos Purple form) stays as it is, with no National number.
        val bank = if (generation >= 4) Pk.take(handle, stored) else stored
        val raw = bank ?: stored
        val info = (if (bank != null) MonInfo.of(generation, raw) else info(raw)) ?: return@mapNotNull null
        BoxedMon(box, slot, raw, info, speciesName(info), nationalDex(info))
    }

    /** The team's National numbers, with shininess. */
    fun team(): List<Pair<Int, Boolean>> = Pk.party(handle).mapNotNull { raw ->
        val bytes = if (generation == 3) raw.copyOf(80) else raw
        val info = info(bytes) ?: return@mapNotNull null
        nationalDex(info)?.let { it to info.shiny }
    }

    /** The game's own dex: National numbers caught and seen. */
    fun dexFlags(): Pair<Set<Int>, Set<Int>>? {
        val flags = Pk.dexFlags(handle) ?: return null
        val half = flags.size / 2
        fun numbers(from: Int): Set<Int> = (0 until half * 8).filter { flags[from + it / 8].toInt() and (1 shl (it % 8)) != 0 }
            .map { it + 1 }.toSet()
        return numbers(0) to numbers(half)
    }

    /** Into the first free slot; what the game lacks (a hack's creature, move, talent or item past the official
     * game's last one) stays out, as on iPhone. */
    fun deposit(raw: ByteArray) {
        if (raw.size != Pk.dataSize(generation)) throw PcError(Pk.errorText(6))
        MonInfo.of(generation, raw)?.let { if (cfru) cfruMissing(it) else missing(it) }?.let { throw PcError(it) }
        val code = Pk.deposit(handle, raw)
        if (code != 0) throw PcError(Pk.errorText(code))
    }

    private fun cfruMissing(m: MonInfo): String? =
        m.moves.firstOrNull { it > 1023 }?.let { "Il connaît une capacité (n° $it) qui n'existe pas dans ce jeu." }

    private fun missing(m: MonInfo): String? {
        val (species, move, ability, item) = when (generation) {
            3 -> listOf(411, 354, Int.MAX_VALUE, 376)
            4 -> listOf(493, 467, 123, 536)
            5 -> listOf(649, 559, 164, 638)
            else -> return null
        }
        if (generation >= 4 && Pk.hgEngine(handle)) return null
        if (m.species > species) return "Ce monstre n'existe pas dans ce jeu."
        m.moves.firstOrNull { it > move }?.let { return "Il connaît une capacité (n° $it) qui n'existe pas dans ce jeu." }
        if (m.ability > ability) return "Son talent n'existe pas dans ce jeu."
        // Gen 3: an Unbound item in a number the official games leave empty (its Life Orb is 55) included
        if (m.heldItem > item || (generation == 3 && m.heldItem != 0 && !Pk.gen3Item(m.heldItem)))
            return "Il tient un objet qui n'existe pas dans ce jeu (une Méga-Gemme, un objet propre au romhack…) : il reste dans la banque avec son objet."
        return null
    }

    fun remove(mon: BoxedMon) {
        val code = Pk.remove(handle, mon.box, mon.slot)
        if (code != 0) throw PcError(Pk.errorText(code))
    }

    /** The save on disk (atomically), after a copy of the one there before the first change. */
    fun write() {
        val data = Pk.write(handle) ?: throw PcError("La sauvegarde n'a pas pu être écrite.")
        if (!backedUp) {
            backups.mkdirs()
            val stamp = java.text.SimpleDateFormat("yyyyMMdd-HHmmss", java.util.Locale.US).format(java.util.Date())
            File(backups, "${file.nameWithoutExtension}-$stamp.sav").takeIf { !it.exists() }?.let { file.copyTo(it) }
            backedUp = true
        }
        val tmp = File(file.parentFile, file.name + ".tmp")
        tmp.writeBytes(data)
        if (!tmp.renameTo(file)) {
            file.writeBytes(data)
            tmp.delete()
        }
    }

    fun close() = Pk.close(handle)

    companion object {
        fun open(library: GameLibrary, game: Game): PcStorage {
            val file = library.saveFile(game)
            if (!file.isFile) throw PcError("Pas encore de sauvegarde pour ce jeu. Lance-le et sauvegarde une fois depuis son menu.")
            val kind = when (game.console) { "NDS" -> Pk.KIND_NDS; "GBA" -> Pk.KIND_GBA; else -> Pk.KIND_GB }
            val handle = Pk.open(kind, file.readBytes())
            if (handle == 0L) throw PcError(Pk.errorText(Pk.lastError()))
            return PcStorage(game, file, handle, File(library.root, "backups"))
        }
    }
}
