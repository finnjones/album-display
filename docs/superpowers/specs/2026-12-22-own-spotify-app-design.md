# Design: use your own Spotify developer app

Approved by the owner on 22 December 2026 ("if secret not required then just do the other 2 things": the Client ID and
the Spotify sign-in, no client secret).

## Why

The owner may give a display to someone else. Spotify counts requests per developer account, over all of that account's
apps, so a display linked through the owner's developer app spends the owner's allowance, and its user must be one of
the app's five allowed users. With their own developer app the other person has their own allowance.

## What exists

The display stores the Client ID it was linked with (`POST /spotify`, `clientId` + `refreshToken`) and uses it for every
request. The app signs in with PKCE, which needs no client secret. Only the app fixes the ID, at build time
(`BuildConfig.SPOTIFY_CLIENT_ID`). So only the app changes; firmware and API stay as they are.

## Approaches

1. **A Client ID the user can enter; the built-in one stays the default** (chosen). Nothing changes for the owner.
2. Everyone enters a Client ID. Simplest to explain, but the owner would have to do it too.
3. The owner adds people to their app's allowed users. No work, but it spends the owner's allowance.

A client secret field was considered and dropped: PKCE does not use it, and it would be one more secret to protect.

## Behaviour

- **Setup, Link Spotify step:** "Sign in with Spotify" as before, and under it "Use your own Spotify developer app", which opens
  the guide.
- **The guide:** opens Spotify's developer site, gives the redirect address with a copy button
  (`albumdisplay://spotify-callback`), and has one field for the Client ID. It says to use the Spotify account the person
  listens with, that Premium is needed, and that the client secret is not needed. Spotify shows a wrong ID or redirect
  address on its own page and never returns to the app, so the guide says what those two messages mean.
- **Client ID check:** spaces and line breaks removed; 32 characters, 0-9 and a-f. Otherwise a plain message, and
  nothing is sent.
- **Which ID goes to the display:** always the one the sign-in was made with, taken from the sign-in's own answer, so a
  restart of the app during the browser trip cannot pair a token with the wrong ID.
- **Remembered** on the phone once the display confirms the link, or took it and then did not answer in time (it most
  likely runs on the new one then). A cancelled or refused sign-in leaves the old choice. "Re-link Spotify" (also from Home) uses the remembered one. Forgetting or resetting the display clears it: the
  next display starts with the built-in app.
- **Settings:** the Spotify card says "Spotify developer app: built-in" or "... your own (ends 1669)", and has "Use your own
  developer app" (or "Change developer app"). The guide there also offers "Use the built-in one" when an own one is used.

- **An interrupted setup** goes on at the Spotify sign-in: creating the developer app can take minutes, and Android may
  close the app meanwhile.
- **While linking** the guide cannot be left: the display already has the request.

## Limits

- The Settings line is what this phone last linked with; a display linked from another phone may differ.
- A wait that Spotify asked for stays in force on the display after linking with another developer app (existing rule:
  linking does not end a wait).
- When a display that is already linked fails to save the new link, the app can still read its old "linked" and report
  success (older behaviour of linking again; rare).
- Not tested with a second developer account; see the check below.

## Check on real devices (once, before a display is given away)

With a second Spotify account that has Premium: follow the guide in Settings, sign in, and play a song. Expected: the
line reads "your own (ends ....)", the cover follows the music, and the request count shows up in that account's
dashboard, not in the owner's. Then "Use the built-in one" and sign in again as the owner.
