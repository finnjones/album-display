package com.albumdisplay.app.phonelink

import okhttp3.HttpUrl

/** The display's two phone-link calls, sent over one particular network (the phone's Wi-Fi). */
fun interface WifiLink {
    fun api(baseUrl: HttpUrl, deviceKey: String?): PhoneLinkApi
}

/**
 * Finds the phone's Wi-Fi for the phone link. On Wi-Fi without internet Android may make mobile data the default
 * network, yet the display is still on the Wi-Fi: so any network with Wi-Fi transport counts, default or not, and the
 * phone link's requests are sent over that network. [current] is null while there is no Wi-Fi (the gate: nothing is
 * sent). The [WifiLink] for a network is made once and kept while that network stays the Wi-Fi.
 *
 * [N] is the platform's network handle (android.net.Network in the app; anything in tests).
 */
class WifiRoute<N : Any>(
    private val networks: () -> List<N>,
    private val isWifi: (N) -> Boolean,
    private val linkFor: (N) -> WifiLink,
) {
    private var cached: Pair<N, WifiLink>? = null

    @Synchronized
    fun current(): WifiLink? {
        val n = networks().firstOrNull(isWifi) ?: return null
        cached?.let { (net, link) -> if (net == n) return link }
        return linkFor(n).also { cached = n to it }
    }
}
