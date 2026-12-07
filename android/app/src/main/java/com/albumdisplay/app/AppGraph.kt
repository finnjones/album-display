package com.albumdisplay.app

import android.app.Application
import android.content.Context
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.data.DataStoreDeviceStore
import com.albumdisplay.app.data.DeviceStore
import com.albumdisplay.app.data.DisplayFinder
import com.albumdisplay.app.data.DisplayRepository
import com.albumdisplay.app.data.NsdDisplayFinder
import com.albumdisplay.app.setup.EspProvisioner
import com.albumdisplay.app.setup.Provisioner
import com.albumdisplay.app.spotify.AppAuthSpotifySignIn
import com.albumdisplay.app.spotify.SpotifySignIn
import okhttp3.HttpUrl
import okhttp3.OkHttpClient

/** Hand-written dependency holder, built once per process by [AlbumApp]. */
class AppGraph(context: Context) {
    private val app = context.applicationContext
    private val client = OkHttpClient()

    val store: DeviceStore = DataStoreDeviceStore(app)
    val finder: DisplayFinder by lazy { NsdDisplayFinder(app) }
    val apiFactory: (HttpUrl, String?) -> DisplayApi = { url, key -> DisplayApi(url, key, client) }
    val repository: DisplayRepository by lazy { DisplayRepository(store, finder, apiFactory) }
    val signIn: SpotifySignIn by lazy { AppAuthSpotifySignIn(app) }
    val provisioner: Provisioner by lazy { EspProvisioner(app) }
}

class AlbumApp : Application() {
    val graph: AppGraph by lazy { AppGraph(this) }
}
