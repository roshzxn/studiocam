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
    private var badgeText: String = ""

    private val boxPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeWidth = 4f
    }

    private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#FACC15")
        textSize = 11f * resources.displayMetrics.density
        isFakeBoldText = true
    }

    private val hideRunnable = Runnable {
        active = false
        invalidate()
    }

    fun showTap(x: Float, y: Float, evLabel: String = "") {
        removeCallbacks(hideRunnable)
        tapX = x
        tapY = y
        active = true
        locked = false
        badgeText = evLabel
        invalidate()
        postDelayed({
            locked = true
            invalidate()
        }, 320L)
        postDelayed(hideRunnable, 1700L)
    }

    fun updateEvBadge(evLabel: String) {
        if (!active) return
        removeCallbacks(hideRunnable)
        badgeText = evLabel
        invalidate()
        postDelayed(hideRunnable, 1700L)
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        if (!active || tapX < 0f || tapY < 0f) return
        val size = 32f * resources.displayMetrics.density
        val col = if (locked) Color.parseColor("#00E676") else Color.parseColor("#FACC15")
        boxPaint.color = col
        val r = RectF(tapX - size, tapY - size, tapX + size, tapY + size)
        canvas.drawRoundRect(r, 14f, 14f, boxPaint)

        val tick = 7f * resources.displayMetrics.density
        canvas.drawLine(tapX, r.top, tapX, r.top + tick, boxPaint)
        canvas.drawLine(tapX, r.bottom - tick, tapX, r.bottom, boxPaint)
        canvas.drawLine(r.left, tapY, r.left + tick, tapY, boxPaint)
        canvas.drawLine(r.right - tick, tapY, r.right, tapY, boxPaint)

        if (badgeText.isNotEmpty()) {
            textPaint.color = col
            canvas.drawText(badgeText, r.left, (r.top - 8f).coerceAtLeast(24f), textPaint)
        }
    }
}
