// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.content.Context
import io.github.zortos293.lichii.LichiiApplication
import java.util.concurrent.Executors

/**
 * Arnix: settings kept the same on the phone and the PC through settings.txt in the Save Sync
 * folder: the SteamGridDB key and the colour for all games and for each game. Whichever side
 * changed last wins, as a whole file.
 */
object ArnixSharedSettings {
    private const val PREFS = "arnix_shared_settings"
    private const val KEY_UPDATED = "updated"
    private const val FILE = "settings.txt"
    private val worker = Executors.newSingleThreadExecutor()

    private fun prefs() =
        LichiiApplication.appContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    /** A shared setting changed here: stamp it and send the file. */
    fun markChanged() {
        prefs().edit().putLong(KEY_UPDATED, System.currentTimeMillis()).apply()
        worker.execute { push(LichiiApplication.appContext) }
    }

    /** Takes the shared file when it is newer than what this phone has. Call off the main thread. */
    fun pull(context: Context) {
        try {
            val tree = ArnixSaveSync.treeUri(context) ?: return
            val folder = ArnixSaveSync.sharedFolder(context, tree) ?: return
            val file = folder.findFile(FILE) ?: return
            val text = context.contentResolver.openInputStream(file.uri)
                ?.bufferedReader()?.use { it.readText() } ?: return
            val values = text.lines().mapNotNull { line ->
                val at = line.indexOf('=')
                if (at <= 0) null else line.substring(0, at).trim() to line.substring(at + 1).trim()
            }.toMap()
            val updated = values["updated"]?.toLongOrNull() ?: return
            if (updated <= prefs().getLong(KEY_UPDATED, 0L)) return
            ArnixCovers.setApiKey(values["steamgriddb_key"] ?: "", share = false)
            ArnixLook.replaceColours(values.filterKeys { it.startsWith("colour") })
            prefs().edit().putLong(KEY_UPDATED, updated).apply()
            GameIconUtils.clearCache()
        } catch (e: Exception) {
            Log.warning("[ArnixSharedSettings] pull: ${e.message}")
        }
    }

    private fun push(context: Context) {
        try {
            val tree = ArnixSaveSync.treeUri(context) ?: return
            val folder = ArnixSaveSync.sharedFolder(context, tree) ?: return
            val lines = mutableListOf("updated=${prefs().getLong(KEY_UPDATED, 0L)}")
            ArnixCovers.apiKey().takeIf { it.isNotEmpty() }?.let { lines += "steamgriddb_key=$it" }
            ArnixLook.allColours().toSortedMap().forEach { (k, v) -> lines += "$k=$v" }
            val file = folder.findFile(FILE) ?: folder.createFile("text/plain", FILE) ?: return
            if (file.name != FILE) file.renameTo(FILE)
            context.contentResolver.openOutputStream(file.uri, "wt")?.use {
                it.write((lines.joinToString("\n") + "\n").toByteArray())
            }
        } catch (e: Exception) {
            Log.warning("[ArnixSharedSettings] push: ${e.message}")
        }
    }
}
