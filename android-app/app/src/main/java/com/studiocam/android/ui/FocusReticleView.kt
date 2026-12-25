package com.studiocam.android.ui

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.view.View

class FocusReticleView(context: Context) : View(context) {
    private var tapX = -1f
    private var tapY = -1f
    private var active = false
    private var locked = false

    private val boxPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeWidth = 4f
    }

    private val hideRunnable = Runnable {
        active = false
        invalidate()
    }

    fun showTap(x: Float, y: Float) {
        removeCallbacks(hideRunnable)
        tapX = x
        tapY = y
        active = true
        locked = false
        invalidate()
        postDelayed({
            locked = true
            invalidate()
        }, 350L)
        postDelayed(hideRunnable, 1500L)
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        if (!active || tapX < 0f || tapY < 0f) return
        val size = 34f * resources.displayMetrics.density
        boxPaint.color = if (locked) Color.parseColor("#00E676") else Color.parseColor("#FACC15")
        val r = RectF(tapX - size, tapY - size, tapX + size, tapY + size)
        canvas.drawRoundRect(r, 12f, 12f, boxPaint)

        // Small center tick lines like DroidCam / stock camera
        val tick = 8f * resources.displayMetrics.density
        canvas.drawLine(tapX, r.top, tapX, r.top + tick, boxPaint)
        canvas.drawLine(tapX, r.bottom - tick, tapX, r.bottom, boxPaint)
        canvas.drawLine(r.left, tapY, r.left + tick, tapY, boxPaint)
        canvas.drawLine(r.right - tick, tapY, r.right, tapY, boxPaint)
    }
}
