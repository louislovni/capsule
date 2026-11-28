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

    init {
        isHapticFeedbackEnabled = true
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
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

    override fun onDraw(canvas: Canvas) {
        val d = density
        // The pad: a frosted rounded square, its dots, the thumb toward what's held.
        val radius = pad.width() * 0.36f
        fill.shader = null
        fill.color = Color.argb(33, 255, 255, 255)
        canvas.drawRoundRect(pad, radius, radius, fill)
        stroke.color = (ink and 0x00FFFFFF) or (51 shl 24)
        canvas.drawRoundRect(pad, radius, radius, stroke)
        fill.color = (ink and 0x00FFFFFF) or (77 shl 24)
        for (row in 0 until 9) for (col in 0 until 9) {
            canvas.drawCircle(pad.left + padMargin + (col + 0.5f) * padCell, pad.top + padMargin + (row + 0.5f) * padCell, 2 * d, fill)
        }
        var tx = pad.centerX()
        var ty = pad.centerY()
        val reach = pad.width() * 0.28f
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
            val c0 = if (dark) mix(accent, Color.WHITE, 0.32f) else Color.rgb(255, 251, 238)
            val c1 = if (dark) accent else Color.rgb(227, 215, 180)
            fill.color = Color.argb(if (down) 20 else 45, 20, 40, 30)
            fill.shader = null
            canvas.drawCircle(f.x, f.y + (if (down) 2 else 6) * d, r, fill)
            fill.shader = RadialGradient(f.x - r * 0.24f, f.y - r * 0.4f, r * 1.6f, c0, c1, Shader.TileMode.CLAMP)
            canvas.drawCircle(f.x, f.y, r, fill)
            fill.shader = null
            text.color = if (dark) Color.WHITE else ink
            text.textSize = 21 * d
            canvas.drawText(f.label, f.x, f.y - (text.descent() + text.ascent()) / 2, text)
        }
        // The pills.
        for (p in pills) {
            val down = (keys and p.key) != 0
            val h = p.rect.height()
            fill.shader = RadialGradient(p.rect.left + p.rect.width() * 0.3f, p.rect.top + h * 0.2f, p.rect.width(),
                Color.argb(if (down) 140 else 204, 255, 255, 255), Color.argb(if (down) 40 else 77, 255, 255, 255), Shader.TileMode.CLAMP)
            canvas.drawRoundRect(p.rect, h / 2, h / 2, fill)
            fill.shader = null
            text.color = ink
            text.textSize = 12 * d
            text.letterSpacing = 0.08f
            canvas.drawText(p.label, p.rect.centerX(), p.rect.centerY() - (text.descent() + text.ascent()) / 2, text)
            text.letterSpacing = 0f
        }
    }

    private fun mix(a: Int, b: Int, t: Float): Int = Color.rgb(
        (Color.red(a) * (1 - t) + Color.red(b) * t).toInt(),
        (Color.green(a) * (1 - t) + Color.green(b) * t).toInt(),
        (Color.blue(a) * (1 - t) + Color.blue(b) * t).toInt())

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
        var now = 0
        val ending = event.actionMasked == MotionEvent.ACTION_UP || event.actionMasked == MotionEvent.ACTION_CANCEL
        if (!ending) {
            for (i in 0 until event.pointerCount) {
                if (event.actionMasked == MotionEvent.ACTION_POINTER_UP && i == event.actionIndex) continue
                now = now or keysAt(event.getX(i), event.getY(i))
            }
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
