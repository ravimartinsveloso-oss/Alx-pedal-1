package com.pedalbox

import android.content.Context
import android.graphics.*
import android.view.MotionEvent
import android.view.View
import kotlin.math.*

class PedalView(c: Context, private val name: String, private val color: Int,
    private val second: String?, private val send: (Boolean, Float, Float) -> Unit) : View(c) {
    private val p = Paint(Paint.ANTI_ALIAS_FLAG).apply { textAlign = Paint.Align.CENTER; typeface = Typeface.DEFAULT_BOLD }
    private val values = floatArrayOf(0.5f, 0.5f)
    private var drag = -1
    private var lastY = 0f
    var active = false
        set(v) { field = v; update() }

    init { update() }
    private fun update() { send(active, values[0], values[1]); invalidate() }
    private fun knobX(i: Int) = if (second == null) width / 2f else width * (0.28f + 0.44f * i)

    override fun onMeasure(w: Int, h: Int) {
        val x = MeasureSpec.getSize(w); setMeasuredDimension(x, (x * 1.45f).toInt())
    }

    override fun onDraw(g: Canvas) {
        val w = width.toFloat(); val h = height.toFloat()
        p.color = color; g.drawRoundRect(0f, 0f, w, h, w * .08f, w * .08f, p)
        for (i in 0..(if (second == null) 0 else 1)) {
            val x = knobX(i); val y = h * .22f; val r = w * .16f
            p.color = Color.rgb(20, 20, 20); g.drawCircle(x, y, r, p)
            val a = Math.toRadians(135.0 + 270 * values[i])
            p.color = Color.WHITE; p.strokeWidth = w * .03f
            g.drawLine(x, y, x + r * cos(a).toFloat(), y + r * sin(a).toFloat(), p)
            p.textSize = w * .075f
            g.drawText(if (i == 0) "NÍVEL" else second!!, x, y + r + w * .1f, p)
        }
        p.textSize = w * .12f; g.drawText(name, w / 2, h * .54f, p)
        p.color = if (active) Color.RED else Color.rgb(60, 20, 20); g.drawCircle(w / 2, h * .62f, w * .035f, p)
        p.color = Color.LTGRAY; g.drawCircle(w / 2, h * .82f, w * .16f, p)
        p.color = Color.GRAY; g.drawCircle(w / 2, h * .82f, w * .11f, p)
    }

    override fun onTouchEvent(e: MotionEvent): Boolean {
        when (e.action) {
            MotionEvent.ACTION_DOWN -> {
                drag = if (e.y < height * .42f) { if (second != null && e.x > width / 2) 1 else 0 } else -1
                lastY = e.y
                if (drag >= 0) parent.requestDisallowInterceptTouchEvent(true)
            }
            MotionEvent.ACTION_MOVE -> if (drag >= 0) {
                values[drag] = (values[drag] + (lastY - e.y) / 300f).coerceIn(0f, 1f)
                lastY = e.y; update()
            }
            MotionEvent.ACTION_UP -> if (drag < 0 && e.y > height * .65f) active = !active
        }
        return true
    }
}
