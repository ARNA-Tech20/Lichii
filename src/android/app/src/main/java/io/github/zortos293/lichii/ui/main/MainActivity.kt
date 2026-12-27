// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

package io.github.zortos293.lichii.ui.main

import io.github.zortos293.lichii.utils.ArnixSaveSync
import io.github.zortos293.lichii.utils.ArnixSaveBackup
import io.github.zortos293.lichii.utils.ArnixGameVersions
import android.animation.AnimatorSet
import android.animation.ObjectAnimator
import io.github.zortos293.lichii.utils.ArnixDriverHint
import io.github.zortos293.lichii.utils.ArnixSharedSettings
import io.github.zortos293.lichii.utils.ArnixAppUpdate
import io.github.zortos293.lichii.utils.ArnixUpdates
import android.content.Intent
import android.content.Context
import android.graphics.drawable.ColorDrawable
import android.net.Uri
import android.os.Bundle
import android.view.View
import android.view.ViewGroup.MarginLayoutParams
import android.view.WindowManager
import android.view.animation.PathInterpolator
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.appcompat.app.AppCompatActivity
import androidx.core.animation.doOnEnd
import androidx.core.content.ContextCompat
import androidx.core.splashscreen.SplashScreen.Companion.installSplashScreen
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.navigation.NavController
import androidx.navigation.fragment.NavHostFragment
import androidx.preference.PreferenceManager
import com.google.android.material.color.MaterialColors
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import java.io.File
import io.github.zortos293.lichii.NativeLibrary
import io.github.zortos293.lichii.R
import io.github.zortos293.lichii.databinding.ActivityMainBinding
import io.github.zortos293.lichii.dialogs.NetPlayDialog
import io.github.zortos293.lichii.features.settings.model.Settings
import io.github.zortos293.lichii.fragments.AddGameFolderDialogFragment
import io.github.zortos293.lichii.fragments.MessageDialogFragment
import io.github.zortos293.lichii.model.AddonViewModel
import io.github.zortos293.lichii.model.DriverViewModel
import io.github.zortos293.lichii.model.GamesViewModel
import io.github.zortos293.lichii.model.HomeViewModel
import android.os.Build
import io.github.zortos293.lichii.utils.*
import io.github.zortos293.lichii.utils.ViewUtils.setVisible
import androidx.core.content.edit
import io.github.zortos293.lichii.activities.EmulationActivity
import kotlin.text.compareTo
import androidx.core.net.toUri
import com.google.android.material.progressindicator.LinearProgressIndicator
import com.google.android.material.textview.MaterialTextView
import io.github.zortos293.lichii.features.settings.model.BooleanSetting
import io.github.zortos293.lichii.LichiiApplication
import io.github.zortos293.lichii.updater.APKDownloader
import io.github.zortos293.lichii.updater.APKInstaller
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import androidx.documentfile.provider.DocumentFile

class MainActivity : AppCompatActivity(), ThemeProvider {
    private lateinit var binding: ActivityMainBinding

    private val homeViewModel: HomeViewModel by viewModels()
    private val gamesViewModel: GamesViewModel by viewModels()
    private val addonViewModel: AddonViewModel by viewModels()
    private val driverViewModel: DriverViewModel by viewModels()

    override var themeId: Int = 0

    private val CHECKED_DECRYPTION = "CheckedDecryption"
    private var checkedDecryption = false
    private var darkBackdrop = false

    override fun attachBaseContext(base: Context) {
        super.attachBaseContext(LichiiApplication.applyLanguage(base))
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        val splashScreen = installSplashScreen()

        ThemeHelper.ThemeChangeListener(this)
        ThemeHelper.setTheme(this)
        super.onCreate(savedInstanceState)
        if (savedInstanceState == null) {
            val firstSetup = PreferenceManager.getDefaultSharedPreferences(applicationContext)
                .getBoolean(Settings.PREF_FIRST_APP_LAUNCH, true)
            if (!firstSetup) {
                val deadline = android.os.SystemClock.uptimeMillis() + 1200
                splashScreen.setKeepOnScreenCondition {
                    gamesViewModel.isReloading.value && gamesViewModel.games.value.isEmpty() &&
                        android.os.SystemClock.uptimeMillis() < deadline
                }
            }
            splashScreen.setOnExitAnimationListener { splash ->
                val backdrop = ColorDrawable(getColor(R.color.panorama_background)).apply { alpha = 0 }
                splash.view.foreground = backdrop
                AnimatorSet().apply {
                    playSequentially(
                        ObjectAnimator.ofInt(backdrop, "alpha", 0, 255),
                        ObjectAnimator.ofFloat(splash.view, View.ALPHA, 1f, 0f)
                    )
                    duration = 90
                    doOnEnd { splash.remove() }
                    start()
                }
            }
        }
        NativeLibrary.initMultiplayer()

        binding = ActivityMainBinding.inflate(layoutInflater)

        display?.let {
            val supportedModes = it.supportedModes
            val maxRefreshRate = supportedModes.maxByOrNull { mode -> mode.refreshRate }

            if (maxRefreshRate != null) {
                val layoutParams = window.attributes
                layoutParams.preferredDisplayModeId = maxRefreshRate.modeId
                window.attributes = layoutParams
            }
        }

        setContentView(binding.root)

        if (savedInstanceState != null) {
            checkedDecryption = savedInstanceState.getBoolean(CHECKED_DECRYPTION)
        }
        if (!checkedDecryption) {
            val firstTimeSetup = PreferenceManager.getDefaultSharedPreferences(applicationContext)
                .getBoolean(Settings.PREF_FIRST_APP_LAUNCH, true)
            if (!firstTimeSetup) {
                checkKeys()
            }
            checkedDecryption = true
        }

        WindowCompat.setDecorFitsSystemWindows(window, false)
        window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING)

        window.statusBarColor =
            ContextCompat.getColor(applicationContext, android.R.color.transparent)
        window.navigationBarColor =
            ContextCompat.getColor(applicationContext, android.R.color.transparent)

        binding.statusBarShade.setBackgroundColor(
            ThemeHelper.getColorWithOpacity(
                MaterialColors.getColor(
                    binding.root,
                    com.google.android.material.R.attr.colorSurface
                ),
                ThemeHelper.SYSTEM_BAR_ALPHA
            )
        )
        if (InsetsHelper.getSystemGestureType(applicationContext) != InsetsHelper.GESTURE_NAVIGATION) {
            binding.navigationBarShade.setBackgroundColor(
                ThemeHelper.getColorWithOpacity(
                    MaterialColors.getColor(
                        binding.root,
                        com.google.android.material.R.attr.colorSurface
                    ),
                    ThemeHelper.SYSTEM_BAR_ALPHA
                )
            )
        }

        val navHostFragment =
            supportFragmentManager.findFragmentById(R.id.fragment_container) as NavHostFragment
        setUpNavigation(navHostFragment.navController)

        homeViewModel.statusBarShadeVisible.collect(this) { showStatusBarShade(it) }
        homeViewModel.contentToInstall.collect(
            this,
            resetState = { homeViewModel.setContentToInstall(null) }
        ) {
            if (it != null) {
                installContent(it)
            }
        }
        homeViewModel.checkKeys.collect(this, resetState = { homeViewModel.setCheckKeys(false) }) {
            if (it) checkKeys()
        }

        // Arnix: the installed versions are known once the library was read.
        gamesViewModel.isReloading.collect(this) {
            if (!it && gamesViewModel.games.value.isNotEmpty()) tellGameVersions()
        }

        // Dismiss previous notifications (should not happen unless a crash occurred)
        EmulationActivity.stopForegroundService(this)

        val firstTimeSetup = PreferenceManager.getDefaultSharedPreferences(applicationContext)
                .getBoolean(Settings.PREF_FIRST_APP_LAUNCH, true)

        if (!firstTimeSetup && NativeLibrary.isUpdateCheckerEnabled() && BooleanSetting.ENABLE_UPDATE_CHECKS.getBoolean()) {
             checkForUpdates()
        }
        // Arnix: after first-time setup, suggest a Turnip driver once on Adreno phones.
        if (!firstTimeSetup) {
            ArnixDriverHint.maybeShow(this, navHostFragment.navController)
        }
        setInsets()
        applyFullscreenPreference()
    }

    private fun checkForUpdates() {
        Thread {
            val latestVersion = NativeLibrary.checkForUpdate()
            if (latestVersion != null) {
                runOnUiThread {
                    showUpdateDialog(latestVersion)
                }
            }
        }.start()
    }

    // TODO(crueter): body, "View on Forgejo" button
    private fun showUpdateDialog(release: NativeLibrary.UpdateResult) {
        MaterialAlertDialogBuilder(this)
            .setTitle(R.string.update_available)
            .setMessage(getString(R.string.update_available_description, release.title))
            .setPositiveButton(android.R.string.ok) { _, _ ->
                val assets = release.assets

                if (assets.isEmpty()) {
                    openLink(release.url)
                } else {
                    downloadAndInstallUpdate(release)
                }
            }
            .setNeutralButton(R.string.cancel) { dialog, _ ->
                dialog.dismiss()
            }
            .setNegativeButton(R.string.dont_show_again) { dialog, _ ->
                BooleanSetting.ENABLE_UPDATE_CHECKS.setBoolean(false)
                NativeConfig.saveGlobalConfig()
                dialog.dismiss()
            }
            .show()
    }

    private fun openLink(link: String) {
        val intent = Intent(Intent.ACTION_VIEW, link.toUri())
        startActivity(intent)
    }

    private fun downloadAndInstallUpdate(release: NativeLibrary.UpdateResult) {
        CoroutineScope(Dispatchers.IO).launch {
            val asset = release.assets[0]
            val artifact = asset.split("/").last()
            val apkFile = File(cacheDir, "update-$artifact.apk")

            withContext(Dispatchers.Main) {
                showDownloadProgressDialog()
            }

            val downloader = APKDownloader(asset, apkFile)
            downloader.download(
                onProgress = { progress ->
                    runOnUiThread {
                        updateDownloadProgress(progress)
                    }
                },
                onComplete = { success ->
                    runOnUiThread {
                        dismissDownloadProgressDialog()
                        if (success) {
                            val installer = APKInstaller(this@MainActivity)
                            installer.install(
                                apkFile,
                                onComplete = {
                                    Toast.makeText(
                                        this@MainActivity,
                                        R.string.update_installed_successfully,
                                        Toast.LENGTH_LONG
                                    ).show()
                                },
                                onFailure = { exception ->
                                    Toast.makeText(
                                        this@MainActivity,
                                        getString(R.string.update_install_failed, exception.message),
                                        Toast.LENGTH_LONG
                                    ).show()
                                }
                            )
                        } else {
                            Toast.makeText(
                                this@MainActivity,
                                getString(R.string.update_download_failed) + "\n\nURL: $asset",
                                Toast.LENGTH_LONG
                            ).show()
                        }
                    }
                }
            )
        }
    }

    private var progressDialog: androidx.appcompat.app.AlertDialog? = null
    private var progressBar: LinearProgressIndicator? = null
    private var progressMessage: MaterialTextView? = null

    private fun showDownloadProgressDialog() {
        val progressView = layoutInflater.inflate(R.layout.dialog_download_progress, null)
        progressBar = progressView.findViewById(R.id.download_progress_bar)
        progressMessage = progressView.findViewById(R.id.download_progress_message)

        progressDialog = MaterialAlertDialogBuilder(this)
            .setTitle(R.string.downloading_update)
            .setView(progressView)
            .setCancelable(false)
            .create()
        progressDialog?.show()
    }

    private fun updateDownloadProgress(progress: Int) {
        progressBar?.progress = progress
        progressMessage?.text = getString(R.string.percent, progress)
    }

    private fun dismissDownloadProgressDialog() {
        progressDialog?.dismiss()
        progressDialog = null
        progressBar = null
        progressMessage = null
    }


    fun displayMultiplayerDialog() {
        val dialog = NetPlayDialog(this)
        dialog.show()
    }

    private fun checkKeys() {
        if (!NativeLibrary.areKeysPresent()) {
            MessageDialogFragment.newInstance(
                titleId = R.string.keys_missing,
                descriptionId = R.string.keys_missing_description
            ).show(supportFragmentManager, MessageDialogFragment.TAG)
        }
    }
    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putBoolean(CHECKED_DECRYPTION, checkedDecryption)
    }

    fun finishSetup(navController: NavController) {
        navController.navigate(R.id.action_firstTimeSetupFragment_to_gamesFragment)
    }

    private fun setUpNavigation(navController: NavController) {
        navController.addOnDestinationChangedListener { _, destination, _ ->
            darkBackdrop = themeId == R.style.Theme_Lichii_Panorama ||
                destination.id == R.id.firstTimeSetupFragment || destination.id == R.id.panoramaFragment ||
                destination.id == R.id.gamesFragment || destination.id == R.id.homeSettingsFragment ||
                destination.id == R.id.perGamePropertiesFragment
            if (darkBackdrop) {
                useDarkBackdrop()
            } else {
                ThemeHelper.setThemeMode(this)
            }
            binding.navigationBarShade.visibility = if (darkBackdrop) View.GONE else View.VISIBLE
        }
        val firstTimeSetup = PreferenceManager.getDefaultSharedPreferences(applicationContext)
            .getBoolean(Settings.PREF_FIRST_APP_LAUNCH, true)

        if (firstTimeSetup && !homeViewModel.navigatedToSetup) {
            navController.navigate(R.id.firstTimeSetupFragment)
            homeViewModel.navigatedToSetup = true
        }
    }

    private fun showStatusBarShade(visible: Boolean) {
        binding.statusBarShade.animate().apply {
            if (visible) {
                binding.statusBarShade.setVisible(true)
                binding.statusBarShade.translationY = binding.statusBarShade.height.toFloat() * -2
                duration = 300
                translationY(0f)
                interpolator = PathInterpolator(0.05f, 0.7f, 0.1f, 1f)
            } else {
                duration = 300
                translationY(binding.statusBarShade.height.toFloat() * -2)
                interpolator = PathInterpolator(0.3f, 0f, 0.8f, 0.15f)
            }
        }.withEndAction {
            if (!visible) {
                binding.statusBarShade.setVisible(visible = false, gone = false)
            }
        }.start()
    }

    override fun onResume() {
        ThemeHelper.setCorrectTheme(this)
        super.onResume()
        if (darkBackdrop) useDarkBackdrop()
        applyFullscreenPreference()
        // Arnix: newer Arnix APK, and settings the PC changed.
        ArnixAppUpdate.check(this, report = false)
        ArnixSharedSettings.sync()
        // Arnix: saves and backups that did not arrive after an earlier game.
        CoroutineScope(Dispatchers.IO).launch {
            ArnixSaveSync.sendWaiting(applicationContext, report = false)
            ArnixSaveBackup.copyOut(applicationContext)
        }
        // Arnix: install updates and DLC from the chosen folder, at most every 5 minutes.
        if (ArnixUpdates.treeUri(this) != null && ArnixUpdates.due(this, 5 * 60 * 1000L)) {
            checkArnixUpdates(report = false)
        }
    }

    /** Arnix: installs new updates and DLC from the updates folder; report shows every outcome. */
    fun checkArnixUpdates(report: Boolean) {
        CoroutineScope(Dispatchers.IO).launch {
            val outcome = ArnixUpdates.installNew(applicationContext, everything = report)
            withContext(Dispatchers.Main) {
                if (outcome == null) {
                    if (report) {
                        Toast.makeText(
                            this@MainActivity,
                            R.string.arnix_updates_busy,
                            Toast.LENGTH_LONG
                        ).show()
                    }
                    return@withContext
                }
                if (outcome.installed > 0) {
                    gamesViewModel.reloadGames(false)
                    addonViewModel.refreshAddons(force = true)
                }
                val lines = mutableListOf<String>()
                if (outcome.unreachable) {
                    lines += getString(R.string.arnix_updates_unreachable)
                } else if (outcome.installed > 0 || report) {
                    lines += resources.getQuantityString(
                        R.plurals.arnix_updates_installed,
                        outcome.installed,
                        outcome.installed
                    )
                }
                if (report && outcome.already > 0) {
                    lines += resources.getQuantityString(
                        R.plurals.arnix_updates_already,
                        outcome.already,
                        outcome.already
                    )
                }
                if (outcome.failed.isNotEmpty() && (report || outcome.newFailure)) {
                    lines += getString(R.string.arnix_updates_failed, outcome.failed.joinToString(", "))
                }
                if (outcome.baseGames.isNotEmpty()) {
                    lines += getString(R.string.arnix_updates_base, outcome.baseGames.joinToString(", "))
                }
                if (lines.isEmpty()) return@withContext
                if (report || outcome.newFailure || outcome.baseGames.isNotEmpty()) {
                    MaterialAlertDialogBuilder(this@MainActivity)
                        .setTitle(R.string.arnix_updates_title)
                        .setMessage(lines.joinToString("\n\n"))
                        .setPositiveButton(android.R.string.ok, null)
                        .show()
                } else {
                    Toast.makeText(this@MainActivity, lines.first(), Toast.LENGTH_LONG).show()
                }
            }
        }
    }

    /** Arnix: says once for each new version that a game in the library has one. */
    private fun tellGameVersions() {
        if (!ArnixGameVersions.isEnabled(this)) return
        val games = gamesViewModel.games.value
        CoroutineScope(Dispatchers.IO).launch {
            val news = ArnixGameVersions.find(applicationContext, games, refresh = false)
                ?.filter { it.isNews }
            if (news.isNullOrEmpty()) return@launch
            val text = if (news.size == 1) {
                getString(R.string.arnix_versions_one, news[0].game.title, news[0].newest)
            } else {
                resources.getQuantityString(R.plurals.arnix_versions_news, news.size, news.size)
            }
            ArnixSaveSync.toast(applicationContext, text)
        }
    }

    private fun useDarkBackdrop() {
        val bars = WindowCompat.getInsetsController(window, binding.root)
        bars.isAppearanceLightStatusBars = false
        bars.isAppearanceLightNavigationBars = false
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            applyFullscreenPreference()
        }
    }

    private fun setInsets() = ViewCompat.setOnApplyWindowInsetsListener(
        binding.root
    ) { _: View, windowInsets: WindowInsetsCompat ->
        val insets = windowInsets.getInsets(WindowInsetsCompat.Type.systemBars())
        val mlpStatusShade = binding.statusBarShade.layoutParams as MarginLayoutParams
        mlpStatusShade.height = insets.top
        binding.statusBarShade.layoutParams = mlpStatusShade

        // The only situation where we care to have a nav bar shade is when it's at the bottom
        // of the screen where scrolling list elements can go behind it.
        val mlpNavShade = binding.navigationBarShade.layoutParams as MarginLayoutParams
        mlpNavShade.height = insets.bottom
        binding.navigationBarShade.layoutParams = mlpNavShade

        windowInsets
    }

    private fun applyFullscreenPreference() {
        FullscreenHelper.applyToActivity(this)
    }

    override fun setTheme(resId: Int) {
        super.setTheme(resId)
        themeId = resId
    }

    override fun onDestroy() {
        EmulationActivity.stopForegroundService(this)
        super.onDestroy()
    }

    val getGamesDirectory =
        registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) { result ->
            if (result != null) {
                processGamesDir(result)
            }
        }

    val getExternalContentDirectory =
        registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) { result ->
            if (result != null) {
                processExternalContentDir(result)
            }
        }

    fun processGamesDir(result: Uri, calledFromGameFragment: Boolean = false) {
        contentResolver.takePersistableUriPermission(
            result,
            Intent.FLAG_GRANT_READ_URI_PERMISSION
        )

        val uriString = result.toString()
        val folder = gamesViewModel.folders.value.firstOrNull { it.uriString == uriString }
        if (folder != null) {
            Toast.makeText(
                applicationContext,
                R.string.folder_already_added,
                Toast.LENGTH_SHORT
            ).show()
            return
        }

        AddGameFolderDialogFragment.newInstance(uriString, calledFromGameFragment)
            .show(supportFragmentManager, AddGameFolderDialogFragment.TAG)
    }

    fun processExternalContentDir(result: Uri) {
        contentResolver.takePersistableUriPermission(
            result,
            Intent.FLAG_GRANT_READ_URI_PERMISSION
        )

        val uriString = result.toString()
        val folder = gamesViewModel.folders.value.firstOrNull {
            it.uriString == uriString && it.type == io.github.zortos293.lichii.model.DirectoryType.EXTERNAL_CONTENT
        }
        if (folder != null) {
            Toast.makeText(
                applicationContext,
                R.string.folder_already_added,
                Toast.LENGTH_SHORT
            ).show()
            return
        }

        val externalContentDir = io.github.zortos293.lichii.model.GameDir(uriString, false, io.github.zortos293.lichii.model.DirectoryType.EXTERNAL_CONTENT)
        gamesViewModel.addFolder(externalContentDir, savedFromGameFragment = false)
    }

    val getProdKey = registerForActivityResult(ActivityResultContracts.OpenDocument()) { result ->
        if (result != null) {
            processKey(result, "keys")
        }
    }

    val getAmiiboKey = registerForActivityResult(ActivityResultContracts.OpenDocument()) { result ->
        if (result != null) {
            processKey(result, "bin")
        }
    }

    fun processKey(result: Uri, extension: String = "keys") {
        InstallableActions.processKey(
            activity = this,
            fragmentManager = supportFragmentManager,
            gamesViewModel = gamesViewModel,
            result = result,
            extension = extension
        )
    }

    val getFirmware = registerForActivityResult(ActivityResultContracts.OpenDocument()) { result ->
        if (result != null) {
            processFirmware(result)
        }
    }

    fun processFirmware(result: Uri, onComplete: (() -> Unit)? = null) {
        InstallableActions.processFirmware(
            activity = this,
            fragmentManager = supportFragmentManager,
            homeViewModel = homeViewModel,
            result = result,
            onComplete = onComplete
        )
    }

    fun uninstallFirmware() {
        InstallableActions.uninstallFirmware(
            activity = this,
            fragmentManager = supportFragmentManager,
            homeViewModel = homeViewModel
        )
    }

    private fun installContent(documents: List<Uri>) {
        InstallableActions.installContent(
            activity = this,
            fragmentManager = supportFragmentManager,
            addonViewModel = addonViewModel,
            documents = documents
        )
    }

    val exportUserData = registerForActivityResult(
        ActivityResultContracts.CreateDocument("application/zip")
    ) { result ->
        if (result == null) {
            return@registerForActivityResult
        }
        InstallableActions.exportUserData(
            activity = this,
            fragmentManager = supportFragmentManager,
            result = result
        )
    }

    val importUserData =
        registerForActivityResult(ActivityResultContracts.OpenDocument()) { result ->
            if (result == null) {
                return@registerForActivityResult
            }
            InstallableActions.importUserData(
                activity = this,
                fragmentManager = supportFragmentManager,
                gamesViewModel = gamesViewModel,
                driverViewModel = driverViewModel,
                result = result
            )
        }
}
