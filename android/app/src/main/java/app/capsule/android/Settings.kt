package app.capsule.android

import android.content.Context
import android.content.SharedPreferences
import java.io.File

/** The game menu's settings, the iPhone app's keys and defaults (Ambience.swift, BattleSprites.swift, ScreenRenderer.swift). */
class Settings(context: Context) {
    val prefs: SharedPreferences = context.getSharedPreferences("capsule", Context.MODE_PRIVATE)

    var ffSound by flag("ffSound", true)
    var ffSprites by flag("ffSprites", true)
    /** A 3DS game on one screen at a time */
    var oneScreen3DS by flag("oneScreen3DS", false)
    var battleSprites by flag("battleSprites", true)
    /** The assistant's team in small over the game (GBA). */
    var teamStrip by flag("teamStrip", true)
    /** Capsule's HUD (the map and the buttons) in place of the core's. */
    var capsuleHud by flag("capsuleHud", true)
    /** The HUD's parts, size (0 small, 1 normal, 2 large), opacity (percent) and corner (Assist.HudLook). */
    var hudMap by flag("hudMap", true)
    var hudPC by flag("hudPC", true)
    var hudBag by flag("hudBag", true)
    var hudZone by flag("hudZone", true)
    var hudRepel by flag("hudRepel", true)
    var hudSize: Int
        get() = prefs.getInt("hudSize", 1)
        set(v) = prefs.edit().putInt("hudSize", v).apply()
    var hudOpacity: Int
        get() = prefs.getInt("hudOpacity", 85)
        set(v) = prefs.edit().putInt("hudOpacity", v).apply()
    var hudCorner: Int
        get() = prefs.getInt("hudCorner", 0)
        set(v) = prefs.edit().putInt("hudCorner", v).apply()
    val hudLook get() = HudLook(hudMap, hudPC, hudBag, hudZone, hudRepel, listOf(0.8f, 1f, 1.25f)[hudSize.coerceIn(0, 2)],
        hudOpacity / 100f, hudCorner)
    var dsWeather by flag("dsWeather", true)
    var dynamicWeather by flag("dynamicWeather", true)
    var nature by flag("nature", true)
    /** DIFFICULTÉ des dresseurs (the GBA retail carts): 0 normale, 1 difficile, 2 extrême. */
    var difficulty: Int
        get() = prefs.getInt("difficulty", 0).coerceIn(0, 2)
        set(v) = prefs.edit().putInt("difficulty", v).apply()
    var follower by flag("follower", true)
    var seasons: Int
        get() = prefs.getInt("seasons", 1)
        set(v) = prefs.edit().putInt("seasons", v).apply()
    /** ZOOM DE L'IMAGE: whole scales more (+) or fewer (-) than the picture fills the screen (a GBA game). */
    var zoom: Int
        get() = prefs.getInt("zoom", 0)
        set(v) = prefs.edit().putInt("zoom", v).apply()
    var screenLook: Int
        get() = prefs.getInt("screenLook", 0).takeIf { v -> LOOKS.any { it.first == v } } ?: 0 // Lissé HD (1) and Remaster (4) are no longer
        set(v) = prefs.edit().putInt("screenLook", v).apply()
    var padSkin: String
        get() = prefs.getString("padSkin", "capsule") ?: "capsule"
        set(v) = prefs.edit().putString("padSkin", v).apply()

    private fun flag(key: String, default: Boolean) = object : kotlin.properties.ReadWriteProperty<Any?, Boolean> {
        override fun getValue(thisRef: Any?, property: kotlin.reflect.KProperty<*>) = prefs.getBoolean(key, default)
        override fun setValue(thisRef: Any?, property: kotlin.reflect.KProperty<*>, value: Boolean) {
            prefs.edit().putBoolean(key, value).apply()
        }
    }

    companion object {
        /** SAISONS, in the menu's order: the core's values (retro_pd_ambience) and their names. */
        val SEASONS = listOf(
            0 to "Désactivées", 1 to "Comme Noir et Blanc (chaque mois)", 2 to "Calendrier (vraies saisons)",
            7 to "Toutes les 20 min de jeu", 8 to "Selon la zone", 3 to "Printemps", 4 to "Été", 5 to "Automne", 6 to "Hiver")
        /** RENDU DE L'IMAGE. */
        val LOOKS = listOf(0 to "Original", 2 to "Écran LCD", 3 to "Télé CRT")
        /** The graphics presets (as on iPhone): look, animated sprites, DS weather, dynamic weather, living nature,
         *  seasons, the following creature. */
        data class Preset(val look: Int, val sprites: Boolean, val dsWeather: Boolean, val dynamic: Boolean, val nature: Boolean,
                          val seasons: Int, val follower: Boolean)
        val PRESETS = listOf(
            "Performance" to Preset(0, false, false, false, false, 0, false),
            "Équilibré" to Preset(0, true, true, false, false, 0, true),
            "Graphismes et effets" to Preset(0, true, true, true, true, 1, true))
        val DIFFICULTIES = listOf(0 to "Normale", 1 to "Difficile", 2 to "Extrême")
        val ZOOMS = listOf(-2 to "Très dézoomé", -1 to "Dézoomé", 0 to "Normal", 1 to "Zoomé")
        val SKINS = listOf("capsule" to "Capsule", "plain" to "Vierge (plein écran)")
    }
}

/** The DS carts in the library the cores read art from (never bundled): a header code I + [second] + one of [thirds]. */
object Carts {
    private fun find(library: GameLibrary, second: Char, thirds: String): File? =
        (library.romsDir.listFiles() ?: emptyArray()).filter { it.extension.equals("nds", true) }.sortedBy { it.name }.firstOrNull { f ->
            runCatching {
                f.inputStream().use { input ->
                    input.skip(0x0C)
                    val b = ByteArray(4)
                    input.read(b) == 4 && b[0] == 'I'.code.toByte() && b[1] == second.code.toByte() && b[2].toInt().toChar() in thirds
                }
            }.getOrDefault(false)
        }

    /** HeartGold / SoulSilver (any language): MÉTÉO DS, MONSTER QUI SUIT. */
    fun heartGold(library: GameLibrary) = find(library, 'P', "KG")
    /** Black / White / Black 2 / White 2: SPRITES ANIMÉS. */
    fun blackWhite(library: GameLibrary) = find(library, 'R', "BAED")
}
