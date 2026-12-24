// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.widget.Toast
import androidx.documentfile.provider.DocumentFile
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import io.github.zortos293.lichii.NativeLibrary
import io.github.zortos293.lichii.R
import java.io.File
import java.text.DateFormat
import java.util.Date
import java.util.concurrent.CountDownLatch

/**
 * Arnix: keeps a game's save the same on this phone and on the PC through the "Arnix Sync"
 * folder in Google Drive, picked with the Android folder picker (no Google account sign-in in
 * the app). The game's part of the folder is copied into a local mirror, the native side decides
 * and changes the mirror and the save, and an upload is copied back with meta.txt written last.
 */
object ArnixSaveSync {
    private const val PREFS = "arnix_save_sync"
    private const val KEY_TREE = "tree_uri"
    private const val FOLDER_NAME = "Arnix Sync"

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
            Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION
        )
        prefs.edit().putString(KEY_TREE, uri.toString()).apply()
    }

    /** Called on the emulation thread before the game boots. */
    fun beforeGame(context: Context, activity: Activity?, programId: String) =
        sync(context, activity, programId, true)

    /** Called on the emulation thread after the game stopped. */
    fun afterGame(context: Context, activity: Activity?, programId: String) =
        sync(context, activity, programId, false)

    private fun sync(context: Context, activity: Activity?, programId: String, starting: Boolean) {
        val tree = treeUri(context) ?: return
        val titleId = programId.toULongOrNull()?.takeIf { it != 0UL } ?: return
        val name = "%016X".format(titleId.toLong())
        try {
            val shared = sharedFolder(context, tree) ?: return
            val mirror = File(context.filesDir, "arnix_sync_mirror")
            val mirrorGame = File(mirror, name)
            mirrorGame.deleteRecursively()
            shared.findFile(name)?.let { copyIn(context, it, mirrorGame) }

            var reply = NativeLibrary.arnixSyncSave(mirror.path, programId, starting, 0).split("|", limit = 4)
            if (reply[0] == "3") {
                // Both saves changed: only the player can choose. Without a screen to ask on, keep
                // both as they are and ask next time.
                val choice = if (activity == null) 0 else askConflict(activity, reply[1], reply[2].toLongOrNull() ?: 0L)
                if (choice == 0) return
                reply = NativeLibrary.arnixSyncSave(mirror.path, programId, starting, choice)
                    .split("|", limit = 4)
            }
            when (reply[0]) {
                "1" -> copyOut(context, mirrorGame, shared, name)
                "2" -> toast(context, context.getString(R.string.arnix_sync_took_newer, reply[1]))
                "-1" -> toast(context, context.getString(R.string.arnix_sync_failed, reply[3]))
            }
        } catch (e: Exception) {
            Log.error("[ArnixSaveSync] ${e.message}")
            toast(context, context.getString(R.string.arnix_sync_failed, e.message ?: ""))
        }
    }

    /** The picked folder itself when it is "Arnix Sync", else an "Arnix Sync" folder inside it. */
    internal fun sharedFolder(context: Context, tree: Uri): DocumentFile? {
        val root = DocumentFile.fromTreeUri(context, tree) ?: return null
        if (root.name == FOLDER_NAME) return root
        return root.findFile(FOLDER_NAME) ?: root.createDirectory(FOLDER_NAME)
    }

    private fun copyIn(context: Context, from: DocumentFile, to: File) {
        if (from.isDirectory) {
            to.mkdirs()
            from.listFiles().forEach { child -> copyIn(context, child, File(to, child.name ?: return@forEach)) }
        } else {
            to.parentFile?.mkdirs()
            context.contentResolver.openInputStream(from.uri)?.use { input ->
                to.outputStream().use { input.copyTo(it) }
            }
        }
    }

    private fun copyOut(context: Context, mirrorGame: File, shared: DocumentFile, name: String) {
        val game = shared.findFile(name) ?: shared.createDirectory(name) ?: return
        // meta.txt goes first and comes back last, so the PC never pairs it with half a save.
        game.findFile("meta.txt")?.delete()
        game.findFile("save")?.delete()
        val save = game.createDirectory("save") ?: return
        copyTree(context, File(mirrorGame, "save"), save)
        val meta = game.createFile("text/plain", "meta.txt") ?: return
        context.contentResolver.openOutputStream(meta.uri, "wt")?.use { out ->
            File(mirrorGame, "meta.txt").inputStream().use { it.copyTo(out) }
        }
        // Some providers append an extension; keep the exact name the PC reads.
        if (meta.name != "meta.txt") meta.renameTo("meta.txt")
    }

    private fun copyTree(context: Context, from: File, to: DocumentFile) {
        from.listFiles()?.forEach { child ->
            if (child.isDirectory) {
                to.createDirectory(child.name)?.let { copyTree(context, child, it) }
            } else {
                val file = to.createFile("application/octet-stream", child.name) ?: return@forEach
                if (file.name != child.name) file.renameTo(child.name)
                context.contentResolver.openOutputStream(file.uri, "wt")?.use { out ->
                    child.inputStream().use { it.copyTo(out) }
                }
            }
        }
    }

    /** Blocks the emulation thread until the user picks: 1 keep this phone's, 2 take theirs. */
    private fun askConflict(activity: Activity, device: String, updated: Long): Int {
        var choice = 0
        val latch = CountDownLatch(1)
        val when_ = DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT)
            .format(Date(updated))
        activity.runOnUiThread {
            MaterialAlertDialogBuilder(activity)
                .setTitle(R.string.arnix_sync_title)
                .setMessage(activity.getString(R.string.arnix_sync_conflict, device, when_))
                .setPositiveButton(R.string.arnix_sync_keep_phone) { _, _ -> choice = 1 }
                .setNegativeButton(activity.getString(R.string.arnix_sync_use_other, device)) { _, _ ->
                    choice = 2
                }
                .setNeutralButton(R.string.arnix_sync_later) { _, _ -> choice = 0 }
                .setOnDismissListener { latch.countDown() }
                .setCancelable(false)
                .show()
        }
        // Android can destroy the screen without dismissing the question.
        latch.await(3, java.util.concurrent.TimeUnit.MINUTES)
        return choice
    }

    private fun toast(context: Context, text: String) =
        context.mainExecutor.execute { Toast.makeText(context, text, Toast.LENGTH_LONG).show() }
}
