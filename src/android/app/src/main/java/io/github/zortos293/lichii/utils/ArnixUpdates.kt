// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.content.Context
import android.content.Intent
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import io.github.zortos293.lichii.NativeLibrary
import io.github.zortos293.lichii.model.InstallResult
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Arnix: installs the updates and DLC (.nsp, .nsz) put in a folder the player picked: phone
 * storage, an SD card or USB drive, or a cloud app that offers its folders in the picker. Each
 * file is installed once; files changed in the last minute are still being copied and wait.
 */
object ArnixUpdates {
    private const val PREFS = "arnix_updates"
    private const val KEY_TREE = "tree_uri"
    private const val KEY_DONE = "done"
    private const val KEY_LAST_CHECK = "last_check"
    private val running = AtomicBoolean(false)

    data class Outcome(
        val installed: Int,
        val failed: List<String>,
        val baseGames: List<String>,
        val unreachable: Boolean
    )

    fun treeUri(context: Context): Uri? =
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            .getString(KEY_TREE, null)?.let(Uri::parse)

    fun setTreeUri(context: Context, uri: Uri?) {
        val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        if (uri == null) {
            prefs.edit().remove(KEY_TREE).apply()
            return
        }
        context.contentResolver.takePersistableUriPermission(
            uri,
            Intent.FLAG_GRANT_READ_URI_PERMISSION
        )
        prefs.edit().putString(KEY_TREE, uri.toString()).apply()
    }

    /** True when the last check is older than minIntervalMs (so resuming the app often is cheap). */
    fun due(context: Context, minIntervalMs: Long): Boolean {
        val last = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            .getLong(KEY_LAST_CHECK, 0L)
        return System.currentTimeMillis() - last >= minIntervalMs
    }

    /** Installs what is new. Runs on the calling (background) thread; null when it was off or busy. */
    fun installNew(context: Context): Outcome? {
        val tree = treeUri(context) ?: return null
        if (NativeLibrary.isRunning() || !running.compareAndSet(false, true)) {
            return null
        }
        try {
            val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            prefs.edit().putLong(KEY_LAST_CHECK, System.currentTimeMillis()).apply()
            val root = DocumentFile.fromTreeUri(context, tree)
            if (root == null || !root.canRead()) {
                return Outcome(0, emptyList(), emptyList(), unreachable = true)
            }
            val done = prefs.getStringSet(KEY_DONE, emptySet())!!.toMutableSet()
            val pending = mutableListOf<DocumentFile>()
            collect(root, 0, pending)

            val now = System.currentTimeMillis()
            var installed = 0
            val failed = mutableListOf<String>()
            val baseGames = mutableListOf<String>()
            for (file in pending) {
                val stamp = "${file.uri}|${file.length()}|${file.lastModified()}"
                if (stamp in done || now - file.lastModified() < 60_000L) {
                    continue
                }
                val name = file.name ?: file.uri.toString()
                when (InstallResult.from(NativeLibrary.installFileToNand(file.uri.toString()) { _, _ -> false })) {
                    InstallResult.Success, InstallResult.Overwrite -> installed++
                    InstallResult.BaseInstallAttempted -> baseGames += name
                    InstallResult.PartialFailure, InstallResult.Failure -> failed += name
                }
                done += stamp
            }
            // Keep the list from growing without end as files come and go.
            val trimmed = if (done.size > 500) done.toList().takeLast(500).toSet() else done
            prefs.edit().putStringSet(KEY_DONE, trimmed).apply()
            return Outcome(installed, failed, baseGames, unreachable = false)
        } finally {
            running.set(false)
        }
    }

    private fun collect(dir: DocumentFile, depth: Int, out: MutableList<DocumentFile>) {
        if (depth > 4) return
        for (child in dir.listFiles()) {
            if (child.isDirectory) {
                collect(child, depth + 1, out)
            } else {
                val name = child.name?.lowercase() ?: continue
                if (name.endsWith(".nsp") || name.endsWith(".nsz")) out += child
            }
        }
    }
}
