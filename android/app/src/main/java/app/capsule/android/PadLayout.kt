package app.capsule.android

import android.content.Context
import org.json.JSONObject

/** PERSONNALISER LES BOUTONS (the iPhone's PadLayout): each group of controls moved and sized by the player, kept for each
 * look of the controller and each way of holding the phone. Offsets in dp, so they hold across screens. */
class PadLayout(context: Context) {
    enum class Group(val title: String) { DPAD("Croix"), FACES("A B X Y"), MENU("START / SELECT"), SHOULDERS("L / R") }
    data class Place(val dx: Float = 0f, val dy: Float = 0f, val scale: Float = 1f)

    private val prefs = context.getSharedPreferences("padLayout", Context.MODE_PRIVATE)

    fun place(context: String, g: Group): Place {
        val raw = prefs.getString("$context-${g.name}", null) ?: return Place()
        return runCatching { JSONObject(raw).let { Place(it.getDouble("dx").toFloat(), it.getDouble("dy").toFloat(), it.getDouble("s").toFloat()) } }
            .getOrDefault(Place())
    }

    fun set(context: String, g: Group, p: Place) {
        val s = p.scale.coerceIn(MIN_SCALE, MAX_SCALE)
        prefs.edit().putString("$context-${g.name}", JSONObject().put("dx", p.dx.toDouble()).put("dy", p.dy.toDouble()).put("s", s.toDouble()).toString()).apply()
    }

    fun reset(context: String) {
        val e = prefs.edit()
        for (g in Group.entries) e.remove("$context-${g.name}")
        e.apply()
    }

    companion object {
        const val MIN_SCALE = 0.6f
        const val MAX_SCALE = 1.6f
    }
}
