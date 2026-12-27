// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.fragments

import android.content.Context
import io.github.zortos293.lichii.utils.ArnixSession
import io.github.zortos293.lichii.utils.ArnixSaveBackup
import io.github.zortos293.lichii.utils.ArnixGameVersions
import io.github.zortos293.lichii.utils.ArnixSharedSettings
import kotlinx.coroutines.withContext
import kotlinx.coroutines.launch
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.CoroutineScope
import io.github.zortos293.lichii.utils.ArnixAppUpdate
import io.github.zortos293.lichii.utils.ArnixMods
import io.github.zortos293.lichii.model.GamesViewModel
import android.net.Uri
import android.text.InputType
import android.widget.FrameLayout
import android.widget.EditText
import io.github.zortos293.lichii.utils.GameIconUtils
import io.github.zortos293.lichii.utils.ArnixCovers
import io.github.zortos293.lichii.utils.ArnixUpdates
import io.github.zortos293.lichii.utils.ArnixTuner
import io.github.zortos293.lichii.utils.ArnixSaveSync
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import androidx.activity.result.contract.ActivityResultContracts
import android.Manifest
import android.content.ActivityNotFoundException
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Bundle
import android.provider.DocumentsContract
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.Toast
import androidx.core.app.ActivityCompat
import androidx.core.app.NotificationCompat
import androidx.core.app.NotificationManagerCompat
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.isVisible
import androidx.core.view.updatePadding
import androidx.core.view.updatePaddingRelative
import androidx.documentfile.provider.DocumentFile
import androidx.fragment.app.Fragment
import androidx.fragment.app.activityViewModels
import androidx.navigation.fragment.findNavController
import androidx.navigation.navOptions
import androidx.recyclerview.widget.ConcatAdapter
import io.github.zortos293.lichii.HomeNavigationDirections
import io.github.zortos293.lichii.NativeLibrary
import io.github.zortos293.lichii.R
import io.github.zortos293.lichii.LichiiApplication
import io.github.zortos293.lichii.adapters.HomeSettingAdapter
import io.github.zortos293.lichii.databinding.FragmentHomeSettingsBinding
import io.github.zortos293.lichii.features.DocumentProvider
import io.github.zortos293.lichii.features.settings.model.Settings
import io.github.zortos293.lichii.features.settings.ui.SettingsActivity
import io.github.zortos293.lichii.features.settings.ui.SettingsSubscreen
import io.github.zortos293.lichii.features.settings.ui.addSettingsDestination
import io.github.zortos293.lichii.features.settings.ui.useSettingsMotion
import io.github.zortos293.lichii.model.DriverViewModel
import io.github.zortos293.lichii.model.HomeSetting
import io.github.zortos293.lichii.model.HomeViewModel
import io.github.zortos293.lichii.ui.main.MainActivity
import io.github.zortos293.lichii.utils.FileUtil
import io.github.zortos293.lichii.utils.GpuDriverHelper
import io.github.zortos293.lichii.utils.Log
import io.github.zortos293.lichii.utils.LosslessScalingHelper

class HomeSettingsFragment : Fragment() {
    private var _binding: FragmentHomeSettingsBinding? = null
    private val binding get() = _binding!!

    private lateinit var mainActivity: MainActivity

    private val homeViewModel: HomeViewModel by activityViewModels()
    private val driverViewModel: DriverViewModel by activityViewModels()
    private val gamesViewModel: GamesViewModel by activityViewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        useSettingsMotion(savedInstanceState != null)
    }

    private val pickModPacks =
        registerForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { uris ->
            if (uris.isEmpty()) return@registerForActivityResult
            val context = requireContext().applicationContext
            val ids = gamesViewModel.games.value.map { it.programId }
            Toast.makeText(requireContext(), R.string.arnix_mods_installing, Toast.LENGTH_SHORT).show()
            CoroutineScope(Dispatchers.IO).launch {
                val summary = ArnixMods.install(context, uris, ids)
                withContext(Dispatchers.Main) {
                    if (!isAdded) return@withContext
                    MaterialAlertDialogBuilder(requireContext())
                        .setTitle(R.string.arnix_mods_title)
                        .setMessage(summary)
                        .setPositiveButton(android.R.string.ok, null)
                        .show()
                }
            }
        }

    private fun showUpdateChannel() {
        val test = ArnixAppUpdate.testChannel(requireContext())
        val choices = arrayOf(getString(R.string.arnix_channel_stable), getString(R.string.arnix_channel_test))
        var chosen = if (test) 1 else 0
        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.arnix_channel_title)
            .setSingleChoiceItems(choices, chosen) { _, which -> chosen = which }
            .setPositiveButton(R.string.arnix_updates_check) { _, _ ->
                ArnixAppUpdate.setTestChannel(requireContext(), chosen == 1)
                ArnixAppUpdate.check(requireActivity(), report = true)
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private val pickUpdatesFolder =
        registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri ->
            if (uri != null) {
                ArnixUpdates.setTreeUri(requireContext(), uri)
                mainActivity.checkArnixUpdates(report = true)
            }
        }

    private fun showTunerSetting() {
        val context = requireContext()
        val enabled = ArnixTuner.isEnabled(context)
        MaterialAlertDialogBuilder(context)
            .setTitle(R.string.arnix_tuner_title)
            .setMessage(R.string.arnix_tuner_description)
            .setPositiveButton(if (enabled) R.string.arnix_tuner_turn_off else R.string.arnix_tuner_turn_on) { _, _ ->
                ArnixTuner.setEnabled(context, !enabled)
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun showUpdatesFolder() {
        val current = ArnixUpdates.treeUri(requireContext())
        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.arnix_updates_title)
            .setMessage(
                if (current == null) {
                    getString(R.string.arnix_updates_help)
                } else {
                    getString(R.string.arnix_updates_current, current.lastPathSegment) +
                        "\n\n" + getString(R.string.arnix_updates_help)
                }
            )
            .setPositiveButton(R.string.arnix_sync_choose) { _, _ -> pickUpdatesFolder.launch(null) }
            .apply {
                if (current != null) {
                    setNeutralButton(R.string.arnix_updates_check) { _, _ ->
                        mainActivity.checkArnixUpdates(report = true)
                    }
                    setNegativeButton(R.string.arnix_sync_turn_off) { _, _ ->
                        ArnixUpdates.setTreeUri(requireContext(), null)
                    }
                }
            }
            .show()
    }

    private fun showCoverSetup() {
        val input = EditText(requireContext()).apply {
            hint = getString(R.string.arnix_covers_key_hint)
            setText(ArnixCovers.apiKey())
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD
        }
        val padding = (20 * resources.displayMetrics.density).toInt()
        val box = FrameLayout(requireContext()).apply {
            setPadding(padding, padding / 2, padding, 0)
            addView(input)
        }
        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.arnix_covers_title)
            .setMessage(R.string.arnix_covers_help)
            .setView(box)
            .setPositiveButton(R.string.arnix_covers_save) { _, _ ->
                ArnixCovers.setApiKey(input.text.toString())
                GameIconUtils.clearCache()
                gamesViewModel.reloadGames(false)
            }
            .setNeutralButton(R.string.arnix_covers_open_site) { _, _ ->
                startActivity(
                    Intent(
                        Intent.ACTION_VIEW,
                        Uri.parse("https://www.steamgriddb.com/profile/preferences/api")
                    )
                )
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    /** A game, then one of its kept saves, then a last question. */
    private fun showRestoreSave() {
        val context = requireContext()
        if (NativeLibrary.isRunning()) {
            Toast.makeText(context, R.string.arnix_restore_running, Toast.LENGTH_LONG).show()
            return
        }
        val here = ArnixSaveSync.backups()
        if (ArnixSaveBackup.treeUri(context) == null) {
            showRestoreFrom(here)
            return
        }
        Toast.makeText(context, R.string.arnix_restore_looking, Toast.LENGTH_SHORT).show()
        CoroutineScope(Dispatchers.IO).launch {
            val elsewhere = try {
                ArnixSaveBackup.onlyInFolder(context.applicationContext)
            } catch (e: Exception) {
                Log.warning("[ArnixSaveBackup] ${e.message}")
                emptyList()
            }
            withContext(Dispatchers.Main) {
                if (isAdded) showRestoreFrom((here + elsewhere).sortedByDescending { it.stamp })
            }
        }
    }

    private fun showRestoreFrom(backups: List<ArnixSaveSync.Backup>) {
        val context = requireContext()
        val byGame = backups.groupBy { it.titleIdHex }
        if (byGame.isEmpty()) {
            MaterialAlertDialogBuilder(context)
                .setTitle(R.string.arnix_restore_title)
                .setMessage(R.string.arnix_restore_none)
                .setPositiveButton(android.R.string.ok, null)
                .show()
            return
        }
        val titles = gamesViewModel.games.value.associate { it.programIdHex.uppercase() to it.title }
        val games = byGame.keys.sortedBy { (titles[it] ?: it).lowercase() }
        MaterialAlertDialogBuilder(context)
            .setTitle(R.string.arnix_restore_title)
            .setItems(games.map { titles[it] ?: it }.toTypedArray()) { _, which ->
                val id = games[which]
                showBackupsOf(titles[id] ?: id, byGame.getValue(id))
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun showBackupsOf(title: String, backups: List<ArnixSaveSync.Backup>) {
        val context = requireContext()
        MaterialAlertDialogBuilder(context)
            .setTitle(title)
            .setItems(backups.map { it.describe(context) }.toTypedArray()) { _, which ->
                val backup = backups[which]
                MaterialAlertDialogBuilder(context)
                    .setTitle(title)
                    .setMessage(getString(R.string.arnix_restore_confirm, backup.describe(context)))
                    .setPositiveButton(R.string.arnix_restore_button) { _, _ ->
                        restore(context.applicationContext, title, backup)
                    }
                    .setNegativeButton(android.R.string.cancel, null)
                    .show()
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun restore(context: Context, title: String, backup: ArnixSaveSync.Backup) {
        CoroutineScope(Dispatchers.IO).launch {
            val error = try {
                val path = backup.path.ifEmpty { ArnixSaveBackup.fetch(context, backup) }
                if (ArnixSession.gameActive) {
                    context.getString(R.string.arnix_restore_running)
                } else {
                    NativeLibrary.arnixRestoreSave(path)
                }
            } catch (e: Exception) {
                e.message ?: e.javaClass.simpleName
            }
            ArnixSaveSync.toast(
                context,
                if (error.isEmpty()) {
                    context.getString(R.string.arnix_restore_done, title)
                } else {
                    context.getString(
                        R.string.arnix_restore_failed,
                        ArnixSaveSync.explain(context, error)
                    )
                }
            )
            // The save that is back is the newest one for the other devices, too.
            if (error.isEmpty()) ArnixSaveSync.sendWaiting(context, report = false)
        }
    }

    private val pickBackupFolder =
        registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri ->
            if (uri != null) {
                val context = requireContext().applicationContext
                val games = gamesViewModel.games.value
                ArnixSaveBackup.setTreeUri(context, uri)
                ArnixSaveBackup.setEnabled(context, true)
                Toast.makeText(context, R.string.arnix_backup_copying, Toast.LENGTH_LONG).show()
                CoroutineScope(Dispatchers.IO).launch {
                    if (ArnixSaveBackup.backUpAll(context, games)) {
                        ArnixSaveSync.toast(context, context.getString(R.string.arnix_backup_copied))
                    }
                }
            }
        }

    private fun showSaveBackup() {
        val context = requireContext()
        val enabled = ArnixSaveBackup.isEnabled(context)
        val folder = ArnixSaveBackup.treeUri(context)
        val state = when {
            !enabled -> getString(R.string.arnix_backup_is_off)
            folder == null -> getString(R.string.arnix_backup_here_only)
            else -> getString(R.string.arnix_backup_also_in, folder.lastPathSegment)
        }
        MaterialAlertDialogBuilder(context)
            .setTitle(R.string.arnix_backup_title)
            .setMessage(state + "\n\n" + getString(R.string.arnix_backup_help))
            .setPositiveButton(R.string.arnix_sync_choose) { _, _ -> pickBackupFolder.launch(null) }
            .setNegativeButton(
                if (enabled) R.string.arnix_sync_turn_off else R.string.arnix_tuner_turn_on
            ) { _, _ -> ArnixSaveBackup.setEnabled(context, !enabled) }
            .apply {
                if (folder != null) {
                    setNeutralButton(R.string.arnix_backup_only_here) { _, _ ->
                        ArnixSaveBackup.setTreeUri(context, null)
                    }
                } else {
                    setNeutralButton(android.R.string.cancel, null)
                }
            }
            .show()
    }

    private fun showGameVersions() {
        val context = requireContext().applicationContext
        val games = gamesViewModel.games.value
        Toast.makeText(context, R.string.arnix_versions_checking, Toast.LENGTH_SHORT).show()
        CoroutineScope(Dispatchers.IO).launch {
            val newer = ArnixGameVersions.find(context, games, refresh = true)
            withContext(Dispatchers.Main) {
                if (!isAdded) return@withContext
                val enabled = ArnixGameVersions.isEnabled(context)
                val text = when {
                    newer == null -> getString(R.string.arnix_versions_no_list)
                    newer.isEmpty() -> getString(R.string.arnix_versions_none)
                    else -> newer.joinToString("\n\n") {
                        it.game.title + "\n" + if (it.installed == 0) {
                            getString(R.string.arnix_versions_no_update, it.newest)
                        } else {
                            getString(R.string.arnix_versions_update, it.installed, it.newest)
                        }
                    } + "\n\n" + getString(R.string.arnix_versions_help)
                }
                MaterialAlertDialogBuilder(requireContext())
                    .setTitle(R.string.arnix_versions_title)
                    .setMessage(text)
                    .setPositiveButton(android.R.string.ok, null)
                    .setNeutralButton(R.string.arnix_updates_title) { _, _ -> showUpdatesFolder() }
                    .setNegativeButton(
                        if (enabled) R.string.arnix_versions_stop else R.string.arnix_versions_tell
                    ) { _, _ -> ArnixGameVersions.setEnabled(context, !enabled) }
                    .show()
            }
        }
    }

    private val pickSyncFolder =
        registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri ->
            if (uri != null) {
                ArnixSaveSync.setTreeUri(requireContext(), uri)
                NativeLibrary.arnixSyncUseProfile()
                Toast.makeText(requireContext(), R.string.arnix_sync_on, Toast.LENGTH_LONG).show()
                val context = requireContext().applicationContext
                ArnixSharedSettings.sync()
            }
        }

    override fun onCreateView(
        inflater: LayoutInflater,
        container: ViewGroup?,
        savedInstanceState: Bundle?
    ): View {
        _binding = FragmentHomeSettingsBinding.inflate(layoutInflater)
        return binding.root
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        homeViewModel.setStatusBarShadeVisibility(visible = false)
        mainActivity = requireActivity() as MainActivity
        binding.backButton.setOnClickListener { findNavController().popBackStack() }
        binding.searchSettings.setOnClickListener { SettingsActivity.openSearch(requireContext()) }

        val tablet = resources.getBoolean(R.bool.panorama_settings_tablet)
        binding.searchLabel.isVisible = tablet
        binding.homeSidebar.isVisible = tablet
        val emulation = listOf(
            HomeSetting(
                R.string.preferences_graphics,
                R.string.panorama_settings_graphics_summary,
                R.drawable.panorama_settings_monitor,
                { openSettings(Settings.MenuTag.SECTION_RENDERER) }
            ),
            HomeSetting(
                R.string.preferences_system,
                R.string.preferences_system_description,
                R.drawable.panorama_settings_cpu,
                { openSettings(Settings.MenuTag.SECTION_SYSTEM) }
            ),
            HomeSetting(
                R.string.preferences_audio,
                R.string.preferences_audio_description,
                R.drawable.panorama_settings_audio,
                { openSettings(Settings.MenuTag.SECTION_AUDIO) }
            ),
            HomeSetting(
                R.string.gpu_driver_manager,
                R.string.install_gpu_driver_description,
                R.drawable.panorama_settings_gpu,
                { openManager(SettingsSubscreen.DRIVER_MANAGER) },
                details = driverViewModel.selectedDriverTitle
            )
        )
        val app = listOf(
            HomeSetting(
                R.string.preferences_controls,
                R.string.preferences_controls_description,
                R.drawable.panorama_settings_controls,
                { openSettings(Settings.MenuTag.SECTION_INPUT) }
            ),
            HomeSetting(
                R.string.panorama_settings_appearance,
                R.string.app_settings_description,
                R.drawable.panorama_settings_palette,
                { openSettings(Settings.MenuTag.SECTION_APP_SETTINGS) }
            ),
            HomeSetting(
                R.string.profile_manager,
                R.string.profile_manager_description,
                R.drawable.panorama_settings_profile,
                { openManager(SettingsSubscreen.PROFILE_MANAGER) }
            ),
            HomeSetting(
                R.string.game_folders,
                R.string.select_games_folder_description,
                R.drawable.panorama_settings_folder,
                { openManager(SettingsSubscreen.GAME_FOLDERS) }
            )
        )
        val data = HomeSetting(
            R.string.panorama_settings_manage_data,
            R.string.manage_lichii_data_description,
            R.drawable.panorama_settings_storage,
            { openManager(SettingsSubscreen.INSTALLABLE) }
        )
        val about = HomeSetting(
            R.string.about,
            R.string.about_description,
            R.drawable.ic_info_outline,
            { openManager(SettingsSubscreen.ABOUT) }
        )
        val arnix = buildList {
            add(
                HomeSetting(
                    R.string.arnix_updates_title,
                    R.string.arnix_updates_description,
                    R.drawable.ic_folder_open,
                    { showUpdatesFolder() }
                )
            )
            add(
                HomeSetting(
                    R.string.arnix_versions_title,
                    R.string.arnix_versions_description,
                    R.drawable.ic_new_label,
                    { showGameVersions() }
                )
            )
            add(
                HomeSetting(
                    R.string.arnix_mods_title,
                    R.string.arnix_mods_description,
                    R.drawable.ic_folder_open,
                    { pickModPacks.launch(arrayOf("application/zip", "application/x-zip-compressed")) }
                )
            )
            add(
                HomeSetting(
                    R.string.arnix_tuner_title,
                    R.string.arnix_tuner_description,
                    R.drawable.ic_frames,
                    { showTunerSetting() }
                )
            )
            add(
                HomeSetting(
                    R.string.arnix_channel_title,
                    R.string.arnix_channel_description,
                    R.drawable.ic_system_update_alt,
                    { showUpdateChannel() }
                )
            )
            add(
                HomeSetting(
                    R.string.arnix_covers_title,
                    R.string.arnix_covers_description,
                    R.drawable.ic_palette,
                    { showCoverSetup() }
                )
            )
            add(
                HomeSetting(
                    R.string.arnix_sync_title,
                    R.string.arnix_sync_description,
                    R.drawable.ic_save,
                    {
                        val current = ArnixSaveSync.treeUri(requireContext())
                        MaterialAlertDialogBuilder(requireContext())
                            .setTitle(R.string.arnix_sync_title)
                            .setMessage(
                                if (current == null) {
                                    getString(R.string.arnix_sync_help)
                                } else {
                                    getString(R.string.arnix_sync_current, current.lastPathSegment) +
                                        "\n\n" + getString(R.string.arnix_sync_help)
                                }
                            )
                            .setPositiveButton(R.string.arnix_sync_choose) { _, _ ->
                                pickSyncFolder.launch(null)
                            }
                            .apply {
                                if (current != null) {
                                    setNegativeButton(R.string.arnix_sync_turn_off) { _, _ ->
                                        ArnixSaveSync.setTreeUri(requireContext(), null)
                                    }
                                }
                            }
                            .apply {
                                if (current != null) {
                                    val context = requireContext().applicationContext
                                    setNeutralButton(R.string.arnix_sync_now) { _, _ ->
                                        ArnixSharedSettings.sync()
                                        CoroutineScope(Dispatchers.IO).launch {
                                            ArnixSaveSync.sendWaiting(context, report = true)
                                        }
                                    }
                                } else {
                                    setNeutralButton(android.R.string.cancel, null)
                                }
                            }
                            .show()
                    }
                )
            )
            add(
                HomeSetting(
                    R.string.arnix_backup_title,
                    R.string.arnix_backup_description,
                    R.drawable.ic_save,
                    { showSaveBackup() }
                )
            )
            add(
                HomeSetting(
                    R.string.arnix_restore_title,
                    R.string.arnix_restore_description,
                    R.drawable.ic_restore,
                    { showRestoreSave() }
                )
            )
        }
        val tools = buildList {
            add(
                HomeSetting(
                    R.string.stats_overlay_options,
                    R.string.stats_overlay_options_description,
                    R.drawable.ic_frames,
                    { openSettings(Settings.MenuTag.SECTION_PERFORMANCE_STATS) }
                )
            )
            add(
                HomeSetting(
                    R.string.post_processing,
                    R.string.post_processing_description,
                    R.drawable.panorama_settings_layers,
                    { openSettings(Settings.MenuTag.SECTION_POST_PROCESSING) }
                )
            )
            add(
                HomeSetting(
                    R.string.advanced_settings,
                    R.string.settings_description,
                    R.drawable.ic_settings,
                    { openSettings(Settings.MenuTag.SECTION_ROOT) }
                )
            )
            if (GpuDriverHelper.isAdrenoGpu()) {
                add(
                    HomeSetting(
                        R.string.freedreno_settings_title,
                        R.string.gpu_driver_settings,
                        R.drawable.ic_graphics,
                        { openManager(SettingsSubscreen.FREEDRENO_SETTINGS) }
                    )
                )
            }
            add(
                HomeSetting(
                    R.string.lossless_scaling,
                    R.string.lossless_scaling_description,
                    R.drawable.ic_duck,
                    { openManager(SettingsSubscreen.LOSSLESS_MANAGER) },
                    details = LosslessScalingHelper.statusText
                )
            )
            add(
                HomeSetting(
                    R.string.multiplayer,
                    R.string.multiplayer_description,
                    R.drawable.ic_two_users,
                    {
                        mainActivity.displayMultiplayerDialog()
                    }
                )
            )
            add(
                HomeSetting(
                    R.string.applets,
                    R.string.applets_description,
                    R.drawable.ic_applet,
                    { openManager(SettingsSubscreen.APPLET_LAUNCHER) },
                    { NativeLibrary.isFirmwareAvailable() },
                    R.string.applets_error_firmware,
                    R.string.applets_error_description
                )
            )
            add(
                HomeSetting(
                    R.string.verify_installed_content,
                    R.string.verify_installed_content_description,
                    R.drawable.ic_check_circle,
                    {
                        ProgressDialogFragment.newInstance(
                            requireActivity(),
                            titleId = R.string.verifying,
                            cancellable = true
                        ) { progressCallback, _ ->
                            val result = NativeLibrary.verifyInstalledContents(progressCallback)
                            return@newInstance if (progressCallback.invoke(100, 100)) {
                                // Invoke the progress callback to check if the process was cancelled
                                MessageDialogFragment.newInstance(
                                    titleId = R.string.verify_no_result,
                                    descriptionId = R.string.verify_no_result_description
                                )
                            } else if (result.isEmpty()) {
                                MessageDialogFragment.newInstance(
                                    titleId = R.string.verify_success,
                                    descriptionId = R.string.operation_completed_successfully
                                )
                            } else {
                                val failedNames = result.joinToString("\n")
                                val errorMessage = LichiiApplication.appContext.getString(
                                    R.string.verification_failed_for,
                                    failedNames
                                )
                                MessageDialogFragment.newInstance(
                                    titleId = R.string.verify_failure,
                                    descriptionString = errorMessage
                                )
                            }
                        }.show(parentFragmentManager, ProgressDialogFragment.TAG)
                    }
                )
            )
            add(
                HomeSetting(
                    R.string.share_log,
                    R.string.share_log_description,
                    R.drawable.ic_log,
                    { shareLog() }
                )
            )
            add(
                HomeSetting(
                    R.string.share_gpu_log,
                    R.string.share_gpu_log_description,
                    R.drawable.ic_log,
                    { shareGpuLog() }
                )
            )
            add(
                HomeSetting(
                    R.string.open_user_folder,
                    R.string.open_user_folder_description,
                    R.drawable.panorama_settings_folder,
                    { openFileManager() }
                )
            )
            add(
                HomeSetting(
                    R.string.system_information,
                    R.string.system_information_description,
                    R.drawable.ic_system,
                    {
                        SystemInfoDialogFragment.newInstance()
                            .show(parentFragmentManager, SystemInfoDialogFragment.TAG)
                    }
                )
            )
            if (!tablet) add(about)
        }

        val groups = ConcatAdapter()
        fun group(heading: Int, items: List<HomeSetting>) {
            groups.addAdapter(HomeSettingAdapter(mainActivity, viewLifecycleOwner, items, heading))
        }

        group(R.string.panorama_settings_emulation, emulation)
        if (tablet) {
            binding.homeDestinations.addSettingsDestination(
                R.string.panorama_settings_emulation,
                R.drawable.panorama_settings_controls,
                selected = true
            ) { binding.homeSettingsList.scrollToPosition(0) }
            for (item in app + data + about) {
                binding.homeDestinations.addSettingsDestination(item.titleId, item.iconId, onClick = item.onClick)
            }
            binding.homeSettingsList.updatePaddingRelative(
                start = resources.getDimensionPixelSize(R.dimen.panorama_settings_gap)
            )
        } else {
            group(R.string.panorama_settings_app, app)
            group(R.string.panorama_settings_management, listOf(data))
        }
        group(R.string.arnix_settings_group, arnix)
        group(R.string.panorama_settings_tools, tools)
        binding.homeSettingsList.adapter = groups
        setInsets()
    }

    private fun openSettings(tag: Settings.MenuTag) {
        val action = HomeNavigationDirections.actionGlobalSettingsActivity(null, tag)
        findNavController().navigate(action, navOptions { launchSingleTop = true })
    }

    private fun openManager(destination: SettingsSubscreen) {
        val action = HomeNavigationDirections.actionGlobalSettingsSubscreenActivity(destination, null)
        findNavController().navigate(action, navOptions { launchSingleTop = true })
    }

    override fun onResume() {
        super.onResume()
        driverViewModel.updateDriverNameForGame(null)
        LosslessScalingHelper.refreshStatus()
    }

    override fun onDestroyView() {
        super.onDestroyView()
        _binding = null
    }

    private fun openFileManager() {
        // First, try to open the user data folder directly
        try {
            startActivity(getFileManagerIntentOnDocumentProvider(Intent.ACTION_VIEW))
            return
        } catch (_: ActivityNotFoundException) {
        }

        try {
            startActivity(getFileManagerIntentOnDocumentProvider("android.provider.action.BROWSE"))
            return
        } catch (_: ActivityNotFoundException) {
        }

        // Just try to open the file manager, try the package name used on "normal" phones
        try {
            startActivity(getFileManagerIntent("com.google.android.documentsui"))
            showNoLinkNotification()
            return
        } catch (_: ActivityNotFoundException) {
        }

        try {
            // Next, try the AOSP package name
            startActivity(getFileManagerIntent("com.android.documentsui"))
            showNoLinkNotification()
            return
        } catch (_: ActivityNotFoundException) {
        }

        Toast.makeText(
            requireContext(),
            resources.getString(R.string.no_file_manager),
            Toast.LENGTH_LONG
        ).show()
    }

    private fun getFileManagerIntent(packageName: String): Intent {
        // Fragile, but some phones don't expose the system file manager in any better way
        val intent = Intent(Intent.ACTION_MAIN)
        intent.setClassName(packageName, "com.android.documentsui.files.FilesActivity")
        intent.flags = Intent.FLAG_ACTIVITY_NEW_TASK
        return intent
    }

    private fun getFileManagerIntentOnDocumentProvider(action: String): Intent {
        val authority = "${requireContext().packageName}.user"
        val intent = Intent(action)
        intent.addCategory(Intent.CATEGORY_DEFAULT)
        intent.data = DocumentsContract.buildRootUri(authority, DocumentProvider.ROOT_ID)
        intent.addFlags(
            Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION or
                Intent.FLAG_GRANT_PREFIX_URI_PERMISSION or
                Intent.FLAG_GRANT_WRITE_URI_PERMISSION
        )
        return intent
    }

    private fun showNoLinkNotification() {
        val builder = NotificationCompat.Builder(
            requireContext(),
            getString(R.string.notice_notification_channel_id)
        )
            .setSmallIcon(R.drawable.ic_stat_notification_logo)
            .setContentTitle(getString(R.string.notification_no_directory_link))
            .setContentText(getString(R.string.notification_no_directory_link_description))
            .setPriority(NotificationCompat.PRIORITY_HIGH)
            .setAutoCancel(true)
        // TODO: Make the click action for this notification lead to a help article

        with(NotificationManagerCompat.from(requireContext())) {
            if (ActivityCompat.checkSelfPermission(
                    requireContext(),
                    Manifest.permission.POST_NOTIFICATIONS
                ) != PackageManager.PERMISSION_GRANTED
            ) {
                Toast.makeText(
                    requireContext(),
                    resources.getString(R.string.notification_permission_not_granted),
                    Toast.LENGTH_LONG
                ).show()
                return
            }
            notify(0, builder.build())
        }
    }

    // Share the current log if we just returned from a game but share the old log
    // if we just started the app and the old log exists.
    private fun shareLog() {
        val currentLog = DocumentFile.fromSingleUri(
            mainActivity,
            DocumentsContract.buildDocumentUri(
                DocumentProvider.AUTHORITY,
                "${DocumentProvider.ROOT_ID}/log/eden_log.txt"
            )
        )!!
        val oldLog = DocumentFile.fromSingleUri(
            mainActivity,
            DocumentsContract.buildDocumentUri(
                DocumentProvider.AUTHORITY,
                "${DocumentProvider.ROOT_ID}/log/eden_log.txt.old.txt"
            )
        )!!

        val intent = Intent(Intent.ACTION_SEND)
            .setDataAndType(currentLog.uri, FileUtil.TEXT_PLAIN)
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        if (!Log.gameLaunched && oldLog.exists()) {
            intent.putExtra(Intent.EXTRA_STREAM, oldLog.uri)
            startActivity(Intent.createChooser(intent, getText(R.string.share_log)))
        } else if (currentLog.exists()) {
            intent.putExtra(Intent.EXTRA_STREAM, currentLog.uri)
            startActivity(Intent.createChooser(intent, getText(R.string.share_log)))
        } else {
            Toast.makeText(
                requireContext(),
                getText(R.string.share_log_missing),
                Toast.LENGTH_SHORT
            ).show()
        }
    }

    private fun shareGpuLog() {
        val currentLog = DocumentFile.fromSingleUri(
            mainActivity,
            DocumentsContract.buildDocumentUri(
                DocumentProvider.AUTHORITY,
                "${DocumentProvider.ROOT_ID}/log/eden_gpu.log"
            )
        )!!
        val oldLog = DocumentFile.fromSingleUri(
            mainActivity,
            DocumentsContract.buildDocumentUri(
                DocumentProvider.AUTHORITY,
                "${DocumentProvider.ROOT_ID}/log/eden_gpu.log.old.txt"
            )
        )!!

        val intent = Intent(Intent.ACTION_SEND)
            .setDataAndType(currentLog.uri, FileUtil.TEXT_PLAIN)
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        if (!Log.gameLaunched && oldLog.exists()) {
            intent.putExtra(Intent.EXTRA_STREAM, oldLog.uri)
            startActivity(Intent.createChooser(intent, getText(R.string.share_gpu_log)))
        } else if (currentLog.exists()) {
            intent.putExtra(Intent.EXTRA_STREAM, currentLog.uri)
            startActivity(Intent.createChooser(intent, getText(R.string.share_gpu_log)))
        } else {
            Toast.makeText(
                requireContext(),
                getText(R.string.share_gpu_log_missing),
                Toast.LENGTH_SHORT
            ).show()
        }
    }

    private fun setInsets() =
        ViewCompat.setOnApplyWindowInsetsListener(binding.root) { _, windowInsets ->
            val insets = windowInsets.getInsets(
                WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout()
            )
            val margin = resources.getDimensionPixelSize(R.dimen.panorama_settings_margin)
            binding.root.updatePadding(
                left = margin + insets.left,
                top = insets.top,
                right = margin + insets.right,
                bottom = insets.bottom
            )

            windowInsets
        }
}
