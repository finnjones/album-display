package com.albumdisplay.app.data

import android.content.Context
import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.edit
import androidx.datastore.preferences.core.longPreferencesKey
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.datastore.preferences.preferencesDataStore
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.flow.map

/** [host] is "host" (port 80) or "host:port"; see DisplayApi.baseUrl. [name] is the display's own name (AlbumDisplay-XXXX). */
data class SavedDisplay(val name: String, val host: String, val deviceKey: String)

/** The display's Wi-Fi band when last seen (good, fair, weak, very_weak) and when, in epoch milliseconds. */
data class SeenSignal(val band: String, val atMs: Long)

interface DeviceStore {
    val saved: Flow<SavedDisplay?>
    val lastSignal: Flow<SeenSignal?> get() = flowOf(null)
    suspend fun saveSignal(s: SeenSignal) {}

    /** Whether Settings shows the developer lines. Off until switched on; forgetting the display switches it off. */
    val developer: Flow<Boolean> get() = flowOf(false)
    suspend fun saveDeveloper(on: Boolean) {}

    /** Whether the phone tells the display about Spotify changes. Off until switched on; forgetting the display switches it off. */
    val phoneLinkOn: Flow<Boolean> get() = flowOf(false)
    suspend fun savePhoneLink(on: Boolean) {}

    /** When the phone last got a message through to the display, in epoch milliseconds; null if never. */
    val phoneLinkLastSentMs: Flow<Long?> get() = flowOf(null)
    suspend fun savePhoneLinkSent(ms: Long) {}

    /** The user's own Spotify developer app the display was last linked through; "" for the built-in one. */
    val spotifyClientId: Flow<String> get() = flowOf("")
    suspend fun saveSpotifyClientId(id: String) {}
    suspend fun save(d: SavedDisplay)
    suspend fun clear()
}

private val Context.deviceDataStore by preferencesDataStore(name = "device")

class DataStoreDeviceStore(context: Context) : DeviceStore {
    private val ds = context.applicationContext.deviceDataStore
    private val kName = stringPreferencesKey("name")
    private val kHost = stringPreferencesKey("host")
    private val kKey = stringPreferencesKey("device_key")

    override val saved: Flow<SavedDisplay?> = ds.data.map { p ->
        val n = p[kName]; val h = p[kHost]; val k = p[kKey]
        if (n != null && h != null && k != null) SavedDisplay(n, h, k) else null
    }

    private val kBand = stringPreferencesKey("last_band")
    private val kBandAt = longPreferencesKey("last_band_at")

    override val lastSignal: Flow<SeenSignal?> = ds.data.map { p ->
        val b = p[kBand]; val t = p[kBandAt]
        if (b != null && t != null) SeenSignal(b, t) else null
    }

    override suspend fun saveSignal(s: SeenSignal) {
        ds.edit { it[kBand] = s.band; it[kBandAt] = s.atMs }
    }

    private val kDeveloper = booleanPreferencesKey("developer")

    override val developer: Flow<Boolean> = ds.data.map { it[kDeveloper] ?: false }

    override suspend fun saveDeveloper(on: Boolean) { ds.edit { it[kDeveloper] = on } }

    private val kPhoneLink = booleanPreferencesKey("phone_link")
    private val kPhoneLinkSent = longPreferencesKey("phone_link_sent")

    override val phoneLinkOn: Flow<Boolean> = ds.data.map { it[kPhoneLink] ?: false }

    override suspend fun savePhoneLink(on: Boolean) { ds.edit { it[kPhoneLink] = on } }

    override val phoneLinkLastSentMs: Flow<Long?> = ds.data.map { it[kPhoneLinkSent] }

    override suspend fun savePhoneLinkSent(ms: Long) { ds.edit { it[kPhoneLinkSent] = ms } }

    private val kSpotifyClientId = stringPreferencesKey("spotify_client_id")

    override val spotifyClientId: Flow<String> = ds.data.map { it[kSpotifyClientId] ?: "" }

    override suspend fun saveSpotifyClientId(id: String) { ds.edit { it[kSpotifyClientId] = id } }

    override suspend fun save(d: SavedDisplay) {
        ds.edit { it[kName] = d.name; it[kHost] = d.host; it[kKey] = d.deviceKey }
    }

    override suspend fun clear() { ds.edit { it.clear() } }
}
