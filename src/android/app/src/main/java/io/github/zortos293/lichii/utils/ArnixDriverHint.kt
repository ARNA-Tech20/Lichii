// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.utils

import android.content.Context
import androidx.navigation.NavController
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import io.github.zortos293.lichii.HomeNavigationDirections
import io.github.zortos293.lichii.R
import io.github.zortos293.lichii.features.settings.ui.SettingsSubscreen

/**
 * Arnix: once, on phones with an Adreno GPU and the system driver, suggest a Turnip driver.
 * The driver list (Settings > GPU driver manager > Download) already marks the build that
 * suits this Adreno model; this only brings the player there.
 */
object ArnixDriverHint {
    private const val PREFS = "arnix_driver_hint"
    private const val KEY_SHOWN = "shown"

    fun maybeShow(context: Context, navController: NavController) {
        val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        if (prefs.getBoolean(KEY_SHOWN, false)) return
        val adreno = try {
            GpuDriverHelper.isAdrenoGpu()
        } catch (e: Throwable) {
            false
        }
        if (!adreno) return
        // A custom driver is already in use.
        if (GpuDriverHelper.customDriverSettingData.name != null) {
            prefs.edit().putBoolean(KEY_SHOWN, true).apply()
            return
        }
        val model = try {
            GpuDriverHelper.hookLibPath?.let { GpuDriverHelper.getGpuModel(hookLibPath = it) }
        } catch (e: Throwable) {
            null
        } ?: "Adreno"
        prefs.edit().putBoolean(KEY_SHOWN, true).apply()
        MaterialAlertDialogBuilder(context)
            .setTitle(R.string.arnix_driver_hint_title)
            .setMessage(context.getString(R.string.arnix_driver_hint_message, model))
            .setPositiveButton(R.string.arnix_driver_hint_open) { _, _ ->
                navController.navigate(
                    HomeNavigationDirections.actionGlobalSettingsSubscreenActivity(
                        SettingsSubscreen.DRIVER_FETCHER,
                        null
                    )
                )
            }
            .setNegativeButton(R.string.arnix_app_update_later, null)
            .show()
    }
}
