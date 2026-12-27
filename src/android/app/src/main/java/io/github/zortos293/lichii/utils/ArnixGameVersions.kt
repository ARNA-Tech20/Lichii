// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.content.Context
import io.github.zortos293.lichii.NativeLibrary
import io.github.zortos293.lichii.model.Game
import java.io.File
import java.net.HttpURLConnection
import java.net.URL

/**
 * Arnix: tells which games have a newer version, from a public list that is fetched whole once a
 * day, so nobody learns which games the player has. The updates themselves come from the player's
 * own Switch.
 */
object ArnixGameVersions {
    private const val PREFS = "arnix_game_versions"
    private const val KEY_OFF = "off"
    private const val KEY_TOLD = "told"
    private const val KEY_FETCHED = "fetched"
    private const val DAY_MS = 20 * 60 * 60 * 1000L
    private val lock = Any()

    /** Updates count 1, 2, 3...; installed is 0 without one. */
    data class Newer(val game: Game, val installed: Int, val newest: Int, val isNews: Boolean)

    private fun prefs(context: Context) =
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    fun isEnabled(context: Context): Boolean = !prefs(context).getBoolean(KEY_OFF, false)

    fun setEnabled(context: Context, enabled: Boolean) =
        prefs(context).edit().putBoolean(KEY_OFF, !enabled).apply()

    /**
     * The games that have a newer version; null when the list can't be had. Call it off the main
     * thread, once the library was read.
     */
    fun find(context: Context, games: List<Game>, refresh: Boolean): List<Newer>? = synchronized(lock) {
        val file = File(context.cacheDir, "arnix_game_versions.txt")
        val age = System.currentTimeMillis() - prefs(context).getLong(KEY_FETCHED, 0L)
        if (refresh || !file.isFile || age !in 0..DAY_MS) {
            fetch(context, file)
        }
        if (!file.isFile || NativeLibrary.isRunning()) return@synchronized null
        val byId = games.filter { !it.isHomebrew && (it.programId.toULongOrNull() ?: 0UL) != 0UL }
            .associateBy { it.programId }
        val told = prefs(context).getString(KEY_TOLD, "") ?: ""
        val answer = NativeLibrary.arnixNewerVersions(file.path, byId.keys.joinToString(","), told)
        if (answer.isEmpty()) {
            file.delete()
            return@synchronized null
        }
        prefs(context).edit().putString(KEY_TOLD, answer[0]).apply()
        answer.drop(1).mapNotNull { line ->
            val parts = line.split('|')
            val game = byId[parts[0]] ?: return@mapNotNull null
            Newer(game, parts[1].toInt(), parts[2].toInt(), parts[3] == "1")
        }.sortedBy { it.game.title.lowercase() }
    }

    private fun fetch(context: Context, file: File) {
        try {
            val connection = URL(NativeLibrary.arnixVersionListUrl()).openConnection() as HttpURLConnection
            try {
                connection.connectTimeout = 10_000
                connection.readTimeout = 20_000
                connection.setRequestProperty("User-Agent", "Arnix-Android")
                if (connection.responseCode != 200) return
                val part = File(file.path + ".part")
                connection.inputStream.use { input -> part.outputStream().use { input.copyTo(it) } }
                if (part.renameTo(file)) {
                    prefs(context).edit().putLong(KEY_FETCHED, System.currentTimeMillis()).apply()
                }
            } finally {
                connection.disconnect()
            }
        } catch (e: Exception) {
            Log.warning("[ArnixGameVersions] ${e.message}") // Offline: the last list still helps.
        }
    }
}
