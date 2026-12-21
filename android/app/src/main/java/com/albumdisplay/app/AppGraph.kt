package com.albumdisplay.app

import android.app.Application
import android.content.ActivityNotFoundException
import android.content.Context
import android.content.Intent
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.net.Uri
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.data.DataStoreDeviceStore
import com.albumdisplay.app.data.DeviceStore
import com.albumdisplay.app.data.DisplayFinder
import com.albumdisplay.app.data.DisplayRepository
import com.albumdisplay.app.data.NsdDisplayFinder
import com.albumdisplay.app.phonelink.PhoneLinkSender
import com.albumdisplay.app.phonelink.asPhoneLinkApi
import com.albumdisplay.app.setup.EspProvisioner
import com.albumdisplay.app.setup.Provisioner
import com.albumdisplay.app.spotify.AppAuthSpotifySignIn
import com.albumdisplay.app.spotify.SpotifySignIn
import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.update.ApkInstaller
import com.albumdisplay.app.update.AndroidApkInstaller
import com.albumdisplay.app.update.AppUpdate
import com.albumdisplay.app.update.CheckResult
import com.albumdisplay.app.update.DataStoreUpdateStore
import com.albumdisplay.app.update.DisplayUpdate
import com.albumdisplay.app.update.Downloader
import com.albumdisplay.app.update.UpdateChecker
import com.albumdisplay.app.update.appUpdate
import com.albumdisplay.app.update.displayUpdate
import kotlinx.coroutines.CoroutineScope
import okhttp3.HttpUrl
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.OkHttpClient
import java.io.File

/** Hand-written dependency holder, built once per process by [AlbumApp]. */
class AppGraph(context: Context) {
    private val app = context.applicationContext
    private val client = OkHttpClient()

    val store: DeviceStore = DataStoreDeviceStore(app)
    val finder: DisplayFinder by lazy { NsdDisplayFinder(app) }
    val apiFactory: (HttpUrl, String?) -> DisplayApi = { url, key -> DisplayApi(url, key, client) }
    /** The phone link's sender, living as long as [scope]. Sends only while the switch is on and the phone is on Wi-Fi. */
    fun phoneLinkSender(scope: CoroutineScope): PhoneLinkSender {
        val cm = app.getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager
        val onWifi = {
            cm.getNetworkCapabilities(cm.activeNetwork)?.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) == true
        }
        return PhoneLinkSender(
            store, finder, { url, key -> apiFactory(url, key).asPhoneLinkApi() },
            wifiOnly = onWifi, clock = System::currentTimeMillis, scope = scope,
        )
    }

    val repository: DisplayRepository by lazy { DisplayRepository(store, finder, apiFactory) }
    val signIn: SpotifySignIn by lazy { AppAuthSpotifySignIn(app) }
    val provisioner: Provisioner by lazy { EspProvisioner(app) }

    // Plain client (no display call timeout): an APK download takes far longer than 10 s. Shares the pool with the display client.
    val updateChecker: UpdateChecker by lazy {
        UpdateChecker(client, "https://github.com/".toHttpUrl(), BuildConfig.UPDATE_REPO, DataStoreUpdateStore(app), System::currentTimeMillis)
    }
    // Must be cacheDir/updates: the only folder the app's FileProvider shares with the installer.
    val downloader: Downloader by lazy { Downloader(client, File(app.cacheDir, "updates")) }
    val apkInstaller: ApkInstaller by lazy { AndroidApkInstaller(app) }

    /** Opens the latest release's page in the browser; does nothing when there is no browser. */
    fun openReleasePage() {
        val intent = Intent(Intent.ACTION_VIEW, Uri.parse("https://github.com/${BuildConfig.UPDATE_REPO}/releases/latest"))
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        try {
            app.startActivity(intent)
        } catch (_: ActivityNotFoundException) {
        }
    }

    /**
     * True when the latest known release has an update for the app or for the display. Uses the stored manifest
     * (the network only when it is older than 6 h) and the display's /info when it answers.
     */
    suspend fun updateAvailable(): Boolean {
        val ready = when (val r = updateChecker.check(false)) {
            is CheckResult.Ready -> r
            is CheckResult.TooNew -> return true
            is CheckResult.Failed -> return false
        }
        if (appUpdate(BuildConfig.VERSION_CODE, ready.manifest) == AppUpdate.Available) return true
        val info = (repository.api()?.info() as? ApiResult.Ok)?.value
        return displayUpdate(info, ready.manifest) == DisplayUpdate.Available
    }
}

class AlbumApp : Application() {
    val graph: AppGraph by lazy { AppGraph(this) }
}
