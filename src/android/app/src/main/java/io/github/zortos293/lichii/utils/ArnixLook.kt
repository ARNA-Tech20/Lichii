// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.content.Context
import android.view.Gravity
import android.view.WindowManager
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.TextView
import androidx.appcompat.app.AlertDialog
import androidx.core.view.setPadding
import com.google.android.material.button.MaterialButton
import com.google.android.material.button.MaterialButtonToggleGroup
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import io.github.zortos293.lichii.LichiiApplication
import io.github.zortos293.lichii.R
import java.util.Locale

/**
 * Arnix: the same looks (Fast, Balanced, Beautiful, Cartoon) and per game colour as on the PC.
 * Looks apply the bundled Arnix presets; colour runs after any effects and is kept per game in
 * the app's preferences (and in the shared settings when Save Sync is on).
 */
object ArnixLook {
    enum class Look(val preset: String?, val label: Int, val shared: String) {
        Fast(null, R.string.arnix_look_fast, "fast"),
        Balanced("Arnix Clear", R.string.arnix_look_balanced, "balanced"),
        Beautiful("Arnix Vivid", R.string.arnix_look_beautiful, "beautiful"),
        Cartoon("Arnix Cartoon", R.string.arnix_look_cartoon, "cartoon"),
        Custom(null, R.string.arnix_look_custom, "custom")
    }

    data class Colour(
        val brightness: Float = 0f,
        val contrast: Float = 1f,
        val saturation: Float = 1f,
        val gamma: Float = 1f
    ) {
        fun serialize(): String = String.format(
            Locale.ROOT, "%.2f %.2f %.2f %.2f", brightness, contrast, saturation, gamma
        )

        companion object {
            fun parse(text: String?): Colour {
                val parts = text?.trim()?.split(Regex("\\s+"))?.mapNotNull { it.toFloatOrNull() }
                return if (parts != null && parts.size == 4) {
                    Colour(parts[0], parts[1], parts[2], parts[3])
                } else {
                    Colour()
                }
            }
        }
    }

    private const val PREFS = "arnix_look"

    private fun prefs() =
        LichiiApplication.appContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    /** Same key as the PC: "colour" for all games, "colour_<16 hex digits>" for one. */
    private fun key(programIdHex: String?): String {
        val id = programIdHex?.toULongOrNull(16)?.takeIf { it != 0UL } ?: return "colour"
        return "colour_" + "%016X".format(id.toLong())
    }

    fun current(): Look {
        if (!NativePostProcessing.isEnabled() || NativePostProcessing.chain().isEmpty()) {
            return Look.Fast
        }
        if (NativePostProcessing.isPresetModified()) return Look.Custom
        val active = NativePostProcessing.getActivePreset()
        return Look.values().firstOrNull { it.preset != null && it.preset == active } ?: Look.Custom
    }

    /** Call inside EmulationFragment.editPostProcessing so the change is saved. */
    fun apply(look: Look) {
        when (look) {
            Look.Custom -> return
            Look.Fast -> NativePostProcessing.setEnabled(false)
            else -> if (NativePostProcessing.applyPreset(look.preset!!)) {
                NativePostProcessing.setEnabled(true)
            }
        }
    }

    fun colourFor(programIdHex: String?): Colour {
        val ownKey = key(programIdHex)
        val own = if (ownKey == "colour") null else prefs().getString(ownKey, null)
        return Colour.parse(own ?: prefs().getString(key(null), null))
    }

    fun saveColour(programIdHex: String?, colour: Colour) {
        val global = Colour.parse(prefs().getString(key(null), null))
        val editor = prefs().edit()
        if (key(programIdHex) != "colour" && colour.serialize() == global.serialize()) {
            editor.remove(key(programIdHex))
        } else {
            editor.putString(key(programIdHex), colour.serialize())
        }
        editor.apply()
        ArnixSharedSettings.sync()
    }

    fun applyColour(colour: Colour) = NativePostProcessing.setArnixColour(
        colour.brightness, colour.contrast, colour.saturation, colour.gamma
    )

    /** Every saved colour, for the shared settings file. */
    fun allColours(): Map<String, String> =
        prefs().all.filterKeys { it.startsWith("colour") }.mapValues { it.value.toString() }

    fun replaceColours(values: Map<String, String>) {
        val editor = prefs().edit()
        prefs().all.keys.filter { it.startsWith("colour") }.forEach { editor.remove(it) }
        values.forEach { (k, v) -> editor.putString(k, v) }
        editor.apply()
    }

    /** The look picked for a game, "look_<16 hex digits>", with the names the PC knows them by. */
    private fun lookKey(programIdHex: String?): String? =
        key(programIdHex).takeIf { it != "colour" }?.replace("colour_", "look_")

    /** Every look picked for a game, for the shared settings file. */
    fun allLooks(): Map<String, String> =
        prefs().all.filterKeys { it.startsWith("look_") }.mapValues { it.value.toString() }

    /** Looks that the PC or another phone picked. Each game takes its own when it starts. */
    fun replaceLooks(values: Map<String, String>) {
        val editor = prefs().edit()
        prefs().all.keys.filter { it.startsWith("look_") }.forEach { editor.remove(it) }
        values.forEach { (k, v) -> editor.putString(k, v) }
        editor.apply()
    }

    private fun saveLook(programIdHex: String?, look: Look) {
        val key = lookKey(programIdHex) ?: return
        if (look == Look.Custom) return
        prefs().edit().putString(key, look.shared).putString("used_$key", look.shared).apply()
    }

    /**
     * Before a game boots, with its settings loaded: gives it the look that was picked for it on
     * another device. Effects the player chose on this phone since are left alone.
     */
    fun takeShared(programIdHex: String?, edit: (() -> Unit) -> Unit, useGlobal: () -> Unit) {
        val key = lookKey(programIdHex) ?: return
        val picked = prefs().getString(key, null)
        val used = prefs().getString("used_$key", null)
        if (picked == used) return
        if (picked == null) {
            if (current().shared == used) useGlobal()
            prefs().edit().remove("used_$key").apply()
            return
        }
        val look = Look.values().firstOrNull { it != Look.Custom && it.shared == picked } ?: return
        edit { apply(look) }
        prefs().edit().putString("used_$key", picked).apply()
    }

    /** Look & Colour, used from the in-game quick settings. */
    fun showDialog(
        context: Context,
        programIdHex: String?,
        gameTitle: String,
        edit: (() -> Unit) -> Unit,
        restore: (String) -> Unit,
        onClosed: () -> Unit
    ) {
        val initialColour = colourFor(programIdHex)
        val initialEffects = NativePostProcessing.arnixEffects()
        val density = context.resources.displayMetrics.density
        val root = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            setPadding((20 * density).toInt())
        }
        val looks = listOf(Look.Fast, Look.Balanced, Look.Beautiful, Look.Cartoon)
        val group = MaterialButtonToggleGroup(context).apply {
            isSingleSelection = true
            isSelectionRequired = true
        }
        val buttons = looks.map { look ->
            MaterialButton(context, null, com.google.android.material.R.attr.materialButtonOutlinedStyle).apply {
                id = android.view.View.generateViewId()
                text = context.getString(look.label)
                isAllCaps = false
                textSize = 12f
                setPadding(0, paddingTop, 0, paddingBottom)
            }.also {
                group.addView(it, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
            }
        }
        var lookChanged = false
        looks.indexOf(current()).takeIf { it >= 0 }?.let { group.check(buttons[it].id) }
        group.addOnButtonCheckedListener { _, id, checked ->
            if (checked) {
                lookChanged = true
                edit { apply(looks[buttons.indexOfFirst { it.id == id }]) }
            }
        }
        root.addView(group)

        root.addView(TextView(context).apply {
            text = context.getString(R.string.arnix_colour_for, gameTitle)
            setPadding(0, (16 * density).toInt(), 0, (4 * density).toInt())
        })
        // Hundredths: brightness -50..50, contrast 50..150, saturation 0..200, gamma 50..200.
        val ranges = listOf(-50 to 50, 50 to 150, 0 to 200, 50 to 200)
        val names = listOf(
            R.string.arnix_colour_brightness, R.string.arnix_colour_contrast,
            R.string.arnix_colour_saturation, R.string.arnix_colour_gamma
        )
        val start = listOf(
            initialColour.brightness, initialColour.contrast,
            initialColour.saturation, initialColour.gamma
        )
        val bars = mutableListOf<SeekBar>()
        val readColour = {
            val v = bars.mapIndexed { i, bar -> (bar.progress + ranges[i].first) / 100f }
            Colour(v[0], v[1], v[2], v[3])
        }
        for (i in 0 until 4) {
            val label = TextView(context)
            val bar = SeekBar(context).apply {
                max = ranges[i].second - ranges[i].first
                progress = Math.round(start[i] * 100f) - ranges[i].first
            }
            val update = {
                label.text = String.format(
                    Locale.ROOT, "%s  %.2f", context.getString(names[i]),
                    (bar.progress + ranges[i].first) / 100f
                )
            }
            update()
            bar.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(seekBar: SeekBar?, value: Int, fromUser: Boolean) {
                    update()
                    applyColour(readColour())
                }

                override fun onStartTrackingTouch(seekBar: SeekBar?) {}
                override fun onStopTrackingTouch(seekBar: SeekBar?) {}
            })
            bars += bar
            root.addView(label)
            root.addView(bar)
        }

        var saved = false
        val dialog = MaterialAlertDialogBuilder(context)
            .setTitle(R.string.arnix_look_title)
            // A phone held sideways is too low for all of it.
            .setView(ScrollView(context).apply { addView(root) })
            .setPositiveButton(android.R.string.ok) { _, _ ->
                if (lookChanged) saveLook(programIdHex, current())
                saveColour(programIdHex, readColour())
                saved = true
            }
            .setNeutralButton(R.string.arnix_colour_reset, null)
            .setNegativeButton(android.R.string.cancel, null)
            .setOnDismissListener {
                if (!saved) {
                    applyColour(initialColour)
                    if (lookChanged) restore(initialEffects)
                }
                onClosed()
            }
            .show()
        // Resets the sliders without closing, so that Cancel still brings the old colour back.
        dialog.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener {
            val neutral = Colour()
            listOf(neutral.brightness, neutral.contrast, neutral.saturation, neutral.gamma)
                .forEachIndexed { i, value ->
                    bars[i].progress = Math.round(value * 100f) - ranges[i].first
                }
        }
        dialog.window?.apply {
            // The game has to show in its own colours next to the dialog.
            clearFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND)
            val screen = context.resources.displayMetrics
            if (screen.widthPixels > screen.heightPixels) {
                setGravity(Gravity.END or Gravity.CENTER_VERTICAL)
                setLayout((400 * density).toInt(), WindowManager.LayoutParams.WRAP_CONTENT)
            } else {
                setGravity(Gravity.BOTTOM)
            }
        }
    }
}
