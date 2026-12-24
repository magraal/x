package dev.enforcer.shell

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.view.MotionEvent
import android.view.View
import kotlin.math.hypot
import kotlin.math.min

/**
 * Full-screen virtual controller. It draws the pad and sends input through
 * [InputBridge]. In play mode it tracks several pointers: left move stick,
 * right look pad, and the Fire, Alt-Fire, Jump and Pause buttons.
 *
 * In edit mode a drag moves a control, a drag on the small corner handle
 * resizes it, and a double tap cycles its opacity. Every change is saved
 * through [TouchLayoutStore].
 */
class TouchControlsOverlay(
    context: Context,
    private val store: TouchLayoutStore,
    private val bridge: InputBridge
) : View(context) {

    private val specs = HashMap<String, ControlSpec>()
    private val fillPaint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val strokePaint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        textAlign = Paint.Align.CENTER
        isFakeBoldText = true
    }

    private var editMode = false
    private val pointerControl = HashMap<Int, String>()
    private val pointerRef = HashMap<Int, FloatArray>()
    private var selectedId: String? = null
    private var dragMode = 0
    private var dragPointer = -1
    private var dragStart = FloatArray(3)
    private var lastTapAt = 0L
    private var lastTapId: String? = null

    init {
        for (id in allIds()) {
            specs[id] = loadSpec(id)
        }
    }

    fun allIds(): List<String> = IDS

    private fun loadSpec(id: String): ControlSpec {
        val def = DEFAULTS.getValue(id)
        return store.load(id, ControlSpec(def.cx, def.cy, def.radius, def.opacity))
    }

    fun reloadLayout() {
        for (id in allIds()) {
            specs[id] = loadSpec(id)
        }
        invalidate()
    }

    fun setEditMode(on: Boolean) {
        if (editMode == on) return
        releaseAll()
        editMode = on
        selectedId = null
        dragMode = 0
        dragPointer = -1
        invalidate()
    }

    fun isEditMode(): Boolean = editMode

    private fun releaseAll() {
        val active = pointerControl.values.toSet()
        for (id in active) {
            if (id == ID_MOVE) bridge.onMove(0f, 0f)
            if (id == ID_LOOK) bridge.onLook(0f, 0f)
            if (id in BUTTON_IDS) bridge.onButton(id, false)
        }
        pointerControl.clear()
        pointerRef.clear()
    }

    private fun radiusPx(spec: ControlSpec): Float = spec.radius * min(width, height)
    private fun centerX(spec: ControlSpec): Float = spec.cx * width
    private fun centerY(spec: ControlSpec): Float = spec.cy * height

    private fun handleX(spec: ControlSpec): Float = centerX(spec) + radiusPx(spec) * 0.95f
    private fun handleY(spec: ControlSpec): Float = centerY(spec) + radiusPx(spec) * 0.95f

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val shortSide = min(width, height).toFloat()
        for (id in allIds()) {
            val spec = specs[id] ?: continue
            val cx = centerX(spec)
            val cy = centerY(spec)
            val r = radiusPx(spec)
            val a = (spec.opacity * 255f).toInt().coerceIn(0, 255)

            fillPaint.color = Color.argb((spec.opacity * 90f).toInt().coerceIn(0, 255), 240, 240, 240)
            canvas.drawCircle(cx, cy, r, fillPaint)

            val selected = editMode && selectedId == id
            strokePaint.color = if (selected) Color.argb(255, 255, 190, 0) else Color.argb(a, 40, 40, 40)
            strokePaint.strokeWidth = if (selected) shortSide * 0.006f else shortSide * 0.003f
            strokePaint.style = Paint.Style.STROKE
            canvas.drawCircle(cx, cy, r, strokePaint)

            textPaint.color = Color.argb(a, 20, 20, 20)
            textPaint.textSize = r * 0.42f
            val label = LABELS.getValue(id)
            canvas.drawText(label, cx, cy + textPaint.textSize * 0.35f, textPaint)

            if (selected) {
                strokePaint.color = Color.argb(255, 0, 120, 220)
                canvas.drawCircle(handleX(spec), handleY(spec), maxOf(r * 0.32f, shortSide * 0.02f), strokePaint)
            }
        }
    }

    private fun hitTest(x: Float, y: Float, scale: Float): String? {
        for (id in IDS.reversed()) {
            val spec = specs[id] ?: continue
            val r = radiusPx(spec) * scale
            if (r <= 0f) continue
            if (hypot(x - centerX(spec), y - centerY(spec)) <= r) return id
        }
        return null
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent): Boolean {
        return if (editMode) handleEdit(event) else handlePlay(event)
    }

    private fun handleEdit(event: MotionEvent): Boolean {
        val x = event.x
        val y = event.y
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                val id = hitTest(x, y, 1.2f) ?: return true
                val spec = specs[id] ?: return true
                selectedId = id
                dragPointer = event.getPointerId(0)
                dragMode = 1
                dragStart = floatArrayOf(x, y, spec.radius)

                val dx = x - handleX(spec)
                val dy = y - handleY(spec)
                val handleR = maxOf(radiusPx(spec) * 0.45f, min(width, height) * 0.035f)
                if (hypot(dx, dy) <= handleR) {
                    dragMode = 2
                }

                val now = System.currentTimeMillis()
                if (lastTapId == id && now - lastTapAt <= 350L) {
                    val next = nextOpacity(spec.opacity)
                    spec.opacity = next
                    store.save(id, spec)
                    lastTapAt = 0L
                } else {
                    lastTapId = id
                    lastTapAt = now
                }
                invalidate()
            }
            MotionEvent.ACTION_MOVE -> {
                val index = event.findPointerIndex(dragPointer)
                if (index < 0 || dragMode == 0) return true
                val id = selectedId ?: return true
                val spec = specs[id] ?: return true
                if (dragMode == 1) {
                    spec.cx = TouchLayoutStore.clamp(spec.cx + (event.getX(index) - dragStart[0]) / width, 0.02f, 0.98f)
                    spec.cy = TouchLayoutStore.clamp(spec.cy + (event.getY(index) - dragStart[1]) / height, 0.02f, 0.98f)
                    dragStart[0] = event.getX(index)
                    dragStart[1] = event.getY(index)
                } else {
                    val dist = hypot(event.getX(index) - centerX(spec), event.getY(index) - centerY(spec))
                    spec.radius = TouchLayoutStore.clamp(dist / min(width, height), 0.02f, 0.42f)
                }
                invalidate()
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                val id = selectedId
                val spec = if (id != null) specs[id] else null
                if (dragMode != 0 && id != null && spec != null) {
                    store.save(id, spec)
                }
                dragMode = 0
                dragPointer = -1
            }
        }
        return true
    }

    private fun nextOpacity(current: Float): Float {
        val steps = floatArrayOf(0.3f, 0.5f, 0.7f, 1.0f)
        for (step in steps) {
            if (step > current + 0.01f) return step
        }
        return steps[0]
    }

    private fun handlePlay(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val index = event.actionIndex
                val pid = event.getPointerId(index)
                val id = hitTest(event.getX(index), event.getY(index), 1.1f) ?: return true
                val spec = specs[id] ?: return true
                pointerControl[pid] = id
                pointerRef[pid] = floatArrayOf(event.getX(index), event.getY(index))
                when (id) {
                    ID_MOVE -> updateMove(spec, event.getX(index), event.getY(index))
                    ID_LOOK -> bridge.onLook(0f, 0f)
                    else -> bridge.onButton(id, true)
                }
            }
            MotionEvent.ACTION_MOVE -> {
                for (i in 0 until event.pointerCount) {
                    val pid = event.getPointerId(i)
                    val id = pointerControl[pid] ?: continue
                    val spec = specs[id] ?: continue
                    val x = event.getX(i)
                    val y = event.getY(i)
                    when (id) {
                        ID_MOVE -> updateMove(spec, x, y)
                        ID_LOOK -> {
                            val ref = pointerRef[pid] ?: floatArrayOf(x, y)
                            val r = radiusPx(spec).coerceAtLeast(1f)
                            val dx = TouchLayoutStore.clamp((x - ref[0]) / r, -1f, 1f)
                            val dy = TouchLayoutStore.clamp((y - ref[1]) / r, -1f, 1f)
                            ref[0] = x
                            ref[1] = y
                            bridge.onLook(dx, dy)
                        }
                    }
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                val index = event.actionIndex
                val pid = event.getPointerId(index)
                val id = pointerControl.remove(pid)
                pointerRef.remove(pid)
                if (id != null) {
                    when (id) {
                        ID_MOVE -> bridge.onMove(0f, 0f)
                        ID_LOOK -> bridge.onLook(0f, 0f)
                        else -> bridge.onButton(id, false)
                    }
                }
            }
            MotionEvent.ACTION_CANCEL -> releaseAll()
        }
        return true
    }

    private fun updateMove(spec: ControlSpec, x: Float, y: Float) {
        val r = radiusPx(spec).coerceAtLeast(1f)
        var vx = (x - centerX(spec)) / r
        var vy = (y - centerY(spec)) / r
        val len = hypot(vx, vy)
        if (len > 1f) {
            vx /= len
            vy /= len
        }
        bridge.onMove(vx, vy)
    }

    companion object {
        const val ID_MOVE = "move"
        const val ID_LOOK = "look"
        const val ID_FIRE = "fire"
        const val ID_ALT_FIRE = "altfire"
        const val ID_JUMP = "jump"
        const val ID_PAUSE = "pause"

        private val BUTTON_IDS = setOf(ID_FIRE, ID_ALT_FIRE, ID_JUMP, ID_PAUSE)
        private val IDS = listOf(ID_MOVE, ID_LOOK, ID_FIRE, ID_ALT_FIRE, ID_JUMP, ID_PAUSE)

        private val DEFAULTS = mapOf(
            ID_MOVE to ControlSpec(0.16f, 0.72f, 0.12f, 0.55f),
            ID_LOOK to ControlSpec(0.84f, 0.72f, 0.14f, 0.55f),
            ID_FIRE to ControlSpec(0.90f, 0.40f, 0.060f, 0.70f),
            ID_ALT_FIRE to ControlSpec(0.74f, 0.27f, 0.055f, 0.70f),
            ID_JUMP to ControlSpec(0.60f, 0.82f, 0.055f, 0.70f),
            ID_PAUSE to ControlSpec(0.09f, 0.13f, 0.045f, 0.80f)
        )

        private val LABELS = mapOf(
            ID_MOVE to "MOVE",
            ID_LOOK to "LOOK",
            ID_FIRE to "FIRE",
            ID_ALT_FIRE to "ALT",
            ID_JUMP to "JUMP",
            ID_PAUSE to "II"
        )

        @JvmStatic
        fun allIdsStatic(): List<String> = IDS
    }
}
