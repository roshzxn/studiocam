package com.studiocam.android.ui

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.view.View
import kotlin.math.abs

class ViewfinderGridView(context: Context) : View(context) {

    enum class GuideMode(val label: String) {
        NONE("Off"),
        THIRDS("3x3"),
        CINEMA_239("2.39:1"),
        VERTICAL_9_16("9:16")
    }

    var guideMode: GuideMode = GuideMode.THIRDS
        set(value) {
            field = value
            invalidate()
        }

    var showHorizonLevel: Boolean = true
        set(value) {
            field = value
            invalidate()
        }

    var tiltDegrees: Float = 0f
        set(value) {
            field = value
            if (showHorizonLevel) invalidate()
        }

    private val gridPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.argb(100, 255, 255, 255)
        strokeWidth = 1.5f
        style = Paint.Style.STROKE
    }

    private val maskPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.argb(135, 0, 0, 0)
        style = Paint.Style.FILL
    }

    private val centerPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.argb(170, 255, 214, 10)
        strokeWidth = 2f
        style = Paint.Style.STROKE
    }

    private val levelPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        strokeWidth = 3f
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
    }

    private fun dp(v: Float): Float = v * resources.displayMetrics.density

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val w = width.toFloat()
        val h = height.toFloat()
        if (w <= 0f || h <= 0f) return

        when (guideMode) {
            GuideMode.THIRDS -> {
                canvas.drawLine(w / 3f, 0f, w / 3f, h, gridPaint)
                canvas.drawLine(w * 2f / 3f, 0f, w * 2f / 3f, h, gridPaint)
                canvas.drawLine(0f, h / 3f, w, h / 3f, gridPaint)
                canvas.drawLine(0f, h * 2f / 3f, w, h * 2f / 3f, gridPaint)
                val mx = w * 0.05f
                val my = h * 0.05f
                canvas.drawRect(mx, my, w - mx, h - my, gridPaint)
            }
            GuideMode.CINEMA_239 -> {
                val targetH = w / 2.39f
                if (targetH < h) {
                    val bar = (h - targetH) / 2f
                    canvas.drawRect(0f, 0f, w, bar, maskPaint)
                    canvas.drawRect(0f, h - bar, w, h, maskPaint)
                    canvas.drawLine(0f, bar, w, bar, gridPaint)
                    canvas.drawLine(0f, h - bar, w, h - bar, gridPaint)
                }
            }
            GuideMode.VERTICAL_9_16 -> {
                val cropW = h * 9f / 16f
                val left = (w - cropW) / 2f
                val right = left + cropW
                canvas.drawRect(0f, 0f, left, h, maskPaint)
                canvas.drawRect(right, 0f, w, h, maskPaint)
                canvas.drawRect(left, 0f, right, h, gridPaint)
            }
            GuideMode.NONE -> Unit
        }

        val cx = w / 2f
        val cy = h / 2f
        if (guideMode != GuideMode.NONE) {
            val arm = dp(8f)
            canvas.drawLine(cx - arm, cy, cx + arm, cy, centerPaint)
            canvas.drawLine(cx, cy - arm, cx, cy + arm, centerPaint)
        }

        if (showHorizonLevel) {
            val clamped = tiltDegrees.coerceIn(-35f, 35f)
            val isLevel = abs(clamped) <= 1.2f
            levelPaint.color = if (isLevel) Color.parseColor("#10B981") else Color.argb(210, 250, 204, 21)

            // Reference wing ticks
            val gap = dp(28f)
            val wing = dp(12f)
            canvas.drawLine(cx - gap - wing, cy, cx - gap, cy, gridPaint)
            canvas.drawLine(cx + gap, cy, cx + gap + wing, cy, gridPaint)

            // Live horizon bar rotated by sensor tilt
            canvas.save()
            canvas.rotate(-clamped, cx, cy)
            val barHalf = dp(22f)
            canvas.drawLine(cx - barHalf, cy, cx + barHalf, cy, levelPaint)
            canvas.restore()
        }
    }
}
