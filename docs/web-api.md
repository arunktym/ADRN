# Web UI and HTTP API

The web server runs on the device at `http://<address>/` (port 80 unless
changed). All pages and `/api/` endpoints use HTTP digest authentication with
user `adrn`. The password is generated on first use, shown under Network >
Web server, printed on the serial log, and can be changed.

Everything is plain HTTP. Use it on a network you trust, or through a VPN.

## Browser sections

| Section | Contents |
|---|---|
| Status | battery, Wi-Fi, card, uptime, version |
| Files | browse, upload (one file at a time), download, rename, delete, new folder |
| Share links | create and revoke public links |
| Text share | a text box shared with the device |
| Screen | live capture of the e-paper as PNG |
| Logs | the device log and the web access log |
| Settings | export and import all settings, firmware upload, password |
| Mesh | read threads and send messages |

`/drop` is a public upload page when the drop box is enabled; files land in
the drop box folder and nothing else is reachable without the password.

## Endpoints

| Method | Path | Parameters | Returns |
|---|---|---|---|
| GET | `/api/status` | | JSON: battery, network, card, versions |
| GET | `/api/log` | | text, the device log |
| GET | `/api/accesslog` | | text, recent web requests |
| GET | `/api/list` | `path` | JSON array of entries with name, size, dir, time |
| GET | `/api/download` | `path` | the file |
| POST | `/api/upload` | multipart `file`, field `path` (folder) | `ok`, or 413 when over the size cap |
| POST | `/api/delete` | `path` | `ok` |
| POST | `/api/mkdir` | `path` | `ok` |
| GET | `/api/text` | | the shared text |
| POST | `/api/text` | body | stores the shared text |
| GET | `/api/screen.png` | | PNG of the current screen |
| GET | `/api/mesh` | `thread` (`#channel` or node id) | JSON messages, or the thread list without `thread` |
| POST | `/api/mesh/send` | `thread`, body text | `ok` |
| POST | `/api/share` | `path`, `hours` | JSON with the link token |
| GET | `/api/shares` | | JSON list of active links |
| POST | `/api/unshare` | `token` | `ok` |
| GET | `/s/<token>` | | the shared file or a folder listing, no password |
| GET | `/api/settings` | | text, every setting as `type<TAB>key<TAB>value` lines |
| POST | `/api/settings` | body in the same format | applies the keys a backup contains (others are skipped); the device restarts |
| POST | `/api/ota` | multipart firmware image | installs and restarts |
| POST | `/api/password` | `new` | changes the web password |

## Examples

```
# status
curl --digest -u adrn:PASSWORD http://adrn.local/api/status

# upload a book (one at a time)
curl --digest -u adrn:PASSWORD --form-string path=/books -F "file=@book.epub" http://adrn.local/api/upload

# capture the screen
curl --digest -u adrn:PASSWORD -o screen.png http://adrn.local/api/screen.png

# add a ping check every 5 minutes

# back up every setting
curl --digest -u adrn:PASSWORD -o adrn-settings.txt http://adrn.local/api/settings
```

## Settings file format

Each line is `type`, `key`, `value` separated by tabs; `type` is `S` string,
`U` unsigned 16-bit, `B` boolean, `I` integer. The same format is written to
`/adrn/settings-backup.txt` by Settings > Back up settings to the card and is
accepted by Restore. The Wi-Fi password and the mesh identity are included,
so treat a backup as a secret.

## Protection

- Every `/api` call needs the digest login. The password is shown on the
  device and is never written to the log.
- A POST carrying an `Origin` header that is not the device's own address is
  refused with 403, so another website cannot act through a browser that is
  logged in. Scripts and curl send no `Origin` and work as before.
- File names from uploads lose path parts and the characters that mean
  something in HTML, script or headers. Shared `.html` and `.svg` files are
  served as plain text.
- The connection is plain http. Anyone on the same network can read what is
  transferred, so use it on networks you trust, or the device's own hotspot.
