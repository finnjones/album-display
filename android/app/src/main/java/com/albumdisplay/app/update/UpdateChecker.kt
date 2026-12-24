package com.albumdisplay.app.update

import com.albumdisplay.app.api.ApiJson
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlinx.serialization.SerializationException
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.int
import kotlinx.serialization.json.jsonPrimitive
import okhttp3.HttpUrl
import okhttp3.OkHttpClient
import okhttp3.Request
import java.io.IOException

sealed interface CheckResult {
    data class Ready(val manifest: ReleaseManifest, val checkedAtMs: Long) : CheckResult
    /** The release uses a newer manifest format than this app understands. */
    data class TooNew(val checkedAtMs: Long) : CheckResult
    data object Failed : CheckResult
}

/** [base] is https://github.com/ and [repo] is "owner/name". Errors come back as [CheckResult.Failed], never thrown. */
class UpdateChecker(
    private val client: OkHttpClient,
    private val base: HttpUrl,
    private val repo: String,
    private val store: UpdateStore,
    private val now: () -> Long,
) {
    /** Hits the network at most every 6 h unless [force]; otherwise answers from the stored manifest. */
    suspend fun check(force: Boolean): CheckResult {
        val stored = runCatching { store.load() }.getOrNull()
        val storedReady = stored?.let { (at, json) -> parse(json)?.let { CheckResult.Ready(it, at) } }
        val age = stored?.let { now() - it.first }
        if (!force && storedReady != null && age != null && age in 0 until REFRESH_MS) return storedReady

        val body = fetch() ?: return if (force) CheckResult.Failed else storedReady ?: CheckResult.Failed
        val at = now()
        val declared = declaredVersion(body) ?: return CheckResult.Failed
        if (declared > SUPPORTED_MANIFEST) return CheckResult.TooNew(at)
        val manifest = parse(body) ?: return CheckResult.Failed
        runCatching { store.save(at, body) }
        return CheckResult.Ready(manifest, at)
    }

    fun assetUrl(tag: String, file: String): HttpUrl =
        base.resolve("$repo/releases/download/$tag/$file") ?: error("bad asset url")

    private suspend fun fetch(): String? = withContext(Dispatchers.IO) {
        try {
            val url = base.resolve("$repo/releases/latest/download/manifest.json") ?: return@withContext null
            client.newCall(Request.Builder().url(url).build()).execute().use { r ->
                if (r.isSuccessful) r.body?.string() else null
            }
        } catch (e: CancellationException) {
            throw e
        } catch (e: IOException) {
            null
        }
    }

    private fun declaredVersion(json: String): Int? = try {
        (ApiJson.parseToJsonElement(json) as? JsonObject)?.get("manifest")?.jsonPrimitive?.int
    } catch (e: SerializationException) {
        null
    } catch (e: IllegalArgumentException) {
        null
    }

    /** A complete, supported manifest whose names are safe to put in a URL path; otherwise null. */
    private fun parse(json: String): ReleaseManifest? {
        val m = try {
            ApiJson.decodeFromString<ReleaseManifest>(json)
        } catch (e: SerializationException) {
            return null
        } catch (e: IllegalArgumentException) {
            return null
        }
        if (m.manifest != SUPPORTED_MANIFEST) return null
        return if (listOfNotNull(m.tag, m.app.file, m.firmware.file, m.firmwareEsp32S3?.file).all(::safeName)) m else null
    }

    private fun safeName(s: String) = s.isNotEmpty() && s != ".." && s != "." && s.none { it == '/' || it == '\\' } && !s.contains("..")

    private companion object {
        const val REFRESH_MS = 6L * 60 * 60 * 1000
    }
}
