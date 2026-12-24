package dev.enforcer.shell

import android.content.Context
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TreeMap

/**
 * Read-only recursive scan of the user-selected X-COM: Enforcer folder through
 * the Storage Access Framework. It never writes to, moves, or deletes game
 * files. It only records metadata and the first 4 bytes (magic hex) of each
 * file into files/logs/re-inventory.json.
 */
class SafInventoryScanner(private val context: Context) {

    data class Result(
        val json: String,
        val summary: String,
        val verdict: InventoryVerdict
    )

    fun scan(tree: Uri, maxEntries: Int = 5000, maxDepth: Int = 6): Result {
        val startedAt = System.currentTimeMillis()
        val root = DocumentFile.fromTreeUri(context, tree)
            ?: throw IllegalStateException("DocumentFile.fromTreeUri returned null for $tree")

        val exeFiles = JSONArray()
        val dllFiles = JSONArray()
        val samples = JSONArray()
        val extensions = TreeMap<String, Int>()
        val magicCounts = TreeMap<String, Int>()
        val topLevel = ArrayList<String>()
        val errors = ArrayList<String>()

        var files = 0
        var dirs = 0
        var totalBytes = 0L
        var truncated = false
        var exeFound = false
        var peExeFound = false
        var dllCount = 0
        var systemFolderPresent = false

        val stack = ArrayDeque<Pair<DocumentFile, Int>>()
        stack.addLast(root to 0)
        val seenDirs = HashSet<String>()

        while (stack.isNotEmpty()) {
            val (dir, depth) = stack.removeLast()
            val key = dir.uri.toString()
            if (!seenDirs.add(key)) continue
            val children = try {
                dir.listFiles()
            } catch (t: Throwable) {
                errors.add("listFiles(${dir.name}): $t")
                continue
            }
            for (child in children) {
                if (files + dirs >= maxEntries) {
                    truncated = true
                    break
                }
                val name = child.name ?: "(unnamed)"
                if (depth == 0) {
                    topLevel.add(name + if (child.isDirectory) "/" else "")
                }
                if (child.isDirectory) {
                    dirs++
                    if (name.equals("System", ignoreCase = true)) {
                        systemFolderPresent = true
                    }
                    if (depth + 1 <= maxDepth) {
                        stack.addLast(child to depth + 1)
                    }
                    continue
                }
                files++
                val size = child.length()
                if (size > 0) totalBytes += size
                val ext = extensionOf(name)
                extensions[ext] = (extensions[ext] ?: 0) + 1
                val magic = readMagic(child.uri)
                if (magic.isNotEmpty()) {
                    magicCounts[magic] = (magicCounts[magic] ?: 0) + 1
                }
                val entry = JSONObject()
                    .put("name", name)
                    .put("ext", ext)
                    .put("size", size)
                    .put("magic", magic)
                    .put("depth", depth)
                if (samples.length() < SAMPLE_LIMIT) {
                    samples.put(entry)
                }
                if (ext == "exe") {
                    exeFound = true
                    if (magic == "4D5A") {
                        peExeFound = true
                    }
                    if (exeFiles.length() < 50) {
                        exeFiles.put(entry)
                    }
                } else if (ext == "dll") {
                    dllCount++
                    if (dllFiles.length() < 200) {
                        dllFiles.put(entry)
                    }
                }
            }
        }

        val verdict = InventoryVerdict(
            exeFound = exeFound,
            peExeFound = peExeFound,
            dllCount = dllCount,
            systemFolderPresent = systemFolderPresent,
            totalFiles = files
        )

        val finishedAt = System.currentTimeMillis()
        val stamp = SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ssZ", Locale.US).format(Date(startedAt))
        val json = JSONObject()
            .put("schema", 1)
            .put("scannedAt", stamp)
            .put("tree", tree.toString())
            .put("readOnly", true)
            .put("exeFound", exeFound)
            .put("peExeFound", peExeFound)
            .put("dllCount", dllCount)
            .put("totalFiles", files)
            .put("totalDirs", dirs)
            .put("totalBytes", totalBytes)
            .put("scanTruncated", truncated)
            .put("systemFolderPresent", systemFolderPresent)
            .put("durationMs", finishedAt - startedAt)
            .put("topLevel", JSONArray(topLevel))
            .put("extensions", mapToJson(extensions))
            .put("magicCounts", mapToJson(magicCounts))
            .put("exeFiles", exeFiles)
            .put("dllFiles", dllFiles)
            .put("samples", samples)
            .put("errors", JSONArray(errors))
            .toString(2)

        val out = StringBuilder()
        out.append("tree=").append(tree).append('\n')
        out.append("exeFound=").append(exeFound).append('\n')
        out.append("peExeFound(MZ)=").append(peExeFound).append('\n')
        out.append("dllCount=").append(dllCount).append('\n')
        out.append("totalFiles=").append(files).append('\n')
        out.append("totalDirs=").append(dirs).append('\n')
        out.append("totalBytes=").append(totalBytes).append('\n')
        out.append("scanTruncated=").append(if (truncated) "yes" else "no").append('\n')
        out.append("SystemFolderPresent=").append(if (systemFolderPresent) "yes" else "no").append('\n')
        out.append("topLevel=").append(topLevel.joinToString(", ")).append('\n')
        out.append("extensions:\n")
        for ((ext, count) in extensions) {
            out.append("  ").append(ext).append('=').append(count).append('\n')
        }
        out.append("magicHex:\n")
        for ((magic, count) in magicCounts) {
            out.append("  ").append(magic).append('=').append(count).append('\n')
        }
        for (err in errors) {
            out.append("error=").append(err).append('\n')
        }
        out.append("note=The scan is read-only. 4D5A is the MZ header of a PE file. ")
        out.append("Magic and counts come from file bytes and metadata, not from the game code.\n")

        return Result(json = json, summary = out.toString(), verdict = verdict)
    }

    fun writeInventory(logDir: File, json: String): File {
        if (!logDir.exists()) logDir.mkdirs()
        val file = File(logDir, "re-inventory.json")
        FileOutputStream(file).use { out ->
            out.write(json.toByteArray(Charsets.UTF_8))
            out.flush()
            out.getFD().sync()
        }
        return file
    }

    private fun mapToJson(map: Map<String, Int>): JSONObject {
        val obj = JSONObject()
        for ((key, value) in map) {
            obj.put(key, value)
        }
        return obj
    }

    private fun readMagic(uri: Uri): String {
        return try {
            context.contentResolver.openInputStream(uri)?.use { input ->
                val buf = ByteArray(4)
                var read = 0
                while (read < 4) {
                    val n = input.read(buf, read, 4 - read)
                    if (n < 0) break
                    read += n
                }
                if (read <= 0) return "?"
                val sb = StringBuilder()
                for (i in 0 until read) {
                    sb.append(String.format(Locale.US, "%02X", buf[i].toInt() and 0xFF))
                }
                sb.toString()
            } ?: "?"
        } catch (t: Throwable) {
            "?"
        }
    }

    private fun extensionOf(name: String): String {
        val dot = name.lastIndexOf('.')
        if (dot <= 0 || dot == name.length - 1) return "(none)"
        return name.substring(dot + 1).lowercase(Locale.US)
    }

    companion object {
        private const val SAMPLE_LIMIT = 200
    }
}
