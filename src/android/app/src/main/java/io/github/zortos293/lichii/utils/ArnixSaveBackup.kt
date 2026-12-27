// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.content.Context
import android.content.Intent
import android.net.Uri
import io.github.zortos293.lichii.NativeLibrary
import io.github.zortos293.lichii.R
import io.github.zortos293.lichii.model.Game
import java.io.File
import java.io.IOException

/**
 * Arnix: copies a game's saves each time it stops, as on the PC: the newest 10 of each game that
 * differ, on this phone, and in a folder the player picked when they want them to survive a
 * reinstall or a lost phone. The picked folder has the same layout as on the PC:
 * "Arnix Save Backups/<game> [<title id>]/<stamp>/...".
 */
object ArnixSaveBackup {
    private const val PREFS = "arnix_save_backup"
    private const val KEY_OFF = "off"
    private const val KEY_TREE = "tree_uri"

    /** Backups on this phone that the picked folder doesn't have yet */
    private const val KEY_WAITING = "waiting"
    private const val FOLDER_NAME = "Arnix Save Backups"
    private const val KEPT = 10
    private val stampStart = Regex("\\d{8}-\\d{6}.*")
    private val lock = Any()

    private fun prefs(context: Context) =
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    fun isEnabled(context: Context): Boolean = !prefs(context).getBoolean(KEY_OFF, false)

    fun setEnabled(context: Context, enabled: Boolean) =
        prefs(context).edit().putBoolean(KEY_OFF, !enabled).apply()

    fun treeUri(context: Context): Uri? =
        prefs(context).getString(KEY_TREE, null)?.let(Uri::parse)

    fun setTreeUri(context: Context, uri: Uri?) {
        if (uri == null) {
            prefs(context).edit().remove(KEY_TREE).remove(KEY_WAITING).apply()
            return
        }
        context.contentResolver.takePersistableUriPermission(
            uri,
            Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION
        )
        prefs(context).edit().putString(KEY_TREE, uri.toString()).apply()
    }

    private fun waiting(context: Context): Set<String> =
        prefs(context).getStringSet(KEY_WAITING, emptySet())!!

    private fun setWaiting(context: Context, paths: Set<String>) =
        prefs(context).edit().putStringSet(KEY_WAITING, paths).apply()

    /** Called off the main thread once the game stopped; its saves are closed then. */
    fun afterGame(context: Context, game: Game) {
        if (isEnabled(context)) backUp(context, game)
    }

    private fun backUp(context: Context, game: Game) {
        if (game.programId.toULongOrNull().let { it == null || it == 0UL }) return
        val path = NativeLibrary.arnixBackUpSaves(game.programId, game.title)
        if (path.startsWith("!")) {
            ArnixSaveSync.toast(context, context.getString(R.string.arnix_backup_failed, path.drop(1)))
        } else if (path.isNotEmpty() && treeUri(context) != null) {
            synchronized(lock) { setWaiting(context, waiting(context) + path) }
        }
    }

    /** Backs up every game now and copies the newest backup of each to the folder just picked. */
    fun backUpAll(context: Context, games: List<Game>): Boolean {
        games.forEach { backUp(context, it) }
        val newest = root().listFiles().orEmpty()
            .mapNotNull { game -> game.listFiles().orEmpty().filter { it.isDirectory }.maxByOrNull { it.name } }
            .map { it.path }
        synchronized(lock) { setWaiting(context, waiting(context) + newest) }
        return copyOut(context)
    }

    /** Copies what the picked folder lacks; what fails waits for the next time. */
    fun copyOut(context: Context): Boolean = synchronized(lock) {
        val tree = treeUri(context) ?: return@synchronized true
        val left = waiting(context).toMutableSet()
        if (left.isEmpty()) return@synchronized true
        try {
            val shared = sharedFolder(context, tree)
            for (path in left.sorted()) {
                val snapshot = File(path)
                if (snapshot.isDirectory) {
                    val game = shared.folderOrNew(snapshot.parentFile!!.name)
                    // A name without a stamp in front: a copy that stops halfway is no backup.
                    val part = "part-" + snapshot.name
                    game.delete(part)
                    game.folderOrNew(part).copyFrom(snapshot)
                    try {
                        game.rename(part, snapshot.name)
                    } catch (e: Exception) {
                        game.folderOrNew(snapshot.name).copyFrom(snapshot)
                        game.delete(part)
                    }
                    game.list().filter { it.isFolder && stampStart.matches(it.name) }
                        .sortedByDescending { it.name }.drop(KEPT).forEach { game.delete(it.name) }
                }
                left -= path
                setWaiting(context, left)
            }
            true
        } catch (e: Exception) {
            Log.error("[ArnixSaveBackup] ${e.message}")
            ArnixSaveSync.toast(
                context,
                context.getString(
                    R.string.arnix_backup_not_copied,
                    ArnixSaveSync.explain(context, e.message ?: "")
                )
            )
            false
        }
    }

    private fun root() = File(NativeLibrary.arnixBackupFolder())

    /** The picked folder itself when it is "Arnix Save Backups", else such a folder inside it. */
    private fun sharedFolder(context: Context, tree: Uri): ArnixFolder {
        val folder = ArnixFolder.of(context, tree)
        return if (folder.name == FOLDER_NAME) folder else folder.folderOrNew(FOLDER_NAME)
    }

    /** "<game> [<title id>]", or only the title id, as the backups' folders are named */
    private fun titleIdOf(folder: String): String? =
        folder.removeSuffix("]").takeLast(16).uppercase()
            .takeIf { id -> id.length == 16 && id.all { it.isDigit() || it in 'A'..'F' } }

    /**
     * The backups in the picked folder that this phone doesn't have, as after a reinstall. Their
     * path is empty until [fetch]. Reads the folder: call it off the main thread.
     */
    fun onlyInFolder(context: Context): List<ArnixSaveSync.Backup> {
        val tree = treeUri(context) ?: return emptyList()
        val shared = sharedFolder(context, tree)
        return shared.list().filter { it.isFolder }.flatMap { entry ->
            val id = titleIdOf(entry.name) ?: return@flatMap emptyList()
            val here = File(root(), entry.name).list().orEmpty().toSet()
            shared.folder(entry.name)?.list().orEmpty()
                .filter { it.isFolder && stampStart.matches(it.name) && it.name !in here }
                .map { ArnixSaveSync.Backup(id, it.name, "") }
        }
    }

    /** Brings a backup from the picked folder to this phone and returns its path there. */
    fun fetch(context: Context, backup: ArnixSaveSync.Backup): String {
        val tree = treeUri(context) ?: throw IOException("the shared folder can't be opened")
        val shared = sharedFolder(context, tree)
        for (entry in shared.list()) {
            if (!entry.isFolder || titleIdOf(entry.name) != backup.titleIdHex) continue
            val snapshot = shared.folder(entry.name)?.folder(backup.stamp) ?: continue
            val target = File(File(root(), entry.name), backup.stamp)
            val part = File(target.parentFile, "part")
            part.deleteRecursively()
            snapshot.copyTo(part)
            if (!part.renameTo(target)) throw IOException("no room on this device")
            return target.path
        }
        throw IOException("the backup is gone")
    }
}
