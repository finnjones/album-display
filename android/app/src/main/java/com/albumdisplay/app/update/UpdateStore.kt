package com.albumdisplay.app.update

import android.content.Context
import androidx.datastore.preferences.core.edit
import androidx.datastore.preferences.core.longPreferencesKey
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.datastore.preferences.preferencesDataStore
import kotlinx.coroutines.flow.first

/** Remembers the last manifest fetched (raw JSON) and when. Separate from DeviceStore so forgetting a display keeps it. */
interface UpdateStore {
    suspend fun load(): Pair<Long, String>?
    suspend fun save(checkedAtMs: Long, json: String)
}

private val Context.updateDataStore by preferencesDataStore(name = "updates")

class DataStoreUpdateStore(context: Context) : UpdateStore {
    private val ds = context.applicationContext.updateDataStore
    private val kAt = longPreferencesKey("checked_at_ms")
    private val kJson = stringPreferencesKey("manifest_json")

    override suspend fun load(): Pair<Long, String>? {
        val p = ds.data.first()
        val at = p[kAt]; val json = p[kJson]
        return if (at != null && json != null) at to json else null
    }

    override suspend fun save(checkedAtMs: Long, json: String) {
        ds.edit { it[kAt] = checkedAtMs; it[kJson] = json }
    }
}
