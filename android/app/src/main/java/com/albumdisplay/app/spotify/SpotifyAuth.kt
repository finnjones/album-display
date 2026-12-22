package com.albumdisplay.app.spotify

import android.content.Context
import android.content.Intent
import android.net.Uri
import kotlinx.coroutines.suspendCancellableCoroutine
import net.openid.appauth.AuthorizationException
import net.openid.appauth.AuthorizationRequest
import net.openid.appauth.AuthorizationResponse
import net.openid.appauth.AuthorizationService
import net.openid.appauth.AuthorizationServiceConfiguration
import net.openid.appauth.ResponseTypeValues
import kotlin.coroutines.resume

sealed interface SignInResult {
    /**
     * Never store the token or log it; hand it to linkDisplay and drop it. It only works with [clientId], the developer
     * app the sign-in was made with.
     */
    data class Ok(val refreshToken: String, val clientId: String) : SignInResult {
        override fun toString() = "SignInResult.Ok(<redacted>)"
    }
    data object Cancelled : SignInResult
    data class Failed(val message: String) : SignInResult
}

interface SpotifySignIn {
    fun intent(clientId: String): Intent
    suspend fun finish(result: Intent?): SignInResult
}

/** Authorization code + PKCE via AppAuth; no client secret. Redirect albumdisplay://spotify-callback (manifest placeholder appAuthRedirectScheme). */
class AppAuthSpotifySignIn(context: Context) : SpotifySignIn {
    private val ctx = context.applicationContext
    private val config = AuthorizationServiceConfiguration(
        Uri.parse("https://accounts.spotify.com/authorize"),
        Uri.parse("https://accounts.spotify.com/api/token"),
    )

    override fun intent(clientId: String): Intent {
        val req = AuthorizationRequest.Builder(
            config, clientId, ResponseTypeValues.CODE, Uri.parse(REDIRECT),
        ).setScope(SCOPES).build() // PKCE (S256) is added by default
        val service = AuthorizationService(ctx)
        try { return service.getAuthorizationRequestIntent(req) } finally { service.dispose() }
    }

    override suspend fun finish(result: Intent?): SignInResult {
        if (result == null) return SignInResult.Cancelled
        val resp = AuthorizationResponse.fromIntent(result)
        val ex = AuthorizationException.fromIntent(result)
        if (resp == null) {
            return if (ex == null || ex == AuthorizationException.GeneralErrors.USER_CANCELED_AUTH_FLOW ||
                ex.error == "access_denied") SignInResult.Cancelled
            else SignInResult.Failed(ex.errorDescription ?: ex.error ?: "sign-in failed")
        }
        val service = AuthorizationService(ctx)
        return try {
            suspendCancellableCoroutine { cont ->
                service.performTokenRequest(resp.createTokenExchangeRequest()) { tr, e ->
                    val token = tr?.refreshToken
                    cont.resume(
                        when {
                            token != null -> SignInResult.Ok(token, resp.request.clientId)
                            else -> SignInResult.Failed(e?.errorDescription ?: e?.error ?: "no refresh token")
                        },
                    )
                }
            }
        } finally {
            service.dispose()
        }
    }

    companion object {
        const val REDIRECT = "albumdisplay://spotify-callback"
        const val SCOPES = "user-read-currently-playing user-read-recently-played"
    }
}
