package dev.enforcer.shell

import java.util.Locale

/**
 * Sink for virtual controller events. A future native engine host or an
 * external Wine/Box64 runtime must implement this interface.
 *
 * Coordinates are normalized to the range -1..1. Screen axes match Android:
 * +x is right and +y is down.
 */
interface InputBridge {
    /** Movement stick vector. (0, 0) when the stick is released. */
    fun onMove(x: Float, y: Float)

    /** Look/aim delta since the last event. (0, 0) when the pad is released. */
    fun onLook(dx: Float, dy: Float)

    /** Button state change. Button ids: fire, altfire, jump, pause. */
    fun onButton(id: String, pressed: Boolean)
}

/**
 * Default bridge for this shell. It does not touch the game. It keeps the last
 * values and sends button changes and throttled stick updates to a text sink.
 */
class LogInputBridge(private val sink: java.util.function.Consumer<String>) : InputBridge {

    @Volatile
    var lastMove: String = "0.00,0.00"
        private set

    @Volatile
    var lastLook: String = "0.00,0.00"
        private set

    @Volatile
    var activeButtons: String = ""
        private set

    private val pressed = LinkedHashSet<String>()
    private var lastMoveSinkAt = 0L

    override fun onMove(x: Float, y: Float) {
        lastMove = fmt(x, y)
        val now = System.currentTimeMillis()
        if (now - lastMoveSinkAt >= 250L) {
            lastMoveSinkAt = now
            sink.accept("input: stick move=$lastMove")
        }
    }

    override fun onLook(dx: Float, dy: Float) {
        lastLook = fmt(dx, dy)
    }

    @Synchronized
    override fun onButton(id: String, pressed: Boolean) {
        if (pressed) {
            this.pressed.add(id)
        } else {
            this.pressed.remove(id)
        }
        activeButtons = this.pressed.joinToString(",")
        sink.accept("input: button=$id pressed=$pressed active=[$activeButtons]")
    }

    fun snapshot(): String = "move=$lastMove look=$lastLook active=[$activeButtons]"

    private fun fmt(a: Float, b: Float): String =
        String.format(Locale.US, "%.2f,%.2f", a, b)
}
