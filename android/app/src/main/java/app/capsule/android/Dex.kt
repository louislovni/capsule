package app.capsule.android

import android.content.Context

/** The Pokédex of everything caught: the bank and every game's save (boxes, team, the game's own Pokédex). */
object Dex {
    const val MAX = 649

    class Record {
        var bank = 0
        var shiny = false
        val games = sortedSetOf<String>()
        val seen = sortedSetOf<String>()
        val owned get() = bank > 0 || games.isNotEmpty()
    }

    /** Species caught at the last scan (the home screen's count, shown at once and then brought up to date). */
    fun lastCaught(context: Context): Int = context.getSharedPreferences("capsule", Context.MODE_PRIVATE).getInt("dexCaught", 0)

    fun scan(context: Context): Map<Int, Record> {
        val library = GameLibrary(context)
        val bank = BankStore.get(context)
        val records = HashMap<Int, Record>()
        val gba = library.games().filter { it.console == "GBA" }
        for (e in bank.entries) {
            val dex = e.nationalDex(library, gba)?.takeIf { it in 1..MAX } ?: continue
            records.getOrPut(dex, ::Record).apply { this.bank++; if (e.isShiny) shiny = true }
        }
        for (game in library.games()) {
            if (!library.saveFile(game).isFile) continue
            val s = runCatching { PcStorage.open(library, game) }.getOrNull() ?: continue
            try {
                val mons = (0 until s.boxCount).flatMap { b -> s.mons(b).mapNotNull { m -> if (s.isHackForm(m.info)) null else m.dex?.let { it to m.info.shiny } } } + s.team()
                for ((dex, shiny) in mons) if (dex in 1..MAX) records.getOrPut(dex, ::Record).apply { games += game.title; if (shiny) this.shiny = true }
                s.pokedex()?.let { (caught, seen) ->
                    for (d in caught) if (d in 1..MAX) records.getOrPut(d, ::Record).games += game.title
                    for (d in seen) if (d in 1..MAX) records.getOrPut(d, ::Record).seen += game.title
                }
            } finally {
                s.close()
            }
        }
        context.getSharedPreferences("capsule", Context.MODE_PRIVATE).edit()
            .putInt("dexCaught", records.values.count { it.owned }).apply()
        return records
    }
}
