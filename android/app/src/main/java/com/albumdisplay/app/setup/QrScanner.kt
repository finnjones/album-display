package com.albumdisplay.app.setup

import android.content.Context
import com.google.mlkit.vision.barcode.common.Barcode
import com.google.mlkit.vision.codescanner.GmsBarcodeScannerOptions
import com.google.mlkit.vision.codescanner.GmsBarcodeScanning
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlin.coroutines.resume

sealed interface ScanResult {
    /** [toString] hides [raw]: it carries the display's setup secrets. */
    data class Code(val raw: String) : ScanResult {
        override fun toString() = "Code"
    }
    data object Cancelled : ScanResult
    data object Unavailable : ScanResult
}

fun interface QrScanner {
    suspend fun scan(): ScanResult
}

/** Google Play services code scanner: its own camera screen, so the app needs no camera permission. */
class PlayServicesQrScanner(context: Context) : QrScanner {
    private val appContext = context.applicationContext

    /** Built on first scan, never during composition; any failure to build or start means Unavailable. */
    override suspend fun scan(): ScanResult = suspendCancellableCoroutine { c ->
        try {
            val client = GmsBarcodeScanning.getClient(
                appContext,
                GmsBarcodeScannerOptions.Builder().setBarcodeFormats(Barcode.FORMAT_QR_CODE).build(),
            )
            client.startScan()
                .addOnSuccessListener { if (c.isActive) c.resume(ScanResult.Code(it.rawValue ?: "")) }
                .addOnCanceledListener { if (c.isActive) c.resume(ScanResult.Cancelled) }
                .addOnFailureListener { if (c.isActive) c.resume(ScanResult.Unavailable) }
        } catch (e: Exception) {
            if (c.isActive) c.resume(ScanResult.Unavailable)
        }
    }
}
