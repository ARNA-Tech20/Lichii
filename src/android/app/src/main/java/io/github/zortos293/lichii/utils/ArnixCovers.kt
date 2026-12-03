// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.content.Context
import io.github.zortos293.lichii.LichiiApplication
import io.github.zortos293.lichii.model.Game
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import org.json.JSONObject

/**
 * Arnix: covers from SteamGridDB (with the player's free API key) for games whose file has no
 * picture, as on the PC. A downloaded cover is kept, so each game is looked up once.
 */
object ArnixCovers {
    private const val PREFS = "arnix_covers"
    private const val KEY_API = "steamgriddb_key"
    private const val KEY_DECLINED = "declined"
    private const val API = "https://www.steamgriddb.com/api/v2"
    private val attempted = java.util.Collections.synchronizedSet(mutableSetOf<String>())

    private fun prefs() =
        LichiiApplication.appContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    fun apiKey(): String = prefs().getString(KEY_API, "") ?: ""

    fun setApiKey(key: String, share: Boolean = true) {
        if (key.trim() == apiKey()) return
        prefs().edit().putString(KEY_API, key.trim()).apply()
        attempted.clear()
        if (share) ArnixSharedSettings.markChanged()
    }

    fun declined(): Boolean = prefs().getBoolean(KEY_DECLINED, false)

    fun setDeclined() = prefs().edit().putBoolean(KEY_DECLINED, true).apply()

    private fun coverFile(game: Game): File =
        File(LichiiApplication.appContext.filesDir, "arnix_covers/${game.programIdHex}.img")

    /** A saved or freshly downloaded cover, or null. Blocks on the network: call off the main thread. */
    fun cover(game: Game): ByteArray? {
        if (game.programId.isEmpty() || game.programId == "0") return null
        val file = coverFile(game)
        if (file.isFile && file.length() > 0) return file.readBytes()
        val key = apiKey()
        if (key.isEmpty() || game.title.isBlank() || !attempted.add(game.programId)) return null
        return try {
            val search = get("/search/autocomplete/" + URLEncoder.encode(game.title, "UTF-8").replace("+", "%20"), key)
                ?: return null
            val results = JSONObject(search).optJSONArray("data") ?: return null
            if (results.length() == 0) return null
            val id = results.getJSONObject(0).getLong("id")
            val grids = get("/grids/game/$id?dimensions=512x512,1024x1024&types=static", key)
                ?.let { JSONObject(it).optJSONArray("data") }
            val icons = if (grids == null || grids.length() == 0) {
                get("/icons/game/$id", key)?.let { JSONObject(it).optJSONArray("data") }
            } else {
                grids
            }
            if (icons == null || icons.length() == 0) return null
            val bytes = download(icons.getJSONObject(0).getString("url")) ?: return null
            file.parentFile?.mkdirs()
            file.writeBytes(bytes)
            bytes
        } catch (e: Exception) {
            Log.warning("[ArnixCovers] ${game.title}: ${e.message}")
            null
        }
    }

    private fun get(path: String, key: String): String? {
        val connection = URL(API + path).openConnection() as HttpURLConnection
        return try {
            connection.connectTimeout = 10_000
            connection.readTimeout = 15_000
            connection.setRequestProperty("Authorization", "Bearer $key")
            if (connection.responseCode != 200) null
            else connection.inputStream.bufferedReader().use { it.readText() }
        } finally {
            connection.disconnect()
        }
    }

    private fun download(url: String): ByteArray? {
        if (!url.startsWith("https://")) return null
        val connection = URL(url).openConnection() as HttpURLConnection
        return try {
            connection.connectTimeout = 10_000
            connection.readTimeout = 30_000
            if (connection.responseCode != 200) null
            else connection.inputStream.use { it.readBytes() }
        } finally {
            connection.disconnect()
        }
    }
}
