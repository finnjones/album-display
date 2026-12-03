"""Day-one Spotify check (firmware plan, Task 0).

Usage:  python -I tools/spotify_pkce_check.py <client_id>

Standard library only. Does one Authorization Code + PKCE sign-in (no client
secret), then checks the three calls the display depends on:
  1. GET /v1/me/player/currently-playing  (album/show images, 64 px entry?)
  2. GET /v1/me/player/recently-played?limit=1
  3. POST /api/token grant_type=refresh_token with only client_id (no secret)

Tokens are saved to tools/.spotify_tokens.json (git-ignored). If the refresh
call returns a new refresh token, the file is updated with it.
"""

import base64
import hashlib
import http.server
import json
import os
import secrets
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import webbrowser

AUTHORIZE_URL = "https://accounts.spotify.com/authorize"
TOKEN_URL = "https://accounts.spotify.com/api/token"
API = "https://api.spotify.com/v1"
REDIRECT_URI = "http://127.0.0.1:8888/callback"
SCOPES = "user-read-currently-playing user-read-recently-played"
TOKENS_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), ".spotify_tokens.json")
CALLBACK_TIMEOUT_S = 900


def b64url(data: bytes) -> str:
    return base64.urlsafe_b64encode(data).rstrip(b"=").decode("ascii")


def request(method, url, headers=None, form=None):
    """Returns (status, headers, body_text). Never raises for HTTP errors."""
    data = urllib.parse.urlencode(form).encode() if form is not None else None
    req = urllib.request.Request(url, data=data, method=method, headers=headers or {})
    if form is not None:
        req.add_header("Content-Type", "application/x-www-form-urlencoded")
    try:
        with urllib.request.urlopen(req, timeout=15) as resp:
            return resp.status, dict(resp.headers), resp.read().decode("utf-8", "replace")
    except urllib.error.HTTPError as e:
        return e.code, dict(e.headers), e.read().decode("utf-8", "replace")


def wait_for_callback(expected_state):
    result = {}

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            parsed = urllib.parse.urlparse(self.path)
            if parsed.path != "/callback":
                self.send_response(404)
                self.end_headers()
                return
            result.update({k: v[0] for k, v in urllib.parse.parse_qs(parsed.query).items()})
            self.send_response(200)
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.end_headers()
            self.wfile.write(b"Done. You can close this tab and go back to the terminal.")

        def log_message(self, *args):
            pass

    server = http.server.HTTPServer(("127.0.0.1", 8888), Handler)
    deadline = time.monotonic() + CALLBACK_TIMEOUT_S
    while not result:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            server.server_close()
            sys.exit("No sign-in callback received within %d s." % CALLBACK_TIMEOUT_S)
        server.timeout = remaining
        server.handle_request()  # other paths (e.g. /favicon.ico) get 404 and we keep waiting
    server.server_close()
    if result.get("state") != expected_state:
        sys.exit("State mismatch on callback; aborting.")
    if "error" in result:
        sys.exit("Sign-in returned an error: %s" % result["error"])
    return result["code"]


def widths(images):
    return [img.get("width") for img in (images or [])]


def check_currently_playing(access_token):
    print("\n[1] GET /me/player/currently-playing")
    status, headers, body = request(
        "GET",
        API + "/me/player/currently-playing?additional_types=track,episode",
        headers={"Authorization": "Bearer " + access_token},
    )
    print("    status:", status)
    if status == 204 or not body.strip():
        print("    (nothing playing — start music on any device and run again)")
        return status
    if status != 200:
        print("    body:", body[:500])
        if status == 429:
            print("    Retry-After:", headers.get("Retry-After"))
        return status
    data = json.loads(body)
    kind = data.get("currently_playing_type")
    item = data.get("item")
    print("    currently_playing_type:", kind)
    print("    is_playing:", data.get("is_playing"))
    if item is None:
        print("    item: null")
    elif kind == "episode":
        show = item.get("show") or {}
        print("    show:", show.get("name"), "| id:", show.get("id"))
        print("    show image widths:", widths(show.get("images")))
    else:
        album = item.get("album") or {}
        print("    is_local:", item.get("is_local"))
        print("    album:", album.get("name"), "| id:", album.get("id"))
        print("    album image widths:", widths(album.get("images")))
        print("    has 64 px entry:", 64 in widths(album.get("images")))
    return status


def check_recently_played(access_token):
    print("\n[2] GET /me/player/recently-played?limit=1")
    status, _, body = request(
        "GET",
        API + "/me/player/recently-played?limit=1",
        headers={"Authorization": "Bearer " + access_token},
    )
    print("    status:", status)
    if status != 200:
        print("    body:", body[:500])
        return status
    items = json.loads(body).get("items") or []
    if not items:
        print("    (no recently played items)")
        return status
    album = (items[0].get("track") or {}).get("album") or {}
    print("    album:", album.get("name"), "| id:", album.get("id"))
    print("    album image widths:", widths(album.get("images")))
    return status


def check_refresh(client_id, tokens):
    print("\n[3] POST /api/token grant_type=refresh_token (client_id only, no secret)")
    status, _, body = request(
        "POST",
        TOKEN_URL,
        form={
            "grant_type": "refresh_token",
            "refresh_token": tokens["refresh_token"],
            "client_id": client_id,
        },
    )
    print("    status:", status)
    if status != 200:
        print("    body:", body[:500])
        return status
    data = json.loads(body)
    new_rt = data.get("refresh_token")
    print("    expires_in:", data.get("expires_in"))
    print("    new refresh_token returned:", bool(new_rt))
    if new_rt:
        print("    rotated (differs from old):", new_rt != tokens["refresh_token"])
        tokens["refresh_token"] = new_rt
    tokens["access_token"] = data.get("access_token", tokens.get("access_token"))
    save_tokens(tokens)
    return status


def save_tokens(tokens):
    with open(TOKENS_PATH, "w", encoding="utf-8") as f:
        json.dump(tokens, f, indent=2)


def main():
    if len(sys.argv) != 2:
        sys.exit("Usage: python -I tools/spotify_pkce_check.py <client_id>")
    client_id = sys.argv[1].strip()

    verifier = b64url(secrets.token_bytes(64))
    challenge = b64url(hashlib.sha256(verifier.encode("ascii")).digest())
    state = b64url(secrets.token_bytes(16))
    url = AUTHORIZE_URL + "?" + urllib.parse.urlencode({
        "client_id": client_id,
        "response_type": "code",
        "redirect_uri": REDIRECT_URI,
        "code_challenge_method": "S256",
        "code_challenge": challenge,
        "scope": SCOPES,
        "state": state,
    })
    print("Opening the Spotify sign-in page in your browser.")
    print("If it doesn't open, paste this into the browser:\n" + url + "\n")
    webbrowser.open(url)
    code = wait_for_callback(state)

    print("[0] Exchanging code for tokens (no client secret)")
    status, _, body = request(
        "POST",
        TOKEN_URL,
        form={
            "grant_type": "authorization_code",
            "code": code,
            "redirect_uri": REDIRECT_URI,
            "client_id": client_id,
            "code_verifier": verifier,
        },
    )
    print("    status:", status)
    if status != 200:
        sys.exit("    Token exchange failed: " + body[:500])
    tokens = json.loads(body)
    tokens["client_id"] = client_id
    print("    scope granted:", tokens.get("scope"))
    save_tokens(tokens)
    print("    tokens saved to", TOKENS_PATH)

    results = {
        "currently-playing": check_currently_playing(tokens["access_token"]),
        "recently-played": check_recently_played(tokens["access_token"]),
        "refresh": check_refresh(client_id, tokens),
    }
    print("\nSummary:", ", ".join("%s=%s" % kv for kv in results.items()))


if __name__ == "__main__":
    main()
