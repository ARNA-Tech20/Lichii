// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.content.Context
import io.github.zortos293.lichii.LichiiApplication
import io.github.zortos293.lichii.NativeLibrary
import java.util.concurrent.Executors

/**
 * Arnix: settings kept the same on the phone and the PC through settings.txt in the Save Sync
 * folder: the SteamGridDB key, and the colour and look for all games and for each game. Each one
 * has a time of its own, and the later change of each wins (the native side merges them).
 */
object ArnixSharedSettings {
    private const val PREFS = "arnix_shared_settings"
    private const val KEY_STATE = "state"
    private const val KEY_COVERS = "steamgriddb_key"

    /** What builds up to 59 kept: one time for all of them. */
    private const val KEY_UPDATED = "updated"
    private const val FILE = "settings.txt"
    private val worker = Executors.newSingleThreadExecutor()

    private fun prefs() =
        LichiiApplication.appContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    /** A shared setting changed here, or another device may have changed one. */
    fun sync() = worker.execute {
        try {
            // Remember what changed here and when, also while the shared folder can't be reached.
            merge("")
            val context = LichiiApplication.appContext
            val tree = ArnixSaveSync.treeUri(context) ?: return@execute
            val folder = ArnixSaveSync.sharedFolder(context, tree)
            val file = merge(folder.read(FILE)?.decodeToString() ?: "")
            if (file.isNotEmpty()) folder.write(FILE, file.toByteArray())
        } catch (e: Exception) {
            Log.warning("[ArnixSharedSettings] ${e.message}")
        }
    }

    /** Merges with the shared file's text and returns what to write there, "" for nothing. */
    private fun merge(shared: String): String {
        val current = values()
        val (state, file, merged) = NativeLibrary.arnixMergeSettings(
            prefs().getString(KEY_STATE, "") ?: "",
            current.entries.joinToString("") { (key, value) -> "$key=$value\n" },
            shared,
            System.currentTimeMillis(),
            prefs().getLong(KEY_UPDATED, 1L)
        )
        val now = merged.lines().filter { it.indexOf('=') > 0 }
            .associate { it.substringBefore('=') to it.substringAfter('=') }
        if (now != current) apply(now)
        prefs().edit().putString(KEY_STATE, state).apply()
        return file
    }

    private fun values(): Map<String, String> = buildMap {
        ArnixCovers.apiKey().takeIf { it.isNotEmpty() }?.let { put(KEY_COVERS, it) }
        putAll(ArnixLook.allColours())
        putAll(ArnixLook.allLooks())
    }

    private fun apply(values: Map<String, String>) {
        val key = values[KEY_COVERS] ?: ""
        if (key != ArnixCovers.apiKey()) {
            ArnixCovers.setApiKey(key, share = false)
            GameIconUtils.clearCache()
        }
        ArnixLook.replaceColours(values.filterKeys { it.startsWith("colour") })
        ArnixLook.replaceLooks(values.filterKeys { it.startsWith("look_") })
    }
}
