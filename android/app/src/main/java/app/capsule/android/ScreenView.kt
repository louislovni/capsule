package app.capsule.android

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import android.graphics.RectF
import android.view.MotionEvent
import android.view.View

/** The game's picture, fitted to the view at its own shape (sharp pixels), and touches on it sent as the core's pointer
 * (libretro's -32767..32767 over the frame: the DS's touch screen, the GBA core's HUD and menus). */
class ScreenView(context: Context) : View(context) {
    var onPointer: ((Boolean, Int, Int) -> Unit)? = null
    private var bitmap: Bitmap? = null
    private val paint = Paint().apply { isFilterBitmap = false }
    private val lines = Paint()

    /** RENDU DE L'IMAGE (Settings.LOOKS): 0 Original (sharp), 1 Lissé HD, 2 Écran LCD (a grid between the pixels), 3 Télé
     * CRT (scanlines), 4 Remaster (smoothed, livelier colours). */
    var look = 0
        set(value) {
            field = value
            paint.isFilterBitmap = value == 1 || value == 3 || value == 4
            paint.colorFilter = if (value == 4) android.graphics.ColorMatrixColorFilter(android.graphics.ColorMatrix().apply {
                setSaturation(1.25f)
                postConcat(android.graphics.ColorMatrix(floatArrayOf(
                    1.06f, 0f, 0f, 0f, -6f, 0f, 1.06f, 0f, 0f, -6f, 0f, 0f, 1.06f, 0f, -6f, 0f, 0f, 0f, 1f, 0f)))
            }) else null
            invalidate()
        }
    /** 0: the picture fitted, centred. 1: as wide as the view, against its bottom (a GBA canvas taller than the screen,
     * upright with the plain look). 2: as wide as the view, from its top (a DS picture running on under the controls). */
    var align = 0
        set(value) { field = value; invalidate() }
    /** With align 1: the canvas' height in pixels (taller than the view); a smaller picture (a title screen) is fitted
     * in the middle of that canvas, as on iPhone. */
    var canvasHeight = 0
        set(value) { field = value; invalidate() }
    private val src = Rect()
    private val dst = RectF()

    fun show(b: Bitmap) {
        bitmap = b
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        val b = bitmap ?: return
        // The box the picture is fitted into: the view, or the tall canvas against its bottom edge.
        val boxH = if (align == 1 && canvasHeight > 0) canvasHeight.toFloat() else height.toFloat()
        val boxTop = height - boxH
        val scale = minOf(width.toFloat() / b.width, boxH / b.height)
        val w = b.width * scale
        val h = b.height * scale
        val top = if (align == 2) 0f else boxTop + (boxH - h) / 2
        dst.set((width - w) / 2, top, (width + w) / 2, top + h)
        src.set(0, 0, b.width, b.height)
        canvas.drawBitmap(b, src, dst, paint)
        val px = dst.width() / b.width
        val py = dst.height() / b.height
        when (look) {
            2 -> if (px >= 2.5f) { // the LCD's grid: a thin dark line between the pixels
                lines.color = android.graphics.Color.argb(46, 0, 0, 0)
                lines.strokeWidth = maxOf(1f, px / 6)
                for (i in 1 until b.width) { val x = dst.left + i * px; canvas.drawLine(x, dst.top, x, dst.bottom, lines) }
                for (j in 1 until b.height) { val y = dst.top + j * py; canvas.drawLine(dst.left, y, dst.right, y, lines) }
            }
            3 -> { // the CRT's scanlines: the lower part of each row darker
                lines.color = android.graphics.Color.argb(70, 0, 0, 0)
                lines.strokeWidth = maxOf(1f, py * 0.4f)
                for (j in 0 until b.height) { val y = dst.top + (j + 0.8f) * py; canvas.drawLine(dst.left, y, dst.right, y, lines) }
            }
        }
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (dst.isEmpty) return false
        val x = ((event.x - dst.left) / dst.width() * 65534 - 32767).toInt().coerceIn(-32767, 32767)
        val y = ((event.y - dst.top) / dst.height() * 65534 - 32767).toInt().coerceIn(-32767, 32767)
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_MOVE -> onPointer?.invoke(true, x, y)
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> onPointer?.invoke(false, x, y)
        }
        return true
    }
}
