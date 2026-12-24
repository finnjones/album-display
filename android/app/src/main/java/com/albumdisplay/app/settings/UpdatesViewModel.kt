package com.albumdisplay.app.settings

import androidx.lifecycle.ViewModel
import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.Info
import com.albumdisplay.app.update.ApkInstaller
import com.albumdisplay.app.update.AppUpdate
import com.albumdisplay.app.update.CheckResult
import com.albumdisplay.app.update.DisplayUpdate
import com.albumdisplay.app.update.DownloadResult
import com.albumdisplay.app.update.Downloader
import com.albumdisplay.app.update.ReleaseManifest
import com.albumdisplay.app.update.UpdateChecker
import com.albumdisplay.app.update.UpdateOutcome
import com.albumdisplay.app.update.appUpdate
import com.albumdisplay.app.update.awaitBuild
import com.albumdisplay.app.update.displayUpdate
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

object UpdateMessages {
    const val CHECK_FAILED = "Couldn't check for updates."
    const val TOO_OLD = "This version of the app is too old to read the latest release. Update the app first."
    const val DOWNLOAD_FAILED = "Couldn't download the update. Check your internet connection and try again."
    const val DOWNLOAD_CORRUPT = "The download was damaged. Try again."
    const val INSTALL_HANDED_OVER = "Follow Android's steps to finish installing."
    const val DISPLAY_UNREACHABLE = "Couldn't reach the display. Check that it is on and on the same Wi-Fi."
    const val DISPLAY_UPDATED = "The display is up to date."
    const val DISPLAY_ROLLED_BACK = "The new version didn't start properly, so the display went back to the previous one."
    const val DISPLAY_NO_ANSWER = "The display hasn't come back yet. Check that it is on, then check again."
    const val DISPLAY_REFUSED = "The display refused the update"   // + " (<reason>)."
    const val SEND_FAILED = "Sending the update was interrupted. Try again."
    const val DISPLAY_KEY_REJECTED = "The display no longer recognises this phone. Set the display up again."
    const val NEEDS_CABLE = "This display needs its first update by cable."
    const val NOT_IN_RELEASE = "The latest release has no update for this display's board."
    const val OPENED_RELEASE_PAGE = "Download the newest app from the page that just opened, then open the file to install it."
}

sealed interface UpdatePhase {
    data object Idle : UpdatePhase
    data object Checking : UpdatePhase
    /** [what] is [WHAT_APP] or [WHAT_DISPLAY]. */
    data class Downloading(val what: String, val fraction: Float) : UpdatePhase
    data class Sending(val fraction: Float) : UpdatePhase
    data object Restarting : UpdatePhase

    companion object {
        const val WHAT_APP = "app"
        const val WHAT_DISPLAY = "display"
    }
}

/** [message] is good news or a hand-over, [error] is a failure; at most one is set. */
data class UpdatesUi(
    val appVersion: String,
    val latestApp: String? = null,
    val app: AppUpdate? = null,
    val displayVersion: String? = null,
    val latestDisplay: String? = null,
    val display: DisplayUpdate = DisplayUpdate.Unknown,
    val checkedAtMs: Long? = null,
    val phase: UpdatePhase = UpdatePhase.Idle,
    val message: String? = null,
    val error: String? = null,
) {
    val busy get() = phase != UpdatePhase.Idle
}

/**
 * Not thread-safe by design: [dispatcher] must be single-threaded or serialised (Main.immediate in the app).
 * Download and upload progress arrives on IO threads and only touches [ui] through atomic updates.
 */
class UpdatesViewModel(
    private val checker: UpdateChecker,
    private val downloader: Downloader,
    private val installer: ApkInstaller,
    private val apiProvider: suspend () -> DisplayApi?,
    private val appVersionCode: Int,
    appVersionName: String,
    dispatcher: CoroutineDispatcher = Dispatchers.Main.immediate,
    private val await: suspend (suspend () -> ApiResult<Info>, Int, Int) -> UpdateOutcome = ::awaitBuild,
    private val sendRetries: Int = 2,
    private val openReleasePage: () -> Unit = {},
    private val retryDelayMs: Long = 3_000,
) : ViewModel() {

    private val scope = CoroutineScope(SupervisorJob() + dispatcher)
    private val _ui = MutableStateFlow(UpdatesUi(appVersion = appVersionName))
    val ui: StateFlow<UpdatesUi> = _ui.asStateFlow()

    /** The last manifest that could be read; what the update buttons download. */
    private var manifest: ReleaseManifest? = null

    /** True while the latest release uses a manifest format this app cannot read; [manifest] is then not trusted. */
    private var releaseUnreadable = false

    /** Silent on failure unless [force]; whatever was known before stays. Ignored while busy. */
    fun refresh(force: Boolean = false) {
        val clear = force
        if (!claim(UpdatePhase.Checking, clear)) return
        launchBusy(if (force) UpdateMessages.CHECK_FAILED else null) {
            when (val r = checker.check(force)) {
                is CheckResult.Ready -> {
                    manifest = r.manifest
                    releaseUnreadable = false
                    val stale = _ui.value.error == UpdateMessages.TOO_OLD
                    val info = readInfo()
                    _ui.update {
                        it.copy(
                            latestApp = r.manifest.app.versionName,
                            app = appUpdate(appVersionCode, r.manifest),
                            displayVersion = info?.firmware,
                            latestDisplay = (info?.let(r.manifest::firmwareFor) ?: r.manifest.firmware).version,
                            display = displayUpdate(info, r.manifest),
                            checkedAtMs = r.checkedAtMs,
                            error = if (stale) null else it.error,
                        )
                    }
                }
                is CheckResult.TooNew -> {
                    manifest = null
                    releaseUnreadable = true
                    _ui.update {
                        it.copy(
                            latestApp = null, app = AppUpdate.Available, latestDisplay = null,
                            display = DisplayUpdate.Unknown, checkedAtMs = r.checkedAtMs, error = UpdateMessages.TOO_OLD, message = null,
                        )
                    }
                }
                is CheckResult.Failed -> if (force) _ui.update { it.copy(error = UpdateMessages.CHECK_FAILED) }
            }
        }
    }

    /** Downloads the app, then hands it to Android's installer. */
    fun updateApp() {
        if (releaseUnreadable) return openPage()
        val m = manifest ?: return
        if (!claim(UpdatePhase.Downloading(UpdatePhase.WHAT_APP, 0f), clear = true)) return
        launchBusy(UpdateMessages.DOWNLOAD_FAILED) {
            val file = download(m, m.app.file, m.app.size, m.app.sha256, UpdatePhase.WHAT_APP) ?: return@launchBusy
            installer.install(file)
            _ui.update { it.copy(message = UpdateMessages.INSTALL_HANDED_OVER) }
        }
    }

    /** The newest release cannot be read, so the owner gets it from the release page in the browser. */
    private fun openPage() {
        if (!claim(UpdatePhase.Checking, clear = true)) return
        try {
            openReleasePage()
            _ui.update { it.copy(message = UpdateMessages.OPENED_RELEASE_PAGE) }
        } finally {
            _ui.update { it.copy(phase = UpdatePhase.Idle) }
        }
    }

    /** Downloads the firmware, sends it to the display and waits for it to restart into the new build. */
    fun updateDisplay() {
        val m = manifest ?: return
        if (_ui.value.display == DisplayUpdate.NeedsCable) return
        if (!claim(UpdatePhase.Downloading(UpdatePhase.WHAT_DISPLAY, 0f), clear = true)) return
        launchBusy(UpdateMessages.SEND_FAILED) {
            val api = apiProvider() ?: return@launchBusy fail(UpdateMessages.DISPLAY_UNREACHABLE)
            val before = (api.info() as? ApiResult.Ok)?.value ?: return@launchBusy fail(UpdateMessages.DISPLAY_UNREACHABLE)
            val previous = before.build
            if (previous == null) {
                _ui.update { it.copy(display = DisplayUpdate.NeedsCable) }
                return@launchBusy fail(UpdateMessages.NEEDS_CABLE)
            }
            // The board is asked for here, not taken from the last check: the file must suit the display that answers now.
            val firmware = m.firmwareFor(before)
            if (firmware == null) {
                _ui.update { it.copy(display = DisplayUpdate.NotInRelease) }
                return@launchBusy fail(UpdateMessages.NOT_IN_RELEASE)
            }
            if (displayUpdate(before, m) == DisplayUpdate.UpToDate) {
                _ui.update { it.copy(displayVersion = before.firmware, display = DisplayUpdate.UpToDate, message = UpdateMessages.DISPLAY_UPDATED) }
                return@launchBusy
            }

            val file = download(m, firmware.file, firmware.size, firmware.sha256, UpdatePhase.WHAT_DISPLAY) ?: return@launchBusy

            _ui.update { it.copy(phase = UpdatePhase.Sending(0f)) }
            var attempt = 0
            // True when the reply to an upload was lost, so the display may have taken the file anyway.
            var uncertain = false
            while (true) {
                val sent = api.updateFirmware(file, firmware.signature) { f ->
                    _ui.update { if (it.phase is UpdatePhase.Sending) it.copy(phase = UpdatePhase.Sending(f)) else it }
                }
                when (sent) {
                    is ApiResult.Ok -> break
                    // Safe to retry: the display refuses a second upload while one is active and commits nothing incomplete.
                    // After a lost reply the display may already run the new build, so look before sending the file again.
                    is ApiResult.Unreachable -> {
                        if (attempt++ >= sendRetries) { uncertain = true; break }
                        delay(retryDelayMs)
                        if (((api.info() as? ApiResult.Ok)?.value?.build) == firmware.build) { uncertain = true; break }
                    }
                    // 409 after a lost reply means the earlier upload got through and the display is committing or restarting.
                    is ApiResult.Refused ->
                        if (sent.code == 409 && attempt > 0) { uncertain = true; break }
                        else return@launchBusy fail("${UpdateMessages.DISPLAY_REFUSED} (${sent.reason}).")
                    is ApiResult.Unauthorized -> return@launchBusy fail(UpdateMessages.DISPLAY_KEY_REJECTED)
                    else -> return@launchBusy fail(UpdateMessages.SEND_FAILED)
                }
                _ui.update { it.copy(phase = UpdatePhase.Sending(0f)) }
            }

            _ui.update { it.copy(phase = UpdatePhase.Restarting) }
            when (await({ api.info() }, firmware.build, previous)) {
                UpdateOutcome.Updated -> {
                    val now = (api.info() as? ApiResult.Ok)?.value
                    _ui.update {
                        it.copy(
                            displayVersion = now?.firmware ?: firmware.version,
                            display = DisplayUpdate.UpToDate,
                            message = UpdateMessages.DISPLAY_UPDATED,
                        )
                    }
                }
                UpdateOutcome.RolledBack -> fail(if (uncertain) UpdateMessages.SEND_FAILED else UpdateMessages.DISPLAY_ROLLED_BACK)
                UpdateOutcome.NoAnswer -> fail(UpdateMessages.DISPLAY_NO_ANSWER)
            }
        }
    }

    /** The file once it matches the manifest's hash, or null after setting the error. */
    private suspend fun download(m: ReleaseManifest, file: String, size: Long, sha256: String, what: String): java.io.File? {
        // No download is active yet (busy was claimed before this one started), so pruning cannot hit a live file.
        downloader.prune(setOfNotNull(m.app.file, m.firmware.file, m.firmwareEsp32S3?.file))
        val r = downloader.fetch(checker.assetUrl(m.tag, file), file, size, sha256) { f ->
            _ui.update { if (it.phase is UpdatePhase.Downloading) it.copy(phase = UpdatePhase.Downloading(what, f)) else it }
        }
        return when (r) {
            is DownloadResult.Ok -> r.file
            is DownloadResult.Corrupt -> { fail(UpdateMessages.DOWNLOAD_CORRUPT); null }
            is DownloadResult.Failed -> { fail(UpdateMessages.DOWNLOAD_FAILED); null }
        }
    }

    /** The saved display's /info, or null when there is none or it does not answer. */
    private suspend fun readInfo(): Info? = (apiProvider()?.info() as? ApiResult.Ok)?.value

    /** Atomically takes the busy slot; false when something is already running. */
    private fun claim(phase: UpdatePhase, clear: Boolean): Boolean {
        var taken = false
        _ui.update {
            taken = !it.busy
            if (it.busy) it else it.copy(phase = phase, message = if (clear) null else it.message, error = if (clear) null else it.error)
        }
        return taken
    }

    private fun fail(message: String) {
        _ui.update { it.copy(error = message, message = null) }
    }

    /** [onUnexpected] is shown if [block] throws something unplanned; null stays silent. */
    private fun launchBusy(onUnexpected: String?, block: suspend () -> Unit) {
        scope.launch {
            try {
                block()
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                if (onUnexpected != null) fail(onUnexpected)
            } finally {
                _ui.update { it.copy(phase = UpdatePhase.Idle) }
            }
        }
    }

    override fun onCleared() {
        scope.cancel()
        super.onCleared()
    }
}
