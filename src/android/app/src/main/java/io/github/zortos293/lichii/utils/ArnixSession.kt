// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.app.Activity
import android.content.Context
import io.github.zortos293.lichii.NativeLibrary
import io.github.zortos293.lichii.R
import io.github.zortos293.lichii.model.Game
import java.lang.ref.WeakReference
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

/** Arnix: everything that happens around one game's native run, on the emulation thread. */
object ArnixSession {
    /** The screen the game shows on; the session outlives it when Android recreates it. */
    @Volatile
    private var screen = WeakReference<Activity>(null)

    /** From before Arnix gets a game ready until the game stopped */
    @Volatile
    var gameActive = false
        private set

    private val _status = MutableStateFlow(0)

    /** What the loading screen says Arnix is doing before the game boots; 0 for nothing. */
    val status: StateFlow<Int> get() = _status

    fun showStatus(text: Int) {
        _status.value = text
    }

    fun attach(activity: Activity) {
        screen = WeakReference(activity)
    }

    private fun activity(): Activity? = screen.get()?.takeIf { !it.isFinishing && !it.isDestroyed }

    /** The game that stops goes on as another of its own programs. */
    @Volatile
    private var programChanges = false

    /** Called on the emulation thread, before the native run returns. */
    fun onProgramChanged() {
        programChanges = true
    }

    fun run(context: Context, game: Game, path: String, programIndex: Int, frontend: Boolean) {
        val programId = game.programId
        gameActive = true
        programChanges = false
        ArnixUpdates.gameStarts(context) { showStatus(R.string.arnix_updates_finishing) }
        showStatus(0)
        if (frontend) {
            // Take the newer save from the sync folder before booting and send this phone's save
            // back once the game has stopped.
            ArnixSaveSync.beforeGame(context, activity(), programId)
            ArnixLook.applyColour(
                ArnixLook.colourFor(programId.toULongOrNull()?.let { "%016X".format(it.toLong()) })
            )
            ArnixTuner.start(context, programId)
        }
        try {
            NativeLibrary.run(path, programIndex, frontend)
        } finally {
            gameActive = false
            ArnixUpdates.gameStopped()
            // With another program of the game coming, the session goes on, and the screen waits
            // for this thread to end.
            if (!programChanges) gameOver(context, game)
        }
    }

    private fun gameOver(context: Context, game: Game) {
        ArnixTuner.finish(context, game.programId)
        ArnixLook.applyColour(ArnixLook.Colour())
        // On this phone first: that works without the shared folder.
        ArnixSaveBackup.afterGame(context, game)
        ArnixSaveSync.afterGame(context, activity(), game.programId)
        ArnixSaveBackup.copyOut(context)
    }
}
