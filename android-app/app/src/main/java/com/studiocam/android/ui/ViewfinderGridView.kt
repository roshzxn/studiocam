package com.studiocam.android.ui

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.view.View

class ViewfinderGridView(context: Context) : View(context) {
    private val gridPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.argb(95, 255, 255, 255)
        strokeWidth = 1.5f
        style = Paint.Style.STROKE
    }

    private val centerPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.argb(150, 255, 214, 10)
        strokeWidth = 2f
        style = Paint.Style.STROKE
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val w = width.toFloat()
        val h = height.toFloat()
        if (w <= 0f || h <= 0f) return

        // Rule of thirds
        canvas.drawLine(w / 3f, 0f, w / 3f, h, gridPaint)
        canvas.drawLine(w * 2f / 3f, 0f, w * 2f / 3f, h, gridPaint)
        canvas.drawLine(0f, h / 3f, w, h / 3f, gridPaint)
        canvas.drawLine(0f, h * 2f / 3f, w, h * 2f / 3f, gridPaint)

        // 90% broadcast action-safe box
        val mx = w * 0.05f
        val my = h * 0.05f
        canvas.drawRect(mx, my, w - mx, h - my, gridPaint)

        // Center crosshair
        val cx = w / 2f
        val cy = h / 2f
        val arm = 18f
        canvas.drawLine(cx - arm, cy, cx + arm, cy, centerPaint)
        canvas.drawLine(cx, cy - arm, cx, cy + arm, centerPaint)
    }
}
