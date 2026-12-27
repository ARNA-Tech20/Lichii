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
 * file is installed once, unless it failed; files changed in the last minute are still being
 * copied and wait. A version that is not newer than the installed one is left out.
 */
object ArnixUpdates {
    private const val PREFS = "arnix_updates"
    private const val KEY_TREE = "tree_uri"
    private const val KEY_DONE = "done"
    private const val KEY_FAILED = "failed"
    private const val KEY_LAST_CHECK = "last_check"

    /** A file that can't be installed is tried this often by itself, and again on Check now. */
    private const val MOST_TRIES = 3
    private const val GAME_WAITS_MS = 30_000L
    private val running = AtomicBoolean(false)

    private val gate = Object()
    private var gameActive = false
    private var installing = false

    @Volatile
    private var dropFile = false

    data class Outcome(
        val installed: Int = 0,
        val already: Int = 0,
        val failed: List<String> = emptyList(),
        /** One of them failed for the first time. */
        val newFailure: Boolean = false,
        val baseGames: List<String> = emptyList(),
        val unreachable: Boolean = false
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

    /**
     * A game is about to use what is installed: no other file is started until [gameStopped], and
     * the one that is being installed gets a moment to finish. A big one is dropped after that; the
     * version that was there stays, and the file is installed after the game.
     */
    fun gameStarts(context: Context, waiting: () -> Unit) {
        synchronized(gate) {
            gameActive = true
            if (!installing) return
        }
        waiting()
        // The next look at the folder should not wait for the usual pause.
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().remove(KEY_LAST_CHECK).apply()
        val patience = System.currentTimeMillis() + GAME_WAITS_MS
        synchronized(gate) {
            while (installing) {
                if (System.currentTimeMillis() >= patience) dropFile = true
                gate.wait(200)
            }
        }
    }

    fun gameStopped() = synchronized(gate) { gameActive = false }

    /**
     * Installs what is new, or with [everything] looks at every file again. Runs on the calling
     * (background) thread; null when it was off or busy.
     */
    fun installNew(context: Context, everything: Boolean): Outcome? {
        val tree = treeUri(context) ?: return null
        if (NativeLibrary.isRunning() || !running.compareAndSet(false, true)) {
            return null
        }
        try {
            val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            prefs.edit().putLong(KEY_LAST_CHECK, System.currentTimeMillis()).apply()
            val root = DocumentFile.fromTreeUri(context, tree)
            if (root == null || !root.canRead()) {
                return Outcome(unreachable = true)
            }
            val done = prefs.getStringSet(KEY_DONE, emptySet())!!.toMutableSet()
            // "<tries>|<stamp>"
            val tries = prefs.getStringSet(KEY_FAILED, emptySet())!!.associate {
                it.substringAfter('|') to (it.substringBefore('|').toIntOrNull() ?: 0)
            }.toMutableMap()
            val now = System.currentTimeMillis()
            val pending = mutableListOf<DocumentFile>()
            collect(root, 0, pending)
            // The newest dump is mostly the newest version. Older ones are then left out at once.
            val files = pending.map { Triple(it, it.lastModified(), it.length()) }
                .sortedByDescending { it.second }

            var installed = 0
            var already = 0
            var newFailure = false
            val failed = mutableListOf<String>()
            val baseGames = mutableListOf<String>()
            for ((file, modified, size) in files) {
                val stamp = "${file.uri}|$size|$modified"
                if (now - modified < 60_000L) continue
                if (!everything && (stamp in done || (tries[stamp] ?: 0) >= MOST_TRIES)) continue
                synchronized(gate) {
                    installing = !gameActive
                    dropFile = false
                }
                if (!installing) break // The rest installs after the game.
                val name = file.name ?: file.uri.toString()
                val result = try {
                    InstallResult.from(
                        NativeLibrary.arnixInstallNewer(file.uri.toString()) { _, _ -> dropFile }
                    )
                } finally {
                    synchronized(gate) {
                        installing = false
                        gate.notifyAll()
                    }
                }
                when (result) {
                    InstallResult.Success, InstallResult.Overwrite -> installed++
                    InstallResult.NewerInstalled -> already++
                    InstallResult.BaseInstallAttempted -> baseGames += name
                    InstallResult.PartialFailure, InstallResult.Failure -> {
                        if (dropFile) break
                        val before = tries[stamp] ?: 0
                        tries[stamp] = before + 1
                        newFailure = newFailure || before == 0
                        failed += name
                        done -= stamp
                        continue
                    }
                }
                tries -= stamp
                done += stamp
            }
            // Keep the lists from growing without end as files come and go.
            val trimmed = if (done.size > 500) done.toList().takeLast(500).toSet() else done
            val there = files.map { (file, modified, size) -> "${file.uri}|$size|$modified" }.toSet()
            prefs.edit()
                .putStringSet(KEY_DONE, trimmed)
                .putStringSet(
                    KEY_FAILED,
                    tries.filterKeys { it in there }.map { (stamp, count) -> "$count|$stamp" }.toSet()
                )
                .apply()
            return Outcome(installed, already, failed, newFailure, baseGames)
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
