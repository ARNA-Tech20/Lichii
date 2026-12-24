// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.widget.Toast
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import io.github.zortos293.lichii.BuildConfig
import io.github.zortos293.lichii.R
import java.net.HttpURLConnection
import java.net.URL
import org.json.JSONArray

/**
 * Arnix: tells the player when a newer Arnix APK is on the project's GitHub releases, on the
 * same Stable or Test channel the PC uses. Downloads go through the browser, which hands the
 * APK to Android's installer.
 */
object ArnixAppUpdate {
    private const val PREFS = "arnix_app_update"
    private const val KEY_CHANNEL = "channel"
    private const val KEY_LAST = "last_check"
    private const val RELEASES = "https://api.github.com/repos/ARNA-Tech20/Lichii/releases?per_page=30"
    private const val APK = "arnix-android-arm64.apk"

    data class Release(val build: Int, val url: String, val page: String, val stable: Boolean)

    // Test unless the player chose Stable, as on the PC: every build starts on Test, so Stable
    // alone could hide new builds for weeks.
    fun testChannel(context: Context): Boolean =
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getString(KEY_CHANNEL, "test") == "test"

    fun setTestChannel(context: Context, test: Boolean) {
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
            .putString(KEY_CHANNEL, if (test) "test" else "stable").apply()
    }

    /** Checks at most every 12 hours unless report is set; report also says when nothing is new. */
    fun check(activity: Activity, report: Boolean) {
        val prefs = activity.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        val now = System.currentTimeMillis()
        if (!report && now - prefs.getLong(KEY_LAST, 0L) < 12 * 60 * 60 * 1000L) return
        prefs.edit().putLong(KEY_LAST, now).apply()
        val test = testChannel(activity)
        Thread {
            val newest = try {
                latest(test)
            } catch (e: Exception) {
                Log.warning("[ArnixAppUpdate] ${e.message}")
                null
            }
            activity.runOnUiThread {
                if (activity.isFinishing) return@runOnUiThread
                if (newest != null && newest.build > BuildConfig.ARNIX_BUILD) {
                    MaterialAlertDialogBuilder(activity)
                        .setTitle(R.string.arnix_app_update_title)
                        .setMessage(
                            activity.getString(
                                R.string.arnix_app_update_message,
                                newest.build,
                                if (BuildConfig.ARNIX_BUILD > 0) BuildConfig.ARNIX_BUILD.toString() else "?"
                            )
                        )
                        .setPositiveButton(R.string.arnix_app_update_download) { _, _ ->
                            activity.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(newest.url)))
                        }
                        .setNeutralButton(R.string.arnix_app_update_notes) { _, _ ->
                            activity.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(newest.page)))
                        }
                        .setNegativeButton(R.string.arnix_app_update_later, null)
                        .show()
                } else if (report) {
                    Toast.makeText(
                        activity,
                        if (newest == null) R.string.arnix_app_update_none_found
                        else R.string.arnix_app_update_latest,
                        Toast.LENGTH_LONG
                    ).show()
                }
            }
        }.start()
    }

    private fun latest(test: Boolean): Release? {
        val connection = URL(RELEASES).openConnection() as HttpURLConnection
        val body = try {
            connection.connectTimeout = 10_000
            connection.readTimeout = 15_000
            connection.setRequestProperty("Accept", "application/vnd.github+json")
            connection.setRequestProperty("User-Agent", "Arnix-Android")
            if (connection.responseCode != 200) return null
            connection.inputStream.bufferedReader().use { it.readText() }
        } finally {
            connection.disconnect()
        }
        val releases = JSONArray(body)
        var best: Release? = null
        for (i in 0 until releases.length()) {
            val release = releases.getJSONObject(i)
            if (release.optBoolean("draft")) continue
            val stable = !release.optBoolean("prerelease")
            if (!test && !stable) continue
            val build = release.optString("tag_name").removePrefix("build-").toIntOrNull() ?: continue
            val assets = release.optJSONArray("assets") ?: continue
            for (j in 0 until assets.length()) {
                val asset = assets.getJSONObject(j)
                if (asset.optString("name") == APK && (best == null || build > best.build)) {
                    best = Release(
                        build,
                        asset.optString("browser_download_url"),
                        release.optString("html_url"),
                        stable
                    )
                }
            }
        }
        return best
    }
}
