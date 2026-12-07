package com.albumdisplay.app.update

import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.withContext
import okhttp3.HttpUrl
import okhttp3.OkHttpClient
import okhttp3.Request
import java.io.File
import java.io.IOException
import java.security.MessageDigest

sealed interface DownloadResult {
    data class Ok(val file: File) : DownloadResult
    data object Corrupt : DownloadResult
    data object Failed : DownloadResult
}

/** Downloads one release file and refuses anything whose size or SHA-256 differs from the manifest. */
class Downloader(private val client: OkHttpClient, private val dir: File) {

    suspend fun fetch(
        url: HttpUrl,
        name: String,
        size: Long,
        sha256: String,
        onProgress: (Float) -> Unit,
    ): DownloadResult = withContext(Dispatchers.IO) {
        val target = File(dir, name)
        val part = File(dir, "$name.part")
        try {
            if (matches(target, size, sha256)) {
                onProgress(1f)
                return@withContext DownloadResult.Ok(target)
            }
            if (!dir.isDirectory && !dir.mkdirs()) return@withContext DownloadResult.Failed
            target.delete()
            part.delete()

            val digest = MessageDigest.getInstance("SHA-256")
            var received = 0L
            var tooLong = false
            client.newCall(Request.Builder().url(url).build()).execute().use { response ->
                if (response.code != 200) {
                    return@withContext DownloadResult.Failed
                }
                val source = response.body?.byteStream() ?: return@withContext DownloadResult.Failed
                part.outputStream().use { out ->
                    val buffer = ByteArray(BUFFER_SIZE)
                    while (true) {
                        ensureActive()
                        val n = source.read(buffer)
                        if (n < 0) break
                        received += n
                        if (received > size) { tooLong = true; break }
                        digest.update(buffer, 0, n)
                        out.write(buffer, 0, n)
                        if (size > 0) onProgress((received.toFloat() / size).coerceAtMost(1f))
                    }
                }
            }

            if (tooLong || received != size || toHex(digest.digest()) != sha256.lowercase()) {
                part.delete()
                return@withContext DownloadResult.Corrupt
            }
            if (!part.renameTo(target)) {
                part.delete()
                return@withContext DownloadResult.Failed
            }
            onProgress(1f)
            DownloadResult.Ok(target)
        } catch (e: CancellationException) {
            part.delete()
            throw e
        } catch (e: IOException) {
            part.delete()
            DownloadResult.Failed
        } catch (e: RuntimeException) {
            part.delete()
            DownloadResult.Failed
        }
    }

    /** Deletes every regular file in [dir] whose name is not in [keep], leftover `.part` files included. */
    fun prune(keep: Set<String>) {
        val files = dir.listFiles() ?: return
        for (f in files) {
            if (f.isFile && f.name !in keep) f.delete()
        }
    }

    private fun matches(file: File, size: Long, sha256: String): Boolean =
        file.isFile && file.length() == size && sha256Hex(file) == sha256.lowercase()

    private companion object {
        const val BUFFER_SIZE = 64 * 1024
    }
}

fun sha256Hex(file: File): String {
    val digest = MessageDigest.getInstance("SHA-256")
    file.inputStream().use { input ->
        val buffer = ByteArray(64 * 1024)
        while (true) {
            val n = input.read(buffer)
            if (n < 0) break
            digest.update(buffer, 0, n)
        }
    }
    return toHex(digest.digest())
}

private fun toHex(bytes: ByteArray): String = bytes.joinToString("") { "%02x".format(it) }
