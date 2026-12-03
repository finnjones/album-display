# Album display local HTTP API

Base URL: `http://albumdisplay.local` (or the mDNS-resolved IP), port 80. Bodies are JSON, UTF-8.

Every route except `GET /info` needs the header `X-Device-Key: <64 hex>`; otherwise the device
answers `401 {"error":"unauthorized"}`. Bad input gives `400 {"error":"<reason>"}`.

| Method + path | Request | Response |
| --- | --- | --- |
| `GET /info` | - | `200 {"name":"AlbumDisplay-3F2A","firmware":"0.1.0","api":1,"setUp":true}` |
| `GET /state` | - | `200 {"power":{"on":false,"reason":"schedule","manualOnRemainingS":0,"nextChange":"07:00"},"brightness":60,"cover":{"id":"…","title":"…"},"spotify":"linked","clockSynced":true,"lastError":""}`. `reason` is one of `schedule, manual_on, manual_off, clock_not_synced, schedule_disabled`; `nextChange` is `"HH:MM"` or `null`; `cover` is `null` when none; `spotify` is one of `not_linked, linked, needs_relink` |
| `GET /cover.raw` | - | `200` `application/octet-stream`, 8192 bytes, 64x64 RGB565 little-endian, row-major from top-left; `404` when none |
| `GET /settings` | - | `200 {"brightness":60,"tz":"AEST-10AEDT,M10.1.0,M4.1.0/3","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null}}` |
| `PUT /settings` | same shape, all fields required | `204`; `400` leaves settings unchanged |
| `POST /power` | `{"mode":"on"}` / `"off"` / `"auto"` (cancel override) | `204` |
| `POST /spotify` | `{"clientId":"…","refreshToken":"…"}` | `204` |
| `DELETE /spotify` | - | `204` |
| `POST /reset` | - | `202`, then factory reset and reboot into setup |

## Notes

- `POST /spotify` and `DELETE /spotify` return `204` once the request is accepted; the device
  applies it shortly after, so poll `GET /state` and watch `spotify`.
- The refresh token is never returned by any route.
- `POST /reset` answers first, then resets about half a second later.
