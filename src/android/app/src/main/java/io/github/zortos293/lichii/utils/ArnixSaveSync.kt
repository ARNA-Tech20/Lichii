// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.widget.Toast
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import io.github.zortos293.lichii.NativeLibrary
import io.github.zortos293.lichii.R
import java.io.File
import java.text.DateFormat
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.concurrent.CountDownLatch

/**
 * Arnix: keeps a game's save the same on this phone and on the PC through an "Arnix Sync" folder
 * that a cloud or sync app shares, picked with the Android folder picker (no account sign-in in
 * the app). The game's part of the folder is copied into a local mirror, the native side decides
 * and changes the mirror and the save, and an upload is copied back with meta.txt written last.
 * Only when all of that arrived does the native side record the save as synced.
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
            val shared = sharedFolder(context, tree)
            val mirror = File(context.filesDir, "arnix_sync_mirror")
            mirror.deleteRecursively()
            mirror.mkdirs()
            // The game's save for the profile, and the one for the whole console if it has one
            for (folder in listOf(name, "$name-device")) {
                shared.folder(folder)?.copyTo(File(mirror, folder))
            }

            var reply = Reply.of(NativeLibrary.arnixSyncSave(mirror.path, programId, starting, 0))
            if (reply.code == 3) {
                // Both saves changed: only the player can choose. Without a screen to ask on, keep
                // both as they are and ask next time.
                val choice = if (activity == null) 0 else askConflict(activity, reply.device, reply.updated)
                if (choice == 0) return
                reply = Reply.of(NativeLibrary.arnixSyncSave(mirror.path, programId, starting, choice))
            }
            if (reply.uploaded.isNotEmpty()) {
                for (folder in reply.uploaded) {
                    copyOut(File(mirror, folder), shared.folderOrNew(folder))
                }
                NativeLibrary.arnixSyncCommit()
            }
            when (reply.code) {
                2 -> toast(context, context.getString(R.string.arnix_sync_took_newer, reply.device))
                4 -> if (starting) {
                    toast(
                        context,
                        context.getString(R.string.arnix_sync_other_profile, reply.device, reply.message)
                    )
                }
                -1 -> toast(context, context.getString(R.string.arnix_sync_failed, explain(context, reply.message)))
            }
        } catch (e: Exception) {
            Log.error("[ArnixSaveSync] ${e.message}")
            toast(context, context.getString(R.string.arnix_sync_failed, explain(context, e.message ?: "")))
        }
    }

    /** The common reasons in the player's language; others as they are. */
    private fun explain(context: Context, error: String): String = when {
        error.startsWith("the shared save is incomplete") -> R.string.arnix_sync_error_incomplete
        error == "this device's save could not be read" -> R.string.arnix_sync_error_unreadable
        error == "the shared folder can't be opened" -> R.string.arnix_sync_error_folder
        error == "the shared folder takes too long to answer" -> R.string.arnix_sync_error_slow
        else -> null
    }?.let { context.getString(it) } ?: error

    /** What NativeLibrary.arnixSyncSave answers. */
    private class Reply(
        val code: Int,
        val device: String,
        val updated: Long,
        val uploaded: List<String>,
        val message: String
    ) {
        companion object {
            fun of(text: String): Reply {
                val parts = text.split("|", limit = 5)
                return Reply(
                    parts[0].toInt(),
                    parts[1],
                    parts[2].toLongOrNull() ?: 0L,
                    parts[3].split(',').filter { it.isNotEmpty() },
                    parts[4]
                )
            }
        }
    }

    /** The picked folder itself when it is "Arnix Sync", else an "Arnix Sync" folder inside it. */
    internal fun sharedFolder(context: Context, tree: Uri): ArnixFolder {
        val root = ArnixFolder.of(context, tree)
        return if (root.name == FOLDER_NAME) root else root.folderOrNew(FOLDER_NAME)
    }

    private fun copyOut(mirrorGame: File, game: ArnixFolder) {
        // meta.txt goes first and comes back last, so the PC never pairs it with half a save.
        game.delete("meta.txt")
        game.delete("save")
        game.folderOrNew("save").copyFrom(File(mirrorGame, "save"))
        game.write("meta.txt", File(mirrorGame, "meta.txt").readBytes())
    }

    /** A save that Save Sync replaced and kept on this phone. */
    class Backup(val titleIdHex: String, private val stamp: String, val path: String) {
        /** When, and which device's save it was where that is known. */
        fun describe(context: Context): String {
            val parsed = runCatching {
                SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).parse(stamp.take(15))
            }.getOrNull()
            // Older builds named backups after the time in milliseconds.
            val date = parsed ?: stamp.substringBefore('-').toLongOrNull()?.let(::Date) ?: return stamp
            val time = DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(date)
            val note = if (parsed != null) stamp.drop(16) else stamp.substringAfter('-', "")
            return when (note) {
                "" -> time
                "before-restore" -> context.getString(R.string.arnix_restore_before, time)
                else -> context.getString(R.string.arnix_restore_from, time, note)
            }
        }
    }

    /** Every kept save, the newest of a game first. */
    fun backups(): List<Backup> = NativeLibrary.arnixListSaveBackups().mapNotNull { line ->
        val parts = line.split("|", limit = 3)
        if (parts.size == 3) Backup(parts[0], parts[1], parts[2]) else null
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
