package com.studiocam.android.ui

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.view.View
import kotlin.math.min

class StudioCamLogoView(context: Context) : View(context) {
    private val bgPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#0B0F17")
        style = Paint.Style.FILL
    }
    private val borderPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#243047")
        style = Paint.Style.STROKE
    }
    private val redPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#EF4444")
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
    }
    private val greenPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#10B981")
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
    }
    private val housingPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#334155")
        style = Paint.Style.STROKE
    }
    private val glassPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#38BDF8")
        style = Paint.Style.FILL
    }
    private val dotPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#EF4444")
        style = Paint.Style.FILL
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val s = min(width, height).toFloat()
        if (s <= 0f) return
        val cx = width / 2f
        val cy = height / 2f
        val rad = s * 0.22f

        val rect = RectF(cx - s * 0.46f, cy - s * 0.46f, cx + s * 0.46f, cy + s * 0.46f)
        canvas.drawRoundRect(rect, rad, rad, bgPaint)
        borderPaint.strokeWidth = s * 0.03f
        canvas.drawRoundRect(rect, rad, rad, borderPaint)

        val ringR = s * 0.31f
        val arcBox = RectF(cx - ringR, cy - ringR, cx + ringR, cy + ringR)
        redPaint.strokeWidth = s * 0.055f
        greenPaint.strokeWidth = s * 0.055f
        canvas.drawArc(arcBox, 225f, 180f, false, redPaint)
        canvas.drawArc(arcBox, 45f, 180f, false, greenPaint)

        housingPaint.strokeWidth = s * 0.035f
        canvas.drawCircle(cx, cy, s * 0.21f, housingPaint)
        canvas.drawCircle(cx, cy, s * 0.11f, glassPaint)
        canvas.drawCircle(cx + s * 0.26f, cy - s * 0.26f, s * 0.055f, dotPaint)
    }
}
