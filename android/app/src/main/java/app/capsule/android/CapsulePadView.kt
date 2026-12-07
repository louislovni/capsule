package app.capsule.android

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RadialGradient
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import android.view.HapticFeedbackConstants
import android.view.MotionEvent
import android.view.View
import kotlin.math.atan2
import kotlin.math.hypot
import kotlin.math.min

/**
 * The Capsule controller (the iPhone's CapsulePadView): a dot-grid pad on the left with a glowing thumb, A B X Y in a
 * diamond on the right (A in the card's strong colour), L SELECT START R as pills along the bottom. Multi-touch: every
 * finger counts, a finger sliding across the pad or the buttons changes what it presses. [onKeys] gets the buttons
 * held (Native.KEY_* bits) whenever they change.
 */
class CapsulePadView(context: Context) : View(context) {
    var onKeys: ((Int) -> Unit)? = null
    /** A 3DS game: the pad is its circle pad, [onStick] gets where the thumb is (-1..1, y down) instead of directions. */
    var stickMode = false
    var onStick: ((Float, Float) -> Unit)? = null
    private var stickX = 0f
    private var stickY = 0f
    /** "capsule" (the card's) or "plain" (see-through, over a full-screen picture). */
    var skin = "capsule"
        set(value) { field = value; requestLayoutGroups() }
    /** PERSONNALISER LES BOUTONS: while on, a finger moves a group instead of pressing keys. */
    var editing = false
        set(value) { field = value; if (value) release(); invalidate() }
    var selected = PadLayout.Group.FACES
        set(value) { field = value; onSelected?.invoke(value); invalidate() }
    var onSelected: ((PadLayout.Group) -> Unit)? = null
    val layout = PadLayout(context)
    val layoutContext get() = "$skin-${if (width > height) "landscape" else "portrait"}"
    /** The card's strong colour (A's), from the picture. */
    var accent: Int = Color.rgb(46, 80, 62)
        set(value) { field = value; invalidate() }

    private val density = resources.displayMetrics.density
    private val ink = Color.rgb(24, 36, 29)
    private var keys = 0

    private val pad = RectF()
    private var padCell = 0f
    private var padMargin = 0f
    private data class Face(val key: Int, val label: String, var x: Float = 0f, var y: Float = 0f, var r: Float = 0f)
    private val faces = listOf(Face(Native.KEY_X, "X"), Face(Native.KEY_A, "A"), Face(Native.KEY_B, "B"), Face(Native.KEY_Y, "Y"))
    private data class Pill(val key: Int, val label: String, val rect: RectF = RectF())
    private val pills = listOf(Pill(Native.KEY_L, "L"), Pill(Native.KEY_SELECT, "SELECT"), Pill(Native.KEY_START, "START"), Pill(Native.KEY_R, "R"))

    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeWidth = density }
    private val text = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        textAlign = Paint.Align.CENTER
        typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
    }

    /** Upright with the plain look (the iPhone's): L and R along the top, the toolbar between them, the pad and the faces
     * below, SELECT under the pad and START under the faces. */
    var portraitPlain = false
        set(value) { if (field != value) { field = value; requestLayoutGroups() } }

    /** Drawn on black or over the picture (sideways, the plain look): the pad and the pills light on dark. */
    var onDark = false
        set(value) { if (field != value) { field = value; invalidate() } }

    init {
        isHapticFeedbackEnabled = true
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) = requestLayoutGroups()

    /** Lays the controls out as the skin has them, then each group where the player put it. */
    fun requestLayoutGroups() {
        val w = width
        val h = height
        if (w <= 0 || h <= 0) return
        baseLayout(w, h)
        for (g in PadLayout.Group.entries) applyPlace(g)
        invalidate()
    }

    private fun applyPlace(g: PadLayout.Group) {
        val p = layout.place(layoutContext, g)
        if (p == PadLayout.Place()) return
        val box = groupBox(g)
        val cx = box.centerX()
        val cy = box.centerY()
        val hw = box.width() * p.scale / 2
        val hh = box.height() * p.scale / 2
        // Kept on the pad's own area (a finger can always reach it back).
        val tx = (cx + p.dx * density).coerceIn(hw, maxOf(hw, width - hw))
        val ty = (cy + p.dy * density).coerceIn(hh, maxOf(hh, height - hh))
        fun mx(x: Float) = tx + (x - cx) * p.scale
        fun my(y: Float) = ty + (y - cy) * p.scale
        when (g) {
            PadLayout.Group.DPAD -> {
                pad.set(mx(pad.left), my(pad.top), mx(pad.right), my(pad.bottom))
                padMargin *= p.scale; padCell *= p.scale
            }
            PadLayout.Group.FACES -> for (f in faces) { f.x = mx(f.x); f.y = my(f.y); f.r *= p.scale }
            PadLayout.Group.MENU, PadLayout.Group.SHOULDERS -> for (pl in groupPills(g)) pl.rect.set(mx(pl.rect.left), my(pl.rect.top), mx(pl.rect.right), my(pl.rect.bottom))
        }
    }

    private fun groupPills(g: PadLayout.Group) = if (g == PadLayout.Group.MENU) listOf(pills[1], pills[2]) else listOf(pills[0], pills[3])

    private fun groupBox(g: PadLayout.Group): RectF = when (g) {
        PadLayout.Group.DPAD -> RectF(pad)
        PadLayout.Group.FACES -> RectF(faces.minOf { it.x - it.r }, faces.minOf { it.y - it.r }, faces.maxOf { it.x + it.r }, faces.maxOf { it.y + it.r })
        else -> groupPills(g).let { ps -> RectF(ps.minOf { it.rect.left }, ps.minOf { it.rect.top }, ps.maxOf { it.rect.right }, ps.maxOf { it.rect.bottom }) }
    }

    private fun baseLayout(w: Int, h: Int) {
        if (portraitPlain) return plainLayout(w.toFloat(), h.toFloat())
        val d = density
        val width = w.toFloat()
        val height = h.toFloat()
        // The pills along the bottom.
        val pillH = 40 * d
        val pillY = height - pillH
        val widths = floatArrayOf(64 * d, 92 * d, 92 * d, 64 * d)
        val gap = 10 * d
        var x = (width - widths.sum() - gap * 3) / 2
        for ((i, p) in pills.withIndex()) {
            p.rect.set(x, pillY, x + widths[i], pillY + pillH)
            x += widths[i] + gap
        }
        // The pad on the left, the faces on the right, in the room above.
        val clusterH = maxOf(pillY - 16 * d, 100 * d)
        val padSize = min(min(160 * d, clusterH), width * 0.43f)
        val cy = clusterH / 2
        pad.set(13 * d, cy - padSize / 2, 13 * d + padSize, cy + padSize / 2)
        padMargin = padSize * 0.1f
        padCell = (padSize - 2 * padMargin) / 9
        val diameter = min(58 * d, clusterH / 3.05f)
        val step = diameter * 1.02f
        val fx = width - 13 * d - diameter / 2 - step
        val places = listOf(fx to cy - step, fx + step to cy, fx to cy + step, fx - step to cy)
        for ((i, f) in faces.withIndex()) {
            f.x = places[i].first; f.y = places[i].second; f.r = diameter / 2
        }
    }

    private fun plainLayout(width: Float, height: Float) {
        val d = density
        val side = 13 * d
        val shoulderW = width * 0.3f
        val shoulderH = 44 * d
        pills[0].rect.set(side, 0f, side + shoulderW, shoulderH)
        pills[3].rect.set(width - side - shoulderW, 0f, width - side, shoulderH)
        val menuH = 40 * d
        val menuY = height - menuH
        val top = shoulderH + 18 * d
        val clusterH = maxOf(menuY - 14 * d - top, 100 * d)
        val cy = top + clusterH / 2
        val padSize = min(min(160 * d, clusterH), width * 0.42f)
        pad.set(side, cy - padSize / 2, side + padSize, cy + padSize / 2)
        padMargin = padSize * 0.1f
        padCell = (padSize - 2 * padMargin) / 9
        val diameter = min(60 * d, clusterH / 3.05f)
        val step = diameter * 1.02f
        val fx = width - side - diameter / 2 - step
        val places = listOf(fx to cy - step, fx + step to cy, fx to cy + step, fx - step to cy)
        for ((i, f) in faces.withIndex()) {
            f.x = places[i].first; f.y = places[i].second; f.r = diameter / 2
        }
        val menuW = min(width * 0.36f, 150 * d)
        pills[1].rect.set(pad.centerX() - menuW / 2, menuY, pad.centerX() + menuW / 2, height)
        pills[2].rect.set(fx - menuW / 2, menuY, fx + menuW / 2, height)
    }

    override fun onDraw(canvas: Canvas) {
        val d = density
        val plain = skin == "plain"
        // The pad: a frosted rounded square, its dots, the thumb toward what's held.
        val radius = pad.width() * 0.36f
        fill.shader = null
        fill.color = Color.argb(33, 255, 255, 255)
        canvas.drawRoundRect(pad, radius, radius, fill)
        val padInk = if (onDark) Color.WHITE else ink
        stroke.color = (padInk and 0x00FFFFFF) or ((if (onDark) 70 else 51) shl 24)
        stroke.strokeWidth = d
        stroke.pathEffect = null
        canvas.drawRoundRect(pad, radius, radius, stroke)
        fill.color = (padInk and 0x00FFFFFF) or ((if (onDark) 60 else 77) shl 24)
        for (row in 0 until 9) for (col in 0 until 9) {
            canvas.drawCircle(pad.left + padMargin + (col + 0.5f) * padCell, pad.top + padMargin + (row + 0.5f) * padCell, 2 * d, fill)
        }
        var tx = pad.centerX()
        var ty = pad.centerY()
        val reach = pad.width() * 0.28f
        if (stickMode) { tx += stickX * reach; ty += stickY * reach }
        if ((keys and Native.KEY_LEFT) != 0) tx -= reach
        if ((keys and Native.KEY_RIGHT) != 0) tx += reach
        if ((keys and Native.KEY_UP) != 0) ty -= reach
        if ((keys and Native.KEY_DOWN) != 0) ty += reach
        fill.color = Color.argb(70, 255, 255, 255)
        canvas.drawCircle(tx, ty, pad.width() * 0.16f, fill)
        fill.color = Color.WHITE
        canvas.drawCircle(tx, ty, pad.width() * 0.11f, fill)

        // The face buttons: A dark in the accent, the others cream; pressed ones sink a little.
        for (f in faces) {
            val down = (keys and f.key) != 0
            val r = if (down) f.r * 0.94f else f.r
            val dark = f.key == Native.KEY_A
            val c0 = if (plain) Color.argb(if (down) 150 else 95, 255, 255, 255) else if (dark) mix(accent, Color.WHITE, 0.32f) else Color.rgb(255, 251, 238)
            val c1 = if (plain) Color.argb(if (down) 110 else 55, 255, 255, 255) else if (dark) accent else Color.rgb(227, 215, 180)
            fill.color = Color.argb(if (down) 20 else 45, 20, 40, 30)
            fill.shader = null
            canvas.drawCircle(f.x, f.y + (if (down) 2 else 6) * d, r, fill)
            fill.shader = RadialGradient(f.x - r * 0.24f, f.y - r * 0.4f, r * 1.6f, c0, c1, Shader.TileMode.CLAMP)
            canvas.drawCircle(f.x, f.y, r, fill)
            fill.shader = null
            text.color = if (plain) Color.WHITE else if (dark) Color.WHITE else ink
            text.textSize = f.r * 0.72f
            canvas.drawText(f.label, f.x, f.y - (text.descent() + text.ascent()) / 2, text)
        }
        // The pills.
        for (p in pills) {
            val down = (keys and p.key) != 0
            val h = p.rect.height()
            fill.shader = if (onDark) RadialGradient(p.rect.left + p.rect.width() * 0.3f, p.rect.top + h * 0.2f, p.rect.width(),
                Color.argb(if (down) 120 else 70, 255, 255, 255), Color.argb(if (down) 70 else 30, 255, 255, 255), Shader.TileMode.CLAMP)
            else RadialGradient(p.rect.left + p.rect.width() * 0.3f, p.rect.top + h * 0.2f, p.rect.width(),
                Color.argb(if (down) 140 else 204, 255, 255, 255), Color.argb(if (down) 40 else 77, 255, 255, 255), Shader.TileMode.CLAMP)
            canvas.drawRoundRect(p.rect, h / 2, h / 2, fill)
            fill.shader = null
            if (onDark) {
                stroke.color = Color.argb(90, 255, 255, 255)
                stroke.strokeWidth = d
                stroke.pathEffect = null
                canvas.drawRoundRect(p.rect, h / 2, h / 2, stroke)
            }
            text.color = if (onDark) Color.WHITE else ink
            text.textSize = p.rect.height() * 0.3f
            text.letterSpacing = 0.08f
            canvas.drawText(p.label, p.rect.centerX(), p.rect.centerY() - (text.descent() + text.ascent()) / 2, text)
            text.letterSpacing = 0f
        }
        // The editor: each group framed, the picked one in white.
        if (editing) for (g in PadLayout.Group.entries) {
            val box = groupBox(g).apply { inset(-8 * d, -8 * d) }
            stroke.color = if (g == selected) Color.WHITE else Color.argb(120, 255, 255, 255)
            stroke.strokeWidth = (if (g == selected) 3f else 1.5f) * d
            stroke.pathEffect = android.graphics.DashPathEffect(floatArrayOf(10 * d, 6 * d), 0f)
            canvas.drawRoundRect(box, 14 * d, 14 * d, stroke)
            stroke.pathEffect = null
            stroke.strokeWidth = d
        }
    }

    private var dragStart: Pair<Float, Float>? = null
    private var dragFrom = PadLayout.Place()

    private fun groupAt(x: Float, y: Float): PadLayout.Group? =
        PadLayout.Group.entries.firstOrNull { groupBox(it).apply { inset(-16 * density, -16 * density) }.contains(x, y) }

    private fun editTouch(event: MotionEvent) {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> groupAt(event.x, event.y)?.let { g ->
                selected = g
                dragStart = event.x to event.y
                dragFrom = layout.place(layoutContext, g)
            }
            MotionEvent.ACTION_MOVE -> dragStart?.let { (sx, sy) ->
                layout.set(layoutContext, selected, dragFrom.copy(dx = dragFrom.dx + (event.x - sx) / density, dy = dragFrom.dy + (event.y - sy) / density))
                requestLayoutGroups()
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> dragStart = null
        }
    }

    /** The selected group's size, for the editor's slider. */
    var selectedScale: Float
        get() = layout.place(layoutContext, selected).scale
        set(v) { layout.set(layoutContext, selected, layout.place(layoutContext, selected).copy(scale = v)); requestLayoutGroups() }

    fun resetLayout() { layout.reset(layoutContext); requestLayoutGroups() }

    private fun release() {
        if (keys != 0) { keys = 0; onKeys?.invoke(0) }
        if (stickX != 0f || stickY != 0f) { stickX = 0f; stickY = 0f; onStick?.invoke(0f, 0f) }
    }

    private fun mix(a: Int, b: Int, t: Float): Int = Color.rgb(
        (Color.red(a) * (1 - t) + Color.red(b) * t).toInt(),
        (Color.green(a) * (1 - t) + Color.green(b) * t).toInt(),
        (Color.blue(a) * (1 - t) + Color.blue(b) * t).toInt())

    private fun inPad(x: Float, y: Float): Boolean {
        val grow = 16 * density
        return x >= pad.left - grow && x <= pad.right + grow && y >= pad.top - grow && y <= pad.bottom + grow
    }

    /** What a finger at (x, y) presses. */
    private fun keysAt(x: Float, y: Float): Int {
        val grow = 16 * density
        if (x >= pad.left - grow && x <= pad.right + grow && y >= pad.top - grow && y <= pad.bottom + grow) {
            val dx = x - pad.centerX()
            val dy = y - pad.centerY()
            if (hypot(dx, dy) < pad.width() * 0.08f) return 0
            // Eight ways, each a 45° sector (diagonals: both).
            val angle = Math.toDegrees(atan2(dy.toDouble(), dx.toDouble()))
            var k = 0
            if (angle > -67.5 && angle < 67.5) k = k or Native.KEY_RIGHT
            if (angle > 112.5 || angle < -112.5) k = k or Native.KEY_LEFT
            if (angle > 22.5 && angle < 157.5) k = k or Native.KEY_DOWN
            if (angle < -22.5 && angle > -157.5) k = k or Native.KEY_UP
            return k
        }
        var best: Face? = null
        var bestD = Float.MAX_VALUE
        for (f in faces) {
            val dist = hypot(x - f.x, y - f.y)
            if (dist < f.r + 8 * density && dist < bestD) { best = f; bestD = dist }
        }
        if (best != null) return best.key
        for (p in pills) {
            val r = RectF(p.rect).apply { inset(-4 * density, -6 * density) }
            if (r.contains(x, y)) return p.key
        }
        return 0
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (editing) { editTouch(event); return true }
        var now = 0
        var sx = 0f
        var sy = 0f
        val ending = event.actionMasked == MotionEvent.ACTION_UP || event.actionMasked == MotionEvent.ACTION_CANCEL
        if (!ending) {
            for (i in 0 until event.pointerCount) {
                if (event.actionMasked == MotionEvent.ACTION_POINTER_UP && i == event.actionIndex) continue
                val k = keysAt(event.getX(i), event.getY(i))
                if (stickMode && inPad(event.getX(i), event.getY(i))) {
                    // the circle pad: how far the thumb is from the middle, up to the pad's edge
                    val r = pad.width() * 0.42f
                    var dx = (event.getX(i) - pad.centerX()) / r
                    var dy = (event.getY(i) - pad.centerY()) / r
                    val len = hypot(dx, dy)
                    if (len > 1f) { dx /= len; dy /= len }
                    sx = dx
                    sy = dy
                    continue
                }
                now = now or k
            }
        }
        if (stickMode && (sx != stickX || sy != stickY)) {
            stickX = sx
            stickY = sy
            onStick?.invoke(sx, sy)
            invalidate()
        }
        if (now != keys) {
            if ((now and keys.inv()) != 0) performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP)
            keys = now
            onKeys?.invoke(now)
            invalidate()
        }
        return true
    }
}
