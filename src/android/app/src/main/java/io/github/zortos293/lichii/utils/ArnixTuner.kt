// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.content.Context
import android.widget.Toast
import io.github.zortos293.lichii.NativeLibrary
import io.github.zortos293.lichii.R

/**
 * Arnix tuner: each session's FPS sets the game's resolution for the next one (lower when it
 * keeps running under its 30/60 target, back up to the player's own choice with room to spare).
 * The lower resolution lives only in the running session and is never written to the game's
 * settings. Same logic as the PC (frontend_common/game_tuner).
 */
object ArnixTuner {
    private const val PREFS = "arnix_tuner"
    private const val ENABLED = "enabled"

    fun isEnabled(context: Context): Boolean =
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getBoolean(ENABLED, true)

    fun setEnabled(context: Context, enabled: Boolean) {
        val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
        if (!enabled) {
            prefs.clear() // Forget what was learnt
        }
        prefs.putBoolean(ENABLED, enabled).apply()
    }

    /** Before NativeLibrary.run. */
    fun start(context: Context?, programId: String) {
        if (context == null || !isEnabled(context) || programId.isEmpty() || programId == "0") {
            NativeLibrary.arnixTunerStart("")
            return
        }
        val state = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            .getString("game_$programId", "") ?: ""
        NativeLibrary.arnixTunerStart(state)
    }

    /** After NativeLibrary.run returns. */
    fun finish(context: Context?, programId: String) {
        val result = NativeLibrary.arnixTunerFinish()
        if (context == null || result.isEmpty() || !isEnabled(context) || programId.isEmpty()) {
            return
        }
        val state = result.substringBefore('|')
        val note = result.substringAfter('|', "")
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
            .putString("game_$programId", state).apply()
        if (note.isNotEmpty()) {
            android.os.Handler(android.os.Looper.getMainLooper()).post {
                Toast.makeText(
                    context.applicationContext,
                    context.getString(R.string.arnix_tuner_note, note),
                    Toast.LENGTH_LONG
                ).show()
            }
        }
    }
}
