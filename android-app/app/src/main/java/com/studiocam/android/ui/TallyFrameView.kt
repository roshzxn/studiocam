package com.studiocam.android.ui

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.util.AttributeSet
import android.view.View

class TallyFrameView @JvmOverloads constructor(
    context: Context,
    attrs: AttributeSet? = null
) : View(context, attrs) {

    var tallyState: String = "standby"
        set(value) {
            field = value
            invalidate()
        }

    private val borderPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
    }

    private fun dp(v: Float): Float = v * resources.displayMetrics.density

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val (color, strokeDp) = when (tallyState) {
            "program" -> Color.parseColor("#FF1E2D") to 6f
            "preview" -> Color.parseColor("#00E676") to 5f
            "lost" -> Color.parseColor("#F59E0B") to 5f
            else -> Color.parseColor("#2A2F3A") to 2f
        }
        val stroke = dp(strokeDp)
        borderPaint.color = color
        borderPaint.strokeWidth = stroke
        val half = stroke / 2f
        canvas.drawRoundRect(
            RectF(half, half, width - half, height - half),
            dp(12f), dp(12f), borderPaint
        )
    }
}
