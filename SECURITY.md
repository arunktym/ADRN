# Security

## Reporting a problem

Please report security problems privately, not in a public issue: use
"Report a vulnerability" on the repository's Security tab
(https://github.com/arunktym/ADRN/security/advisories/new). Say which
version you run (Settings shows it) and how to reproduce the problem. You
should get an answer within a week.

## Supported versions

Only the latest release receives fixes.

## What the firmware defends against

- **Web UI.** Every page and API call needs the device password (HTTP digest
  authentication), except share links and the drop box, which are
  deliberately public and limited to what was shared. POST requests that a
  browser sends on behalf of another website are refused. File names are
  cleaned on upload and encoded in pages; shared HTML and SVG files are
  served as plain text.
- **Firmware updates.** The on-device update check accepts an image only
  over https, with a matching SHA-256 checksum and a valid Ed25519
  signature made with the key the installed firmware was built with, and
  only if the image is newer than the installed one.
- **Release images** leave out the serial test commands.
- **Screen PIN** (optional, four digits). Asked for at every start and wake.
  Only a hash tied to the device is stored. Wrong tries are counted across
  restarts and slowed down after the fifth.

## Known limits

- The web UI is plain HTTP on the local network: anyone on the same network
  can watch the traffic. Use it on networks you trust or through a VPN.
- Someone holding the device can flash anything over USB, and the web UI's
  firmware upload (which needs the password) does not check signatures.
- Mesh traffic on public channels is readable by anyone with the channel
  key; the Public channel's key is public by design.
- Files on the memory card are not encrypted.
- The screen PIN locks the screens only. It does not protect the memory
  card or the flash chip, and four digits can be tried out by anyone who
  reads the flash. The web UI keeps working with its own password while the
  screen is locked.
