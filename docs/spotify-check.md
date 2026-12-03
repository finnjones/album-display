# Day-one Spotify check (firmware plan, Task 0)

Date: 2026-12-03
Result: **PASS**. The spec's Spotify assumptions hold; firmware Task 1 may start.

## Setup

- Spotify developer app registered by the owner, development mode, owner's
  account on the allow-list.
- Client ID: `aaf5d0940e0c4e3a89130802d46d1669` (not secret; PKCE, no client
  secret exists).
- Redirect URIs registered: `http://127.0.0.1:8888/callback`,
  `albumdisplay://spotify-callback`.
- Account type used: owner's own Spotify account (Free/Premium not stated at
  the time of the check; no call was refused for account type).
- Tool: `python -I tools/spotify_pkce_check.py <client_id>`.

## Calls

| Call | Status | Notes |
| --- | --- | --- |
| Authorization Code + PKCE (S256) sign-in, code exchange with no secret | 200 | Scopes granted: `user-read-currently-playing user-read-recently-played` |
| `GET /v1/me/player/currently-playing?additional_types=track,episode` | 200 | `currently_playing_type: track`, `is_playing: true`, `is_local: false`, album image widths `[640, 300, 64]`; a 64 px entry exists |
| `GET /v1/me/player/recently-played?limit=1` | 200 | Album returned; image widths `[640, 300, 64]` |
| `POST /api/token` `grant_type=refresh_token` with `client_id` only | 200 | `expires_in: 3600`; **no new refresh token returned** on this refresh (not rotated this time) |

## Consequences for the build

- The 64×64 image the spec relies on is present for both endpoints.
- Refresh works without a secret. Spotify did not rotate the refresh token on
  this call, but may on others; the firmware's save-before-use rule for a
  rotated token stays as designed.
- `additional_types=episode` is needed on currently-playing for podcast
  episodes to return an `item` (otherwise Spotify returns `item: null` for
  episodes); the firmware should send it so the spec's "show image for
  episodes" works.
