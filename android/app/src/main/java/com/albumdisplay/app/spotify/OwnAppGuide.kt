package com.albumdisplay.app.spotify

import android.content.ActivityNotFoundException
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.net.Uri
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import com.albumdisplay.app.ui.vinyl.OutlinePill
import com.albumdisplay.app.ui.vinyl.PrimaryPill
import com.albumdisplay.app.ui.vinyl.QuietAction
import com.albumdisplay.app.ui.vinyl.vinylFieldColors

/**
 * How to link the display through one's own Spotify developer app. Content only; setup and Settings put it on their
 * own page and keep [typed], which must outlast the guide leaving the screen while the display links. [onSignIn] gets a checked Client ID. [onBuiltIn] is given only when an own app is in use now.
 */
@Composable
fun OwnAppGuide(
    typed: String,
    onTyped: (String) -> Unit,
    error: String?,
    busy: Boolean,
    onSignIn: (String) -> Unit,
    onCancel: () -> Unit,
    onBuiltIn: (() -> Unit)? = null,
) {
    var badId by rememberSaveable { mutableStateOf(false) }
    var copied by remember { mutableStateOf(false) }
    val context = LocalContext.current

    Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(16.dp)) {
        Text("Use your own Spotify developer app", style = MaterialTheme.typography.headlineMedium)
        Quiet(
            "The display then runs on your own Spotify developer account, with its own limits. It is free, but needs " +
                "Spotify Premium. You do this once.",
        )

        Step("1. Open Spotify's developer site and sign in with the Spotify account you listen with.")
        OutlinePill("Open the developer site", { context.openPage(SpotifyApps.DASHBOARD) })

        Step(
            "2. Press Create app there. Any name and description will do. If it asks which API you will use, choose " +
                "Web API. In the Redirect URI box put the address below, and press Add if there is such a button. " +
                "Accept the terms and press Save.",
        )
        Text(AppAuthSpotifySignIn.REDIRECT, style = MaterialTheme.typography.titleMedium)
        OutlinePill(if (copied) "Copied" else "Copy the address", {
            context.copyText(AppAuthSpotifySignIn.REDIRECT)
            copied = true
        })

        Step(
            "3. Open your new app on that site and look for Client ID, under Credentials. Copy it and paste it here. " +
                "You don't need the client secret.",
        )
        OutlinedTextField(
            value = typed,
            onValueChange = { onTyped(it); badId = false },
            label = { Text("Client ID") },
            singleLine = true,
            isError = badId,
            keyboardOptions = KeyboardOptions(
                capitalization = KeyboardCapitalization.None, autoCorrectEnabled = false, keyboardType = KeyboardType.Ascii,
            ),
            shape = RoundedCornerShape(16.dp),
            colors = vinylFieldColors(),
            textStyle = MaterialTheme.typography.bodyLarge,
            modifier = Modifier.fillMaxWidth(),
        )
        val message = if (badId) BAD_ID else error
        if (message != null) {
            Text(message, style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.error)
        }
        PrimaryPill(if (busy) "Linking…" else "Sign in with Spotify", {
            val id = SpotifyApps.parseClientId(typed)
            badId = id == null
            if (id != null) onSignIn(id)
        }, enabled = !busy)
        Quiet(
            "If Spotify shows an error page, close it to come back here. If it mentions the redirect URI, check that " +
                "the address in step 2 was added and saved. Otherwise check the Client ID.",
        )
        if (onBuiltIn != null) OutlinePill("Use the built-in one", onBuiltIn, enabled = !busy)
        // Not while linking: the display already has the request, so leaving would not stop it.
        if (!busy) QuietAction("Cancel", onCancel, MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

private const val BAD_ID = "That doesn't look like a Client ID. It has 32 characters, only 0 to 9 and a to f."

@Composable
private fun Step(text: String) = Text(text, style = MaterialTheme.typography.bodyLarge)

@Composable
private fun Quiet(text: String) =
    Text(text, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)

private fun Context.openPage(url: String) {
    try {
        startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)))
    } catch (_: ActivityNotFoundException) {
    }
}

private fun Context.copyText(text: String) {
    (getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager).setPrimaryClip(ClipData.newPlainText("Redirect URI", text))
}
