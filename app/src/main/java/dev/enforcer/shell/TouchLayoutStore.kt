package dev.enforcer.shell

import android.content.Context
import android.content.SharedPreferences

/**
 * Position and size of one virtual control. Values are fractions of the
 * overlay view, so the layout survives rotation and different screens:
 * cx, cy in 0..1 (center of the control), radius as a fraction of the shorter
 * screen side, opacity in 0.2..1.
 */
data class ControlSpec(
    var cx: Float,
    var cy: Float,
    var radius: Float,
    var opacity: Float
)

/** Persists the touch layout in SharedPreferences. */
class TouchLayoutStore(context: Context) {

    private val prefs: SharedPreferences =
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)

    fun load(id: String, def: ControlSpec): ControlSpec = ControlSpec(
        clamp(prefs.getFloat("$id.cx", def.cx), 0.02f, 0.98f),
        clamp(prefs.getFloat("$id.cy", def.cy), 0.02f, 0.98f),
        clamp(prefs.getFloat("$id.radius", def.radius), 0.02f, 0.45f),
        clamp(prefs.getFloat("$id.opacity", def.opacity), 0.2f, 1.0f)
    )

    fun save(id: String, spec: ControlSpec) {
        prefs.edit()
            .putFloat("$id.cx", clamp(spec.cx, 0.02f, 0.98f))
            .putFloat("$id.cy", clamp(spec.cy, 0.02f, 0.98f))
            .putFloat("$id.radius", clamp(spec.radius, 0.02f, 0.45f))
            .putFloat("$id.opacity", clamp(spec.opacity, 0.2f, 1.0f))
            .apply()
    }

    fun reset(id: String) {
        val edit = prefs.edit()
        edit.remove("$id.cx")
        edit.remove("$id.cy")
        edit.remove("$id.radius")
        edit.remove("$id.opacity")
        edit.apply()
    }

    fun resetAll(ids: Collection<String>) {
        val edit = prefs.edit()
        for (id in ids) {
            edit.remove("$id.cx")
            edit.remove("$id.cy")
            edit.remove("$id.radius")
            edit.remove("$id.opacity")
        }
        edit.apply()
    }

    companion object {
        private const val PREFS_NAME = "enforcer_touch_layout"

        fun clamp(value: Float, min: Float, max: Float): Float =
            if (value < min) min else if (value > max) max else value
    }
}
