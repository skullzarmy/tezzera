# Tezzera

Display Tezos FA2 and FA1.2 artwork from your wallets or favorite contracts on any Tessera screen, with smart sorting, random shuffle, a full-view detail card, and a standby gallery screensaver.

## What it shows

- **Tezos Art tile** (`1x1` up to `4x4`, or the full page): cycles through artworks from one or more wallet addresses (`tz1`, `tz2`, `tz3`, `tz4`) and/or collection contracts (`KT1`) on the same tile.
- **Artwork Details card**: tap a tile to inspect the full uncropped artwork alongside its FA standard, media type, TZIP-21 dimensions, file size, token ID, contract, and transfer count, with **Prev**, **Shuffle**, and **Next** controls.
- **Tezos Gallery screensaver**: dark full-glass standby frame with optional clock, caption, and touch-safe **Prev**/**Next** controls that advance art without waking the screen.
- **No-picture boards**: on smaller boards without picture memory (such as the 2.8-inch CYD), tiles cleanly show an editorial metadata placard instead of a blank card.

## Set up

1. Open the Tessera app in Home Assistant and go to **Plugins**.
2. Choose **Add with a link** and enter `https://github.com/skullzarmy/tezzera`.
3. Add **Tezzera** to your screen and build the firmware.
4. Open **Layout**, add the **Tezos Art** tile, and pick any size from `1x1` to **Full page**.
5. In the tile inspector, add one or more Tezos **Wallet addresses** (`tz1`/`tz2`/`tz3`/`tz4`) and/or **Contract addresses** (`KT1`).
6. Choose your **Sort order** (`Newest`, `Oldest`, `Random`, `Popular`, or `Title`), **Rotation interval** (`0` to pause for manual browsing), and **Media filter**.
7. Optional: open your screen's **Settings > Screensaver**, add **Tezos Gallery** from plugins, and configure its sources and standby clock.

## Media support and TZIP-21 resolution

Tessera delivers static decoded frames to ESP32 displays today (live video and multi-frame GIF animation are not yet supported by Tessera's plugin picture API). Tezzera handles every Tezos media type honestly:

- **Stills** (JPEG, PNG, WebP): displayed natively.
- **GIFs**: displayed as frame 0, labeled as `GIF (frame 0)` in captions and details.
- **Video and interactive tokens** (MP4, WebM, HTML, glTF, SVG): displayed using their still preview image, labeled as `Video preview` or `Interactive preview`.

Use the **Media filter** option (`All`, `Stills and GIFs`, or `Stills only`) per tile or screensaver to match your preference.

Tezzera reads FA1.2/FA2 and TZIP-21 `formats[]` metadata (`mimeType`, `dimensions`, `fileSize`) from TzKT and requests the smallest sufficient HTTP 200 (no-redirect) rendition from `assets.objkt.media` (`thumb288` for compact slots or small natural dimensions, `thumb400` for larger tiles and cards), automatically falling back to the alternate tier if a rendition is unavailable.

## Controls and settings

- **Tile taps**: on compact tiles, tapping anywhere opens **Artwork Details**. On larger tiles, tapping the left or right edge steps to the previous or next artwork, and tapping the center opens **Artwork Details**.
- **Global settings** (Home Assistant entities and on-screen **Settings > Plugins > Tezzera**):
  - **Pause rotation**: hold all active Tezzera tiles and screensavers on their current artwork.
  - **Next artwork**: immediately advance every active Tezzera tile and screensaver.

## Tested boards

Verified on Tessera's native firmware preview bench across:
- CYD 2.8-inch (compact, no-picture placard mode)
- Guition 4-inch square
- Waveshare 4.3-inch portrait
- Guition 10.1-inch landscape

Not yet flashed onto physical ESP32 hardware in this workspace.

## Privacy

Tezzera makes read-only requests through the Tessera app to two public services:

- **`api.tzkt.io`**: queried for the public wallet or contract addresses you enter in tile or screensaver options to retrieve FA token metadata and TZIP-21 format records.
- **`assets.objkt.media`**: queried to fetch the thumbnail rendition of each displayed artwork.

No API keys, private keys, wallet signatures, or Home Assistant entity states are read or sent.
