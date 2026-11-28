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
    private val src = Rect()
    private val dst = RectF()

    fun show(b: Bitmap) {
        bitmap = b
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        val b = bitmap ?: return
        val scale = minOf(width.toFloat() / b.width, height.toFloat() / b.height)
        val w = b.width * scale
        val h = b.height * scale
        dst.set((width - w) / 2, (height - h) / 2, (width + w) / 2, (height + h) / 2)
        src.set(0, 0, b.width, b.height)
        canvas.drawBitmap(b, src, dst, paint)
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
