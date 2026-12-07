package com.albumdisplay.app.data

import android.content.Context
import androidx.datastore.preferences.core.edit
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.datastore.preferences.preferencesDataStore
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.map

/** [host] is "host" (port 80) or "host:port"; see DisplayApi.baseUrl. [name] is the display's own name (AlbumDisplay-XXXX). */
data class SavedDisplay(val name: String, val host: String, val deviceKey: String)

interface DeviceStore {
    val saved: Flow<SavedDisplay?>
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

    override suspend fun save(d: SavedDisplay) {
        ds.edit { it[kName] = d.name; it[kHost] = d.host; it[kKey] = d.deviceKey }
    }

    override suspend fun clear() { ds.edit { it.clear() } }
}
