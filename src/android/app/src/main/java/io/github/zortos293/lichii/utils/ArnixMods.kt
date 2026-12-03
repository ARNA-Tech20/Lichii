// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.content.Context
import android.net.Uri
import io.github.zortos293.lichii.NativeLibrary
import io.github.zortos293.lichii.R
import java.io.File
import java.util.zip.ZipInputStream

/**
 * Arnix: installs zipped mod and cheat packs (the Atmosphère layout, or emulator zips named with
 * a [title id]) for the games in the library, as Tools > Install Mods does on the PC. Only 60 FPS
 * cheats and mods start switched on.
 */
object ArnixMods {
    private const val MAX_BYTES = 1L shl 30 // 1 GiB unpacked per pack

    /** Runs on the calling (background) thread and returns the summary to show. */
    fun install(context: Context, zips: List<Uri>, programIds: List<String>): String {
        var installed = 0
        var games = 0
        var switchedOn = 0
        val skipped = mutableListOf<String>()
        val ids = programIds.filter { it.isNotEmpty() && it != "0" }.joinToString(",")
        for (zip in zips) {
            val name = FileUtil.getFilename(zip).substringBeforeLast('.')
            val dir = File(context.cacheDir, "arnix_mods/${System.nanoTime()}")
            try {
                if (!unzip(context, zip, dir)) {
                    skipped += context.getString(R.string.arnix_mods_bad_zip, name)
                    continue
                }
                val reply = NativeLibrary.arnixImportMods(dir.path, name, ids).split("\n")
                val counts = reply.first().split("|").map { it.toIntOrNull() ?: 0 }
                if (counts.size == 3) {
                    installed += counts[0]
                    games += counts[1]
                    switchedOn += counts[2]
                    if (counts[0] == 0 && reply.size == 1) {
                        skipped += context.getString(R.string.arnix_mods_no_layout, name)
                    }
                }
                skipped += reply.drop(1).filter { it.isNotBlank() }
            } finally {
                dir.deleteRecursively()
            }
        }
        NativeConfig.saveGlobalConfig()
        var text = context.getString(R.string.arnix_mods_done, installed, games, switchedOn) +
            "\n\n" + context.getString(R.string.arnix_mods_note)
        if (skipped.isNotEmpty()) {
            text += "\n\n" + context.getString(R.string.arnix_mods_skipped) + "\n• " +
                skipped.take(10).joinToString("\n• ")
            if (skipped.size > 10) {
                text += "\n" + context.getString(R.string.arnix_mods_more, skipped.size - 10)
            }
        }
        return text
    }

    private fun unzip(context: Context, zip: Uri, dir: File): Boolean {
        val root = dir.canonicalFile
        var total = 0L
        val input = context.contentResolver.openInputStream(zip) ?: return false
        ZipInputStream(input.buffered()).use { stream ->
            while (true) {
                val entry = stream.nextEntry ?: break
                val target = File(root, entry.name).canonicalFile
                // Entries that climb out of the folder are not unpacked.
                if (!target.path.startsWith(root.path + File.separator)) continue
                if (entry.isDirectory) {
                    target.mkdirs()
                    continue
                }
                target.parentFile?.mkdirs()
                target.outputStream().use { out ->
                    val buffer = ByteArray(64 * 1024)
                    while (true) {
                        val read = stream.read(buffer)
                        if (read < 0) break
                        total += read
                        if (total > MAX_BYTES) return false
                        out.write(buffer, 0, read)
                    }
                }
            }
        }
        return root.exists()
    }
}
