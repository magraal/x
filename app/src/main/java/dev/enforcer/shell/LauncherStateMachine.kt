package dev.enforcer.shell

/**
 * States of the launcher shell.
 *
 * NO_FOLDER: no game folder is selected.
 * SCANNING: the SAF inventory scan of the selected folder is running.
 * INVALID_SET: the scan finished, but the selected folder is not a valid game set
 *   (no .exe found, or no System folder).
 * READY_FOR_BRIDGE: valid game folder (exe and System folder present), but the
 *   inventory is not rich enough for RE work. An external Wine/Box64 runtime can
 *   now be tried; this APK still does not run the game.
 * READY_FOR_RE: valid game folder with a PE .exe (MZ magic) and at least one DLL.
 *   The re-inventory.json captures what the RE and viewer work needs.
 */
enum class LauncherState {
    NO_FOLDER,
    SCANNING,
    INVALID_SET,
    READY_FOR_BRIDGE,
    READY_FOR_RE
}

/** Result of one SAF inventory scan, as seen by the launcher state machine. */
data class InventoryVerdict(
    val exeFound: Boolean,
    val peExeFound: Boolean,
    val dllCount: Int,
    val systemFolderPresent: Boolean,
    val totalFiles: Int
)

/** Small Java-friendly listener so MainActivity.java can observe state changes. */
fun interface StateListener {
    fun onState(state: LauncherState, reason: String)
}

/**
 * Pure state holder. It does no file I/O. Callers report scan events and the
 * machine moves between the five states in a fixed order.
 */
class LauncherStateMachine {

    var state: LauncherState = LauncherState.NO_FOLDER
        private set

    var lastReason: String = "no folder picked yet"
        private set

    private val listeners = ArrayList<StateListener>()

    fun addListener(listener: StateListener) {
        listeners.add(listener)
        listener.onState(state, lastReason)
    }

    private fun moveTo(next: LauncherState, reason: String) {
        state = next
        lastReason = reason
        for (listener in listeners) {
            listener.onState(next, reason)
        }
    }

    /** User picked a folder in the SAF picker. */
    fun onFolderPicked(tree: String) {
        moveTo(LauncherState.SCANNING, "scanning tree=$tree")
    }

    /** The scan threw or the picker returned no tree. */
    fun onScanFailed(error: String) {
        moveTo(LauncherState.INVALID_SET, "scan failed: $error")
    }

    /** The scan finished. The verdict decides the next state. */
    fun onScanFinished(verdict: InventoryVerdict) {
        when {
            !verdict.exeFound || !verdict.systemFolderPresent ->
                moveTo(
                    LauncherState.INVALID_SET,
                    "invalid game set: exeFound=${verdict.exeFound}, " +
                        "SystemFolderPresent=${verdict.systemFolderPresent}"
                )
            verdict.peExeFound && verdict.dllCount > 0 ->
                moveTo(
                    LauncherState.READY_FOR_RE,
                    "PE .exe and ${verdict.dllCount} DLL(s) found; RE inventory is ready"
                )
            else ->
                moveTo(
                    LauncherState.READY_FOR_BRIDGE,
                    "valid game folder; external bridge can be tried"
                )
        }
    }

    /** The user cleared the folder selection. */
    fun reset() {
        moveTo(LauncherState.NO_FOLDER, "folder selection cleared")
    }
}
